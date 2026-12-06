/*
 * job-buffer.c: the growing text buffer (struct buf) the job builds its predefines, command-line and
 * include lists and dependency text in.
 *
 * A buffer starts in the job's per-thread region (4 slots in driver_buffer_pool, taken by driver_job_run_one, 16 MB each,
 * driver_buffer_region[0..3]) and moves to an anonymous mapping when it outgrows it; driver_buffer_free gives back whichever it
 * holds.  A buffer is only ever used by the job's own thread.  Allocation failure aborts: a job has
 * no way to go on without its text.
 */
#include "driver-internal.h"
#include "common/fail.h"

constexpr auto DRIVER_BUFFER_REGION_SIZE = 1u << 24;

namespace driver
{
port::JobRegionPool buffer_pool = VJOB_REGION_POOL_INIT(4);
_Thread_local port::JobRegion *buffer_region; /* this job's (driver_job_run) */

VPRIV void buffer_append(driver::Buffer *b, const char *s, size_t n)
{
    if (b->length + n + 256 > b->capacity) {
        size_t nc;
        if (b->capacity) {
            nc = b->capacity * 2;
        } else {
            nc = DRIVER_BUFFER_REGION_SIZE;
        }
        char *np;

        while (nc < b->length + n + 256)
            nc *= 2;
        if (!b->capacity && b->region && nc == DRIVER_BUFFER_REGION_SIZE) {
            b->data = static_cast<char *>(port::job_region_acquire(
                b->region, DRIVER_BUFFER_REGION_SIZE, "ppdriver.buf"));
            b->capacity = DRIVER_BUFFER_REGION_SIZE;
            goto put;
        }
        np = static_cast<char *>(mmap(nullptr, nc, PROT_READ | PROT_WRITE,
                                      MAP_PRIVATE | MAP_ANON, -1, 0));
        if (np == MAP_FAILED)
            common::out_of_memory();
        if (b->data) {
            memcpy(np, b->data, b->length);
            if (b->region)
                port::job_region_release(b->region, b->length);
            else
                munmap(b->data, b->capacity);
        }
        b->region = nullptr;
        b->data = np;
        b->capacity = nc;
    }
put:
    memcpy(b->data + b->length, s, n);
    b->length += n;
}

VPRIV void buffer_append_string(driver::Buffer *b, const char *s)
{
    driver::buffer_append(b, s, strlen(s));
}

VPRIV void buffer_append_define(driver::Buffer *b, const char *d)
{
    const char *eq = strchr(d, '=');

    driver::buffer_append_string(b, "#define ");
    if (eq) {
        driver::buffer_append(b, d, static_cast<size_t>(eq - d));
        driver::buffer_append_string(b, " ");
        driver::buffer_append_string(b, eq + 1);
    } else {
        driver::buffer_append_string(b, d);
        driver::buffer_append_string(b, " 1");
    }
    driver::buffer_append_string(b, "\n");
}

VPRIV void buffer_free(driver::Buffer *b)
{
    if (b->data && b->region)
        port::job_region_release(b->region, b->length + 256);
    else if (b->data)
        munmap(b->data, b->capacity);
    b->data = nullptr;
    b->length = b->capacity = 0;
}

} // namespace driver
