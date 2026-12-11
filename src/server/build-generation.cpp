/*
 * build-generation.c: tell one make invocation from the next, flush the caches between them, and
 * restart the server when it has grown too large.
 *
 * The caches (files, directories, includes, diagnostics store) answer "what is at this path" for the
 * server's life, and files change between builds, so vccd_generation_enter runs at the start of every request
 * under vccd_generation_lock: a process group not seen lately is a new build (the details are below).  vccd_generation_leave
 * ends the request.  vccd_generation_enter returns 1 (answer VCCD_STATUS_RETRY: a restart is under way) or 2 (the
 * same, and this worker then calls vccd_generation_restart); the shim sends the request again.  The restart is
 * the only way to free memory, since every cache and the identifier table only grow: it happens at a
 * build boundary with no job running, or when the identifier table is full (every later TU would
 * fail).  The restart execs the server on the same listening socket, so clients wait in the backlog.
 * Everything here is called from worker threads (or shared-pool jobs) and the accept loop
 * (vccd_accept_park); the group table and vccd_generation_running_count are under vccd_generation_lock, the queue under vccd_queue_lock.
 */
#include "port/fd.h"
#include "port/sync.h"
#include "vccd-internal.h"

/*
 * Builds.  The caches answer "what is at this path" for the server's life;
 * between builds files change.  A request from a process group the server
 * has not seen lately is a new make invocation: if no job is running, the
 * file, directory and include caches are emptied first (old entries stay
 * allocated, so nothing in flight dangles).  If jobs are running the caches
 * stay and nothing waits, but a new cache epoch begins (vcache_new_epoch):
 * every cached file, directory and include answer is checked against the
 * file system once (a stat, no lock held) before the next lookup uses it,
 * and an answer that no longer holds is dropped and found again.  Two makes
 * through one server thus share the caches instead of draining each other,
 * and a file edited between them is seen.
 * A group stays known for VCCD_GENERATION_KEEP_MILLISECONDS after its last request, so a make with
 * gaps between its jobs does not look new when it comes back.
 */
#define VCCD_GENERATION_KEEP_MILLISECONDS 10000.0
constexpr auto VCCD_GENERATION_GROUPS_MAX = 64;

namespace vccd
{
static port::Mutex generation_lock = PORT_MUTEX_INIT;
static struct {
    uint32_t pgrp;
    double ms;
} generation_groups[VCCD_GENERATION_GROUPS_MAX];
static int generation_group_count, generation_running_count;
std::atomic<unsigned long> flush_count;

int restart_argc, listen_fd = -1;
char **restart_argv;
const char *socket_path;
std::atomic<int> generation_restart_pending;

/* resident memory in MB */
static size_t generation_resident_megabytes()
{
#ifdef __APPLE__
    struct mach_task_basic_info ti;
    mach_msg_type_number_t n = MACH_TASK_BASIC_INFO_COUNT;

    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, (task_info_t)&ti,
                  &n) != KERN_SUCCESS)
        return 0;
    return (size_t)(ti.resident_size >> 20);
#else
    long pages = 0, res = 0;
    FILE *f = fopen("/proc/self/statm", "r");

    if (f && fscanf(f, "%ld %ld", &pages, &res) != 2)
        res = 0;
    if (f)
        fclose(f);
    return static_cast<size_t>(res) *
               static_cast<size_t>(sysconf(_SC_PAGESIZE)) >>
           20;
#endif
}

/*
 * Memory: every cache only grows.  At a build boundary, with no job running,
 * a server above VCC_RESTART_MB resident (default 6144) starts over: every
 * request it holds or has queued is answered VCCD_STATUS_RETRY (the shim
 * sends it again), then it execs itself on the same listening socket.
 * vccd_generation_restart_is_due() decides (vccd_generation_enter, idle); the worker that saw it answers its
 * own request and calls vccd_generation_restart(), which returns only if exec fails.
 */
static bool generation_restart_is_due()
{
    const char *e = getenv("VCC_RESTART_MB");
    size_t lim;
    if (e) {
        lim = strtoul(e, nullptr, 10);
    } else {
        lim = 6144;
    }

    return vccd::listen_fd >= 0 && vccd::self_executable[0] &&
           vccd::generation_resident_megabytes() >= lim;
}

/* the accept loop: during a restart it accepts nothing more (connections
   wait in the kernel's backlog for the new process) */
static std::atomic<int> accept_parked;

VPRIV void accept_park()
{
    if (!std::atomic_load(&vccd::generation_restart_pending))
        return;
    std::atomic_store(&vccd::accept_parked, 1);
    while (std::atomic_load(
        &vccd::
            generation_restart_pending)) /* (until the exec, or its failure) */
        port::sleep_microseconds(1000);
    std::atomic_store(&vccd::accept_parked, 0);
}

