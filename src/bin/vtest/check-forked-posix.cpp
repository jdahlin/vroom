#include <algorithm>
#include <bit>
#include "port/fault.h"
#include "port/clock.h"
#include <dlfcn.h>
#include <signal.h>
#include <time.h>
#include <array>
#include <atomic>
#include <sys/mman.h>
#include "check-internal.h"
#include "cores.h"
#include <host/posix.h>
#include <stdio.h>
#include <string.h>
#include "port/fd.h"

namespace vtest_suite
{

namespace
{

/* ---- isolated mode (--isolate): one forked child per case ---- */

struct Child {
    pid_t pid = 0;
    int fd = -1;
    int slot = -1;
    int64_t started_ns = 0;
    bool killed = false; /* the case ran past the deadline */
};

int64_t monotonic_ns()
{
    timespec t = {};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return int64_t{t.tv_sec} * 1000000000 + t.tv_nsec;
}

constexpr int judge_returned =
    100; /* the child's exit status when its judge returned */

/* the judge in a child: its verdict comes back through a memfd */
bool child_start(CheckCases *c, Pool *pool, int slot, Child *child)
{
    std::array<char, 4096> path = {};
    int fd = port::file_temporary("verdict", path.data(), path.size());
    int index = pool->picked[slot];
    fflush(nullptr);
    pid_t pid = fork();
    if (pid < 0) {
        port::file_temporary_close(fd, path.data());
        return false;
    }
    if (pid == 0) {
        char *why = c->judge(c->context, index);
        if (why) {
            size_t length = strlen(why);
            auto written = write(fd, why, length);
            if (written < 0)
                _exit(3);
        }
        _exit(judge_returned); /* (a judge that calls exit(0) is not a pass) */
    }
    child->pid = pid;
    child->fd = fd;
    child->slot = slot;
    child->started_ns = monotonic_ns();
    return true;
}

void child_finish(Pool *pool, const Child &child, int status)
{
    char *result = nullptr;
    if (child.killed) {
        result =
            text_format("the case ran past %d ms and its process was killed",
                        pool->deadline_milliseconds(child.slot));
        pool->verdicts[child.slot].outcome = "TIMEOUT";
    } else if (WIFSIGNALED(status)) {
        result = text_format("crashed: signal %d", WTERMSIG(status));
        pool->verdicts[child.slot].outcome = "CRASH";
    } else if (WEXITSTATUS(status) != judge_returned) {
        result = text_format("the judge exited with %d without returning",
                             WEXITSTATUS(status));
        pool->verdicts[child.slot].outcome = "ERROR";
    } else {
        size_t length = 0;
        char *text = bytes_of(child.fd, &length);
        if (length)
            result = text;
        else
            free(text);
    }
    close(child.fd);
    pool->verdicts[child.slot].why = result;
    pool->verdicts[child.slot].milliseconds =
        static_cast<double>(monotonic_ns() - child.started_ns) / 1e6;
    pool->verdicts[child.slot].judged = true;
}

void run_isolated(Pool *pool, int width)
{
    common::vector<Child> running;
    /* the cores of the children, as many as run */
    common::vector<Core> cores;
    int next = 0, live = 0;
    bool stopped =
        false; /* -x: after the first failure nothing more is started, what runs is drained */
    while ((next < std::ssize(pool->picked) && !stopped) || live) {
        while (next < std::ssize(pool->picked) && live < width && !stopped) {
            Core core;
            if (!core_try_take(&core))
                break;
            Child child = {};
            if (!child_start(pool->cases, pool, next, &child)) {
                core_release(&core);
                pool->verdicts[next].why = text_dup("fork failed");
                pool->verdicts[next].outcome = "ERROR";
                pool->verdicts[next].judged = true;
                next++;
                if (pool->first && pool_failure_reached(pool))
                    stopped = true;
                continue;
            }
            running.push_back(child);
            cores.push_back(core);
            live++;
            next++;
        }
        int status = 0;
        pid_t done = waitpid(-1, &status, WNOHANG);
        if (done < 0 && live)
            break;
        if (done <= 0) {
            /* nothing has ended, or nothing runs for want of a core: kill what ran past its deadline, then wait a little */
            int64_t now = monotonic_ns();
            for (Child &child : running) {
                int limit = pool->deadline_milliseconds(child.slot);
                if (!child.killed && limit > 0 &&
                    now - child.started_ns > int64_t{limit} * 1000000) {
                    child.killed = true;
                    kill(child.pid, SIGKILL);
                }
            }
            usleep(2000);
            continue;
        }
        for (int i = 0; i < std::ssize(running); i++)
            if (running[i].pid == done) {
                child_finish(pool, running[i], status);
                if (pool->first && pool->verdicts[running[i].slot].why &&
                    verdict_is_failure(pool->verdicts[running[i].slot].why) &&
                    pool_failure_reached(pool))
                    stopped = true;
                running[i] = running.back();
                running.pop_back();
                core_release(&cores.back());
                cores.pop_back();
                live--;
                break;
            }
    }
}

/* ---- persistent worker pool: width forked workers pulling slots dynamically ---- */

constexpr int max_workers = 64;

constexpr int fault_frames = 24;

/* what a worker's fault handler leaves for the supervisor: the signal, the address and the return addresses */
struct Fault {
    std::atomic<int> signal;
    uintptr_t address;
    int frame_count;
    std::array<void *, fault_frames> frames;
};

struct SharedState {
    std::array<Fault, 64> fault; /* per worker (max_workers) */
    std::atomic<int> next;
    std::atomic<bool> stop;
    std::atomic<int> failures; /* --maxfail: counted by every worker */
    std::array<std::atomic<int>, max_workers> current_slot;
    std::array<std::atomic<int64_t>, max_workers>
        started_ns; /* when the worker's case began (0: between cases) */
};

struct Worker {
    pid_t pid = 0;
    int verdict_fd = -1;
    int journal_fd = -1;
    int id = 0;
    int gen = 0;
    bool alive = false;
};

struct VerdictRecord {
    int slot;
    uint32_t length;
    uint32_t failed;     /* 0: the case passed (length 0), 1: why follows */
    double milliseconds; /* the judge's time */
};

bool write_all(int fd, const void *data, size_t n)
{
    const auto *p = static_cast<const char *>(data);
    while (n > 0) {
        ssize_t w = write(fd, p, n);
        if (w < 0 && errno == EINTR)
            continue;
        if (w <= 0)
            return false;
        p += w;
        n -= static_cast<size_t>(w);
    }
    return true;
}

SharedState *fault_shared = nullptr;
int fault_worker = 0;

[[noreturn]] void fault_handler(const port::FaultState &state)
{
    Fault &f = fault_shared->fault[static_cast<size_t>(fault_worker)];
    f.address = state.address;
    f.frame_count = std::min(state.frame_count, fault_frames);
    for (int i = 0; i < f.frame_count; i++)
        f.frames[static_cast<size_t>(i)] = state.frames[static_cast<size_t>(i)];
    f.signal.store(state.signal, std::memory_order_release);
    port::fault_die(state.signal); /* (the default action now) */
}

void worker_fault_handlers_install(SharedState *shared, int worker_id)
{
    fault_shared = shared;
    fault_worker = worker_id;
    port::fault_handlers_install(port::FaultCrashes, fault_handler,
                                 {.frames = true});
}

/* the evidence of a worker's fault as JSON members: signal, address, frames as module+offset */
char *fault_evidence(const SharedState *shared, int worker_id)
{
    const Fault &f = shared->fault[static_cast<size_t>(worker_id)];
    int signal = f.signal.load(std::memory_order_acquire);
    if (!signal)
        return nullptr;
    char *text =
        text_format(R"j("signal":%d,"address":"0x%llx","frames":[)j", signal,
                    static_cast<unsigned long long>(f.address));
    for (int i = 0; i < f.frame_count; i++) {
        const char *comma = ",";
        if (!i)
            comma = "";
        /* the module and the offset in it: the program's own frames resolve against its debug data */
        void *frame = f.frames[static_cast<size_t>(i)];
        Dl_info where = {};
        if (dladdr(frame, &where) && where.dli_fname)
            text = text_format(R"j(%s%s"%s+0x%llx")j", text, comma,
                               where.dli_fname,
                               static_cast<unsigned long long>(
                                   std::bit_cast<uintptr_t>(frame) -
                                   std::bit_cast<uintptr_t>(where.dli_fbase)));
        else
            text = text_format(R"j(%s%s"0x%llx")j", text, comma,
                               static_cast<unsigned long long>(
                                   std::bit_cast<uintptr_t>(frame)));
    }
    return text_format("%s]", text);
}

[[noreturn]] void worker_loop(Pool *pool, SharedState *shared, int worker_id,
                              int verdict_fd, int journal_fd)
{
    CheckCases *c = pool->cases;
    int total = static_cast<int>(pool->picked.size());
    worker_fault_handlers_install(shared, worker_id);
    for (;;) {
        if (shared->stop.load(std::memory_order_relaxed))
            break;
        const CaseCore core;
        int slot = shared->next.fetch_add(1, std::memory_order_relaxed);
        if (slot >= total)
            break;
        shared->current_slot[static_cast<size_t>(worker_id)].store(
            slot, std::memory_order_release);
        if (pool->started_by)
            pool->started_by[slot] = worker_id;
        shared->started_ns[static_cast<size_t>(worker_id)].store(
            monotonic_ns(), std::memory_order_release);
        /* record the case before running it, so a crash still leaves its exact prefix */
        int index = pool->picked[slot];
        const char *name = c->names[index];
        write_all(journal_fd, name, strlen(name));
        write_all(journal_fd, "\n", 1);
        double began = port::clock_seconds();
        char *why = c->judge(c->context, index);
        /* a pass is a record too: a slot with none was never judged */
        VerdictRecord rec = {.slot = slot,
                             .length = 0,
                             .failed = why != nullptr,
                             .milliseconds =
                                 (port::clock_seconds() - began) * 1e3};
        if (why)
            rec.length = static_cast<uint32_t>(strlen(why));
        if (!write_all(verdict_fd, &rec, sizeof rec) ||
            !write_all(verdict_fd, why, rec.length))
            _exit(3);
        if (why) {
            bool failure = verdict_is_failure(why);
            free(why);
            if (pool->first && failure &&
                shared->failures.fetch_add(1) + 1 >= pool->max_failures)
                shared->stop.store(true, std::memory_order_relaxed);
        }
        shared->started_ns[static_cast<size_t>(worker_id)].store(
            0, std::memory_order_release);
        shared->current_slot[static_cast<size_t>(worker_id)].store(
            -1, std::memory_order_release);
    }
    _exit(0);
}

bool worker_spawn(Pool *pool, SharedState *shared, Worker *w)
{
    std::array<char, 4096> vpath = {}, jpath = {};
    int vfd = port::file_temporary("verdict", vpath.data(), vpath.size());
    int jfd = port::file_temporary("journal", jpath.data(), jpath.size());
    if (vfd < 0 || jfd < 0) {
        if (vfd >= 0)
            port::file_temporary_close(vfd, vpath.data());
        if (jfd >= 0)
            port::file_temporary_close(jfd, jpath.data());
        return false;
    }
    shared->current_slot[static_cast<size_t>(w->id)].store(
        -1, std::memory_order_relaxed);
    fflush(nullptr);
    pid_t pid = fork();
    if (pid < 0) {
        close(vfd);
        close(jfd);
        return false;
    }
    if (pid == 0)
        worker_loop(pool, shared, w->id, vfd, jfd);
    w->pid = pid;
    w->verdict_fd = vfd;
    w->journal_fd = jfd;
    w->alive = true;
    return true;
}

bool worker_read_verdicts(Pool *pool, int fd)
{
    size_t n = 0;
    char *buf = bytes_of(fd, &n);
    bool any_failed = false;
    size_t pos = 0;
    while (pos + sizeof(VerdictRecord) <= n) {
        VerdictRecord rec = {};
        memcpy(&rec, buf + pos, sizeof rec);
        pos += sizeof rec;
        if (pos + rec.length > n)
            break;
        if (rec.slot >= 0 && rec.slot < std::ssize(pool->picked)) {
            pool->verdicts[rec.slot].judged = true;
            pool->verdicts[rec.slot].milliseconds = rec.milliseconds;
            if (rec.failed) {
                char *why = static_cast<char *>(malloc(rec.length + 1));
                memcpy(why, buf + pos, rec.length);
                why[rec.length] = 0;
                pool->verdicts[rec.slot].why = why;
                any_failed = true;
            }
        }
        pos += rec.length;
    }
    free(buf);
    return any_failed;
}

void worker_save_journal(const Pool *pool, int worker_id, int gen,
                         int journal_fd)
{
    if (!pool->journal_dir)
        return;
    size_t n = 0;
    char *text = bytes_of(journal_fd, &n);
    if (n > 0) {
        char *path = text_format("%s/worker-%d-%d.log", pool->journal_dir,
                                 worker_id, gen);
        if (FILE *f = fopen(path, "wb")) {
            fwrite(text, 1, n, f);
            fclose(f);
            fprintf(stderr,
                    "%s: worker %d log saved: %s (reproduce: vtest %s "
                    "-j 1 --replay %s)\n",
                    pool->cases->suite, worker_id, path, pool->cases->suite,
                    path);
        }
        free(path);
    }
    free(text);
}

} // namespace

void run_forked(Pool *pool, int width)
{
    if (pool->isolate || width <= 0 || std::ssize(pool->picked) <= 1) {
        run_isolated(pool, std::max(width, 1));
        return;
    }
    width = std::min(width, max_workers);
    width = std::min(width, static_cast<int>(pool->picked.size()));
    void *mem = mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        run_isolated(pool, width);
        return;
    }
    auto *shared = static_cast<SharedState *>(mem);
    size_t slots = pool->picked.size() * sizeof(int);
    void *who = mmap(nullptr, slots, PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (who != MAP_FAILED) {
        pool->started_by = static_cast<int *>(who);
        for (int i = 0; i < std::ssize(pool->picked); i++)
            pool->started_by[i] = -1;
    }
    shared->next.store(0, std::memory_order_relaxed);
    shared->failures.store(0, std::memory_order_relaxed);
    shared->stop.store(false, std::memory_order_relaxed);
    for (int i = 0; i < max_workers; i++) {
        shared->current_slot[static_cast<size_t>(i)].store(
            -1, std::memory_order_relaxed);
        shared->started_ns[static_cast<size_t>(i)].store(
            0, std::memory_order_relaxed);
    }

    std::array<Worker, max_workers> workers = {};
    std::array<bool, max_workers> timed_out = {};
    int live = 0;
    for (int i = 0; i < width; i++) {
        workers[static_cast<size_t>(i)].id = i;
        if (worker_spawn(pool, shared, &workers[static_cast<size_t>(i)]))
            live++;
    }
    if (live == 0) {
        munmap(mem, sizeof(SharedState));
        if (pool->started_by) {
            munmap(pool->started_by, slots);
            pool->started_by = nullptr;
        }
        run_isolated(pool, width);
        return;
    }
    while (live > 0) {
        int status = 0;
        pid_t done = waitpid(-1, &status, WNOHANG);
        if (done == 0) {
            /* nothing has ended: a case past its deadline is killed, here, where a hung worker cannot stop the check */
            if (pool->deadline_override != 0) {
                int64_t now = monotonic_ns();
                for (int i = 0; i < width; i++) {
                    Worker &w = workers[static_cast<size_t>(i)];
                    int64_t began =
                        shared->started_ns[static_cast<size_t>(i)].load(
                            std::memory_order_acquire);
                    if (!w.alive || timed_out[static_cast<size_t>(i)] || !began)
                        continue;
                    int slot =
                        shared->current_slot[static_cast<size_t>(i)].load(
                            std::memory_order_acquire);
                    if (slot < 0)
                        continue;
                    int limit = pool->deadline_milliseconds(slot);
                    if (now - began > int64_t{limit} * 1000000) {
                        /* the worker may have finished that case and begun another since: the kill is for this one */
                        if (shared->started_ns[static_cast<size_t>(i)].load(
                                std::memory_order_acquire) != began)
                            continue;
                        timed_out[static_cast<size_t>(i)] = true;
                        kill(w.pid, SIGKILL);
                    }
                }
            }
            timespec ms = {.tv_sec = 0, .tv_nsec = 1000000};
            nanosleep(&ms, nullptr);
            continue;
        }
        if (done < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        for (int i = 0; i < width; i++) {
            Worker &w = workers[static_cast<size_t>(i)];
            if (!w.alive || w.pid != done)
                continue;
            w.alive = false;
            live--;
            shared->started_ns[static_cast<size_t>(i)].store(
                0,
                std::
                    memory_order_release); /* (a respawned worker is not judged by its dead predecessor's case) */
            bool had_failure = worker_read_verdicts(pool, w.verdict_fd);
            bool crashed = WIFSIGNALED(status) ||
                           (WIFEXITED(status) && WEXITSTATUS(status));
            if (crashed) {
                int slot = shared->current_slot[static_cast<size_t>(i)].load(
                    std::memory_order_acquire);
                if (slot >= 0 && slot < std::ssize(pool->picked) &&
                    !pool->verdicts[slot].judged) {
                    pool->verdicts[slot].judged = true;
                    pool->verdicts[slot].evidence = fault_evidence(shared, i);
                    if (timed_out[static_cast<size_t>(i)]) {
                        pool->verdicts[slot].why = text_format(
                            "the case ran past %d ms and its worker was killed",
                            pool->deadline_milliseconds(slot));
                        pool->verdicts[slot].outcome = "TIMEOUT";
                    } else if (WIFSIGNALED(status)) {
                        pool->verdicts[slot].why =
                            text_format("crashed: signal %d", WTERMSIG(status));
                        pool->verdicts[slot].outcome = "CRASH";
                    } else {
                        pool->verdicts[slot].why = text_format(
                            "the judge exited with %d", WEXITSTATUS(status));
                        pool->verdicts[slot].outcome = "ERROR";
                    }
                }
                had_failure = true;
                if (pool->first &&
                    shared->failures.fetch_add(1) + 1 >= pool->max_failures)
                    shared->stop.store(true, std::memory_order_relaxed);
            }
            if (had_failure)
                worker_save_journal(pool, i, w.gen, w.journal_fd);
            close(w.verdict_fd);
            close(w.journal_fd);
            if (crashed && !shared->stop.load(std::memory_order_relaxed) &&
                shared->next.load(std::memory_order_relaxed) <
                    std::ssize(pool->picked)) {
                w.gen++;
                timed_out[static_cast<size_t>(i)] = false;
                shared->fault[static_cast<size_t>(i)].signal.store(
                    0, std::memory_order_relaxed);
                if (worker_spawn(pool, shared, &w))
                    live++;
            }
            break;
        }
    }
    if (pool->started_by) {
        for (int i = 0; i < std::ssize(pool->picked); i++)
            pool->verdicts[i].worker = pool->started_by[i];
        munmap(pool->started_by, slots);
        pool->started_by = nullptr;
    }
    munmap(mem, sizeof(SharedState));
}

} // namespace vtest_suite
