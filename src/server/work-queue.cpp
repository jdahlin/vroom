/*
 * work-queue.c: the fixed-size queue of accepted sockets waiting for a worker thread (or, with
 * --shared-pool, for a pool job to take them).
 *
 * The accept loop pushes, workers pop; vccd_queue_lock guards the ring (vccd_queue_head and vccd_queue_tail grow without bound and
 * are used modulo VCCD_QUEUE_SIZE).  vccd_active_count counts connections taken and not yet answered; it is raised
 * under vccd_queue_lock when a socket leaves the queue, so the restart and the exit drain (which wait for it to
 * reach zero or one) never see a socket in neither place.  A full queue closes the connection: the
 * shim reports an error.
 */
#include "vccd-internal.h"

namespace vccd
{

int queue_fds[VCCD_QUEUE_SIZE];
unsigned queue_head, queue_tail;
pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t queue_condition = PTHREAD_COND_INITIALIZER;

/* false: the queue is full and fd was closed (the shim reports an error) */
VPRIV bool queue_push(int fd)
{
    {
        VLOCK(vccd::queue_lock);
        if (vccd::queue_tail - vccd::queue_head < VCCD_QUEUE_SIZE) {
            vccd::queue_fds[vccd::queue_tail++ % VCCD_QUEUE_SIZE] = fd;
            pthread_cond_signal(&vccd::queue_condition);
            return true;
        }
    }
    close(fd);
    return false;
}
std::atomic<int> active_count;
VPRIV int queue_pop(void)
{
    int fd;

    VLOCK(vccd::queue_lock);
    while (vccd::queue_head == vccd::queue_tail)
        pthread_cond_wait(&vccd::queue_condition, &vccd::queue_lock);
    fd = vccd::queue_fds[vccd::queue_head++ % VCCD_QUEUE_SIZE];
    std::atomic_fetch_add(
        &vccd::active_count,
        1); /* under the lock: vccd_server_drain_exit never sees it in neither place */
    return fd;
}

/* the shared pool's jobs: one socket each, or -1 when a restart already
   answered the queued ones */
VPRIV int queue_pop_try(void)
{
    VLOCK(vccd::queue_lock);
    if (vccd::queue_head == vccd::queue_tail)
        return -1;
    std::atomic_fetch_add(&vccd::active_count, 1);
    return vccd::queue_fds[vccd::queue_head++ % VCCD_QUEUE_SIZE];
}

} // namespace vccd
