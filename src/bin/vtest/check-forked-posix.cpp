#include <algorithm>
#include <array>
#include <atomic>
#include <sys/mman.h>
#include "check-internal.h"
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
};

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
        _exit(0);
    }
    child->pid = pid;
    child->fd = fd;
    child->slot = slot;
    return true;
}

void child_finish(Pool *pool, const Child &child, int status)
{
    char *result = nullptr;
    if (WIFSIGNALED(status))
        result = text_format("crashed: signal %d", WTERMSIG(status));
    else if (WEXITSTATUS(status))
        result = text_format("the judge exited with %d", WEXITSTATUS(status));
    else {
        size_t length = 0;
        char *text = bytes_of(child.fd, &length);
        if (length)
            result = text;
        else
            free(text);
    }
    close(child.fd);
    pool->verdicts[child.slot].why = result;
}

void run_isolated(Pool *pool, int width)
{
    Array<Child> running;
    int next = 0, live = 0;
    while (next < pool->picked.n || live) {
        while (next < pool->picked.n && live < width) {
            Child child = {};
            if (!child_start(pool->cases, pool, next, &child)) {
                pool->verdicts[next].why = text_dup("fork failed");
                next++;
                continue;
            }
            running.add() = child;
            live++;
            next++;
        }
        int status = 0;
        pid_t done = waitpid(-1, &status, 0);
        if (done < 0)
            break;
        for (int i = 0; i < running.n; i++)
            if (running[i].pid == done) {
                child_finish(pool, running[i], status);
                running[i] = running[running.n - 1];
                running.n--;
                live--;
                break;
            }
    }
}

/* ---- persistent worker pool: width forked workers pulling slots dynamically ---- */

constexpr int max_workers = 64;

struct SharedState {
    std::atomic<int> next;
    std::atomic<bool> stop;
    std::array<std::atomic<int>, max_workers> current_slot;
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

[[noreturn]] void worker_loop(Pool *pool, SharedState *shared, int worker_id,
                              int verdict_fd, int journal_fd)
{
    CheckCases *c = pool->cases;
    int total = pool->picked.n;
    for (;;) {
        if (shared->stop.load(std::memory_order_relaxed))
            break;
        int slot = shared->next.fetch_add(1, std::memory_order_relaxed);
        if (slot >= total)
            break;
        shared->current_slot[static_cast<size_t>(worker_id)].store(
            slot, std::memory_order_release);
        /* record the case before running it, so a crash still leaves its exact prefix */
        int index = pool->picked[slot];
        const char *name = c->names[index];
        write_all(journal_fd, name, strlen(name));
        write_all(journal_fd, "\n", 1);
        char *why = c->judge(c->context, index);
        if (why) {
            VerdictRecord rec = {.slot = slot,
                                 .length = static_cast<uint32_t>(strlen(why))};
            if (!write_all(verdict_fd, &rec, sizeof rec) ||
                !write_all(verdict_fd, why, rec.length))
                _exit(3);
            free(why);
            if (pool->first)
                shared->stop.store(true, std::memory_order_relaxed);
        }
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
        if (rec.slot >= 0 && rec.slot < pool->picked.n) {
            char *why = static_cast<char *>(malloc(rec.length + 1));
            memcpy(why, buf + pos, rec.length);
            why[rec.length] = 0;
            pool->verdicts[rec.slot].why = why;
            any_failed = true;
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
                    "%s: worker %d log saved: %s (reproduce: vtest suite %s "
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
    if (pool->isolate || width <= 0 || pool->picked.n <= 1) {
        run_isolated(pool, std::max(width, 1));
        return;
    }
    width = std::min(width, max_workers);
    width = std::min(width, pool->picked.n);
    void *mem = mmap(nullptr, sizeof(SharedState), PROT_READ | PROT_WRITE,
                     MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (mem == MAP_FAILED) {
        run_isolated(pool, width);
        return;
    }
    auto *shared = static_cast<SharedState *>(mem);
    shared->next.store(0, std::memory_order_relaxed);
    shared->stop.store(false, std::memory_order_relaxed);
    for (int i = 0; i < max_workers; i++)
        shared->current_slot[static_cast<size_t>(i)].store(
            -1, std::memory_order_relaxed);

    std::array<Worker, max_workers> workers = {};
    int live = 0;
    for (int i = 0; i < width; i++) {
        workers[static_cast<size_t>(i)].id = i;
        if (worker_spawn(pool, shared, &workers[static_cast<size_t>(i)]))
            live++;
    }
    if (live == 0) {
        munmap(mem, sizeof(SharedState));
        run_isolated(pool, width);
        return;
    }
    while (live > 0) {
        int status = 0;
        pid_t done = waitpid(-1, &status, 0);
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
            bool had_failure = worker_read_verdicts(pool, w.verdict_fd);
            bool crashed = WIFSIGNALED(status) ||
                           (WIFEXITED(status) && WEXITSTATUS(status));
            if (crashed) {
                int slot = shared->current_slot[static_cast<size_t>(i)].load(
                    std::memory_order_acquire);
                if (slot >= 0 && slot < pool->picked.n &&
                    !pool->verdicts[slot].why) {
                    if (WIFSIGNALED(status))
                        pool->verdicts[slot].why =
                            text_format("crashed: signal %d", WTERMSIG(status));
                    else
                        pool->verdicts[slot].why = text_format(
                            "the judge exited with %d", WEXITSTATUS(status));
                }
                had_failure = true;
                if (pool->first)
                    shared->stop.store(true, std::memory_order_relaxed);
            }
            if (had_failure)
                worker_save_journal(pool, i, w.gen, w.journal_fd);
            close(w.verdict_fd);
            close(w.journal_fd);
            if (crashed && !shared->stop.load(std::memory_order_relaxed) &&
                shared->next.load(std::memory_order_relaxed) < pool->picked.n) {
                w.gen++;
                if (worker_spawn(pool, shared, &w))
                    live++;
            }
            break;
        }
    }
    munmap(mem, sizeof(SharedState));
}

} // namespace vtest_suite