VPRIV void generation_restart()
{
    while (!std::atomic_load(&vccd::accept_parked))
        port::sleep_microseconds(1000);
    for (
        ;
        ;) { /* the other workers answer what they took (vccd_active_count counts us too) */
        port::mutex_lock(&vccd::queue_lock);
        if (std::atomic_load(&vccd::active_count) == 1) {
            while (vccd::queue_head !=
                   vccd::queue_tail) { /* still queued: never read */
                int c = vccd::queue_fds[vccd::queue_head++ % VCCD_QUEUE_SIZE];
                auto st = static_cast<int32_t>(VCCD_STATUS_RETRY);

                (void)!port::file_write_bytes(c, &st, sizeof(st));
                port::file_close(c);
            }
            break; /* (vccd_queue_lock stays held: nobody takes another) */
        }
        port::mutex_unlock(&vccd::queue_lock);
        port::sleep_microseconds(1000);
    }
    {
        char fd[16],
            **av = static_cast<char **>(calloc(
                static_cast<size_t>(vccd::restart_argc) + 3, sizeof(char *)));
        int k = 0;

        for (int i = 0; i < vccd::restart_argc; i++) {
            if (!strcmp(vccd::restart_argv[i], "--listen-fd")) {
                i++;
                continue;
            }
            av[k++] = vccd::restart_argv[i];
        }
        snprintf(fd, sizeof(fd), "%d", vccd::listen_fd);
        av[k++] = "--listen-fd", av[k++] = fd, av[k] = nullptr;
        const char *fullness = "not full";
        if (common::tables_full.load())
            fullness = "full";
        fprintf(stderr,
                "vccd: restarting (%zu MB resident; identifier table %s)\n",
                vccd::generation_resident_megabytes(), fullness);
        vccd::counters_print();
        fcntl(vccd::listen_fd, F_SETFD, 0);
        fcntl(vccd::listen_fd, F_SETFL, 0);
        execv(vccd::self_executable, av);
        perror("vccd: restart"); /* go on with the old process */
        fcntl(vccd::listen_fd, F_SETFD, FD_CLOEXEC);
        fcntl(vccd::listen_fd, F_SETFL, port::OPEN_NONBLOCK);
        std::atomic_store(&vccd::generation_restart_pending, 0);
        port::mutex_unlock(&vccd::queue_lock);
    }
}

/* A shim of another build sent a request.  A server with nothing running
   starts over from its binary on disk (the new build, after a rebuild) and the
   shim sends the request again: no stale socket to clean up by hand.  1: the
   restart is under way; 2: answer RETRY, then restart; 0: busy or not
   restartable, answer VCCD_STATUS_MISMATCH. */
VPRIV int generation_mismatch_enter()
{
    VLOCK(vccd::generation_lock);
    if (std::atomic_load(&vccd::generation_restart_pending))
        return 1;
    if (vccd::generation_running_count || vccd::listen_fd < 0 ||
        !vccd::self_executable[0])
        return 0;
    std::atomic_store(&vccd::generation_restart_pending, 1);
    return 2;
}

/* 1: answer VCCD_STATUS_RETRY (the server is restarting); 2: the same, and
   then restart (vccd_generation_restart) */
VPRIV int generation_enter(uint32_t pgrp)
{
    VLOCK(vccd::generation_lock);
    if (std::atomic_load(&vccd::generation_restart_pending))
        return 1;
    if (std::atomic_load(&common::tables_full) &&
        !vccd::generation_running_count && vccd::listen_fd >= 0 &&
        vccd::self_executable[0]) {
        /* identifiers are never freed: a full table fails every later TU */
        std::atomic_store(&vccd::generation_restart_pending, 1);
        return 2;
    }
    if (pgrp) {
        double t = vccd::clock_milliseconds();
        int i, k = 0;

        for (i = 0; i < vccd::generation_group_count; i++)
            if (vccd::generation_groups[i].pgrp == pgrp)
                break;
        if (i == vccd::generation_group_count) { /* a new build */
            if (vccd::generation_group_count &&
                !vccd::generation_running_count) {
                if (vccd::generation_restart_is_due()) {
                    std::atomic_store(&vccd::generation_restart_pending, 1);
                    return 2;
                }
                lex::cache_flush();
                pp::directory_cache_flush();
                vccd::diagnostics_build_new();
                pp::include_cache_flush();
                std::atomic_fetch_add(&vccd::flush_count, 1);
            } else if (
                vccd::
                    generation_group_count) { /* jobs are running: keep the caches, but check each answer once before it is reused */
                lex::vcache_new_epoch();
            }
            for (int j = 0; j < vccd::generation_group_count;
                 j++) /* forget the groups long gone */
                if (t - vccd::generation_groups[j].ms <
                    VCCD_GENERATION_KEEP_MILLISECONDS)
                    vccd::generation_groups[k++] = vccd::generation_groups[j];
            if (k < VCCD_GENERATION_GROUPS_MAX) {
                vccd::generation_group_count = k;
            } else {
                vccd::generation_group_count = VCCD_GENERATION_GROUPS_MAX - 1;
            } /* (all live: the last one makes room) */
            i = vccd::generation_group_count++;
            vccd::generation_groups[i].pgrp = pgrp;
        }
        vccd::generation_groups[i].ms = t;
    }
    vccd::generation_running_count++;
    return 0;
}

VPRIV void generation_leave()
{
    VLOCK(vccd::generation_lock);
    vccd::generation_running_count--;
} /* connections taken by a worker, not yet answered */

} // namespace vccd
