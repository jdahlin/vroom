/* What runs one accepted connection (receive, run, answer), the threads that
   run them, and the drain at exit.
 *
 * Two ways to run connections (vccd.c chooses at start):
 *   - worker threads (the default): -j N of them (2 x online CPUs), each
 *     taking sockets from the queue and doing everything itself, waits
 *     included;
 *   - --shared-pool / VCCD_SHARED_POOL=1: the accept thread spawns one job of
 *     the shared pool (port/task.cpp) per socket; at most the budget (-j,
 *     VCC_JOBS, else the granted cores) run CPU work at once, and every wait
 *     of a job (the request from a silent client, the reply, a generation
 *     drain, a child, the backend, a link lock) is a blocking region, so the
 *     core goes to the next queued job meanwhile
 *     (doc/quality/WORK-scheduler.md 1.4).
 * Either way a connection is served start to end on one thread: its context
 * (driver_client_connection, the request buffers) is in thread-locals. */
#include "common/attributes.h"
#include "port/fd.h"
#include "vccd-internal.h"

namespace vccd
{

/* the request buffers of this thread: mmap'ed once, kept for its life */
static vccd::Worker *worker_buffers_get()
{
    static thread_local vccd::Worker w;

    if (!w.raw) {
        w.raw = static_cast<char *>(
            mmap(nullptr, sizeof(VccdRequestHeader) + VCCD_PROTOCOL_PAYLOAD_MAX,
                 PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
        w.strings = static_cast<char **>(
            mmap(nullptr, VCCD_STRINGS_MAX * sizeof(char *),
                 PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0));
        if (w.raw == MAP_FAILED || w.strings == MAP_FAILED) {
            perror("vccd: mmap");
            exit(1);
        }
    }
    return &w;
}

/* one connection, taken from the queue (counted in vccd_active_count): receive the
   request, run it, answer, close */
static void worker_connection_serve(vccd::Worker *w, int conn)
{
    vccd::Request r;
    int32_t status = 127;
    const char *kind = "bad";
    double t0 = vccd::clock_milliseconds();
    bool got;
    int i;

    port::task_blocking_begin(); /* a client that has not sent yet: up to 2 s */
    got = vccd::request_receive(w, conn, &r);
    port::task_blocking_end();
    if (got) {
        auto *h = reinterpret_cast<VccdRequestHeader *>(w->raw);

        bool mismatch = h->build_id && vccd::self_build_id &&
                        h->build_id != vccd::self_build_id;
        int g0;
        if (mismatch) {
            g0 = vccd::generation_mismatch_enter();
        } else {
            g0 = 0;
        }

        if (mismatch && !g0) {
            status = static_cast<int32_t>(VCCD_STATUS_MISMATCH),
            kind = "mismatch";
        } else {
            /* a diagnostics query belongs to no build: it must not end the one it asks about */
            bool q =
                r.argc == 2 && !strncmp(r.argv[1], "--vccd-diagnostics", 18);
            int g;

            port::
                task_blocking_begin(); /* (waits while another build drains) */
            if (mismatch) {
                g = g0;
            } else {
                g = vccd::generation_enter(q ? 0 : h->process_group);
            }
            port::task_blocking_end();
            if (g) {
                status = static_cast<int32_t>(VCCD_STATUS_RETRY),
                kind = "retry";
                if (g ==
                    2) { /* answer first: the exec drops every fd we hold */
                    (void)vccd::fd_write_full(conn,
                                              reinterpret_cast<char *>(&status),
                                              sizeof(status));
                    port::fd_close(conn);
                    for (i = 0; i < 3; i++)
                        if (r.fds[i] >= 0)
                            port::fd_close(r.fds[i]), r.fds[i] = -1;
                    vccd::generation_restart();
                    conn = port::fd_open(
                        "/dev/null",
                        port::OPEN_RDWR); /* (exec failed: the close below) */
                }
            } else {
                driver::client_connection = conn;
                status = vccd::request_handle(&r, &kind);
                driver::client_connection = -1;
                vccd::generation_leave();
            }
        }
    }
    port::task_blocking_begin();
    (void)vccd::fd_write_full(conn, reinterpret_cast<char *>(&status),
                              sizeof(status));
    port::fd_close(conn);
    for (i = 0; i < 3; i++)
        if (r.fds[i] >= 0)
            port::fd_close(r.fds[i]);
    port::task_blocking_end();
    vccd::request_log(&r, kind, status, t0);
    std::atomic_fetch_sub(&vccd::active_count, 1);
}

VPRIV void *worker_main(void *arg)
{
    vccd::Worker *w = vccd::worker_buffers_get();

    (void)arg;
    for (;;)
        vccd::worker_connection_serve(
            w, vccd::queue_pop()); /* (counts itself in vccd_active_count) */
    /* not reached: the loop above never ends */
}

/* --shared-pool: one job per accepted socket (spawned by the accept thread
   after vccd_queue_push); the socket waits in the queue, so a restart can still
   answer the ones no job has taken */
VPRIV void worker_pool_job(void *arg)
{
    int conn = vccd::queue_pop_try();

    (void)arg;
    if (conn >= 0)
        vccd::worker_connection_serve(vccd::worker_buffers_get(), conn);
}

/* SIGTERM: no new connections; the queued and running jobs finish, then exit */
VPRIV VNORETURN void server_drain_exit(int ls, const char *sock)
{
    port::fd_close(ls);
    port::path_remove(sock);
    for (;;) {
        bool idle;

        {
            VLOCK(vccd::queue_lock);
            idle = vccd::queue_head == vccd::queue_tail &&
                   !std::atomic_load(&vccd::active_count);
        }
        if (idle)
            exit(0);
        port::sleep_microseconds(5000);
    }
}

} // namespace vccd
