/*
 * vjob_region: anonymous regions kept from one compile job to the next.
 *
 * A job used to mmap its tables (MAP_NORESERVE, gigabytes of address space)
 * and munmap them at the end: two syscalls per table and a page fault for
 * every page it touched, every job.  A vjob_region is mapped once and handed back
 * with vjob_region_release, which zeroes the bytes the job may have written (memset of
 * dirty pages: ~0.15 us per 16 KB page against ~1 us for a fault), so the
 * next job starts on zero, already-faulted memory.
 *
 * The regions of one job come as a set from a process-wide pool (one mutex
 * operation per job), so they outlive the thread that used them (v++ --batch
 * starts threads per pass) and there are only as many sets as jobs that ran
 * at the same time:
 *
 *   static vjob_region_pool pool = VJOB_REGION_POOL_INIT(3);
 *   vjob_region *r = vjob_region_pool_take(&pool);
 *   char *p = vjob_region_acquire(&r[0], n, "name");	// >= n bytes, all zero
 *   ...
 *   vjob_region_release(&r[0], used);			// bytes [0, used) may be dirty
 *   vjob_region_release(&r[1], VJOB_REGION_SCRATCH);		// contents need not be zero next time
 *   vjob_region_pool_give(&pool, r);
 *
 * A scratch region is one the code always writes before it reads (stacks,
 * per-function buffers): it is handed back as is.  Beyond VJOB_REGION_KEEP bytes a
 * zeroed region gets fresh pages (one mmap) instead, so a huge job does not
 * leave the pool holding its memory.
 *
 * Debugging (environment, read once): VCC_VMREG_CHECK=1 verifies at every put
 * that no resident page past `used` holds a nonzero byte (a wrong hint) and
 * fills the resident pages of scratch regions with 0xa5 (a wrong scratch
 * claim then changes the output); VCC_VMREG_STATS=1 prints per region the
 * resident bytes handed back.  Both use mincore and are slow.
 */
#ifndef VCC_PORT_JOB_REGIONS_H
#define VCC_PORT_JOB_REGIONS_H

#include <algorithm>
#include <atomic>
#include "common/bytes.h"
#include "port/memory.h"
#include "port/sync.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/asan.h"
#include "common/attributes.h"
#include "common/fail.h"
#include "port/reserve.h"

namespace port
{

struct JobRegion {
    char *p;
    size_t cap;
    const char *name;
    int busy; /* got, not yet put (a job that never put it: map afresh) */
    uint32_t scratch_releases; /* throttle non-lazy scratch trims */
};

#define VJOB_REGION_SCRATCH ((size_t)-1)
/* what a region keeps resident for the next job, per region: a long-lived
   process (vbuild) holds this much of every region of every set */
#define VJOB_REGION_KEEP ((size_t)4 << 20)
#define VJOB_REGION_MIN ((size_t)64 << 20)
#define VJOB_REGION_PAGE                                                       \
    ((size_t)16384) /* arm64 macOS; a smaller real page only means more zeroing */

static inline VUSE VRETNONNULL void *job_region_map(size_t n)
{
    void *p = port::vaddress_reserve(n);

    if (!p) {
#ifdef _WIN32
        /* (VirtualAlloc sets no errno: its own error, and how much) */
        unsigned long error = GetLastError();
        MEMORYSTATUSEX m = {.dwLength = sizeof m};
        GlobalMemoryStatusEx(&m);
        PROCESS_MEMORY_COUNTERS_EX c = {.cb = sizeof c};
        K32GetProcessMemoryInfo(GetCurrentProcess(),
                                reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&c),
                                sizeof c);
        static char why[320];
        snprintf(
            why, sizeof why,
            "cannot map memory for a job region: %zu bytes, Windows "
            "error %lu (commit: this process %zu MB, free %llu of %llu MB; "
            "lazy ranges taken %d; VCC_VMREG_CHECK %d)",
            n, error, c.PrivateUsage >> 20,
            static_cast<unsigned long long>(m.ullAvailPageFile >> 20),
            static_cast<unsigned long long>(m.ullTotalPageFile >> 20),
            port::detail::lazy_used.load(),
            getenv("VCC_VMREG_CHECK") != nullptr);
        common::job_fail(why);
#else
        common::job_fail_errno("cannot map memory for a job region");
#endif
    }
    return p;
}

/* ---- debugging: VCC_VMREG_CHECK / VCC_VMREG_STATS (job-regions.c) ---- */

extern int
    job_region_debug_mode; /* -1 until read from the environment; bit 0 check, bit 1 stats */
int job_region_debug_init(); /* reads the environment (once), returns the mode */
VNOINLINE VCOLD void job_region_debug_release(port::JobRegion *r, size_t used);

static inline int job_region_debug()
{
    int m =
        std::atomic_ref(port::job_region_debug_mode)
            .load(
                std::
                    memory_order_relaxed); /* (threads race to set it: same value) */

    if (m < 0) [[unlikely]]
        m = port::job_region_debug_init();
    return m;
}

/* ---- the regions ---- */

/* set in a child that vbuild forks for a compile: what the job had is not
   cleared or freed, which would copy pages it shares.  (Not in v++, whose
   job takes a region again that it had released.) */
inline bool process_shares_job = false;

/* set once at start: scratch regions are trimmed to job_region_keep_bytes at release */
inline bool job_region_trim_scratch = false;
/* how many bytes of a zeroed region stay mapped between jobs (VJOB_REGION_KEEP) */
inline size_t job_region_keep_bytes = VJOB_REGION_KEEP;

/* at least n bytes, zero (or, for a scratch region, whatever the last job left) */
static inline VUSE VNONNULL(1) void *job_region_acquire(port::JobRegion *r,
                                                        size_t n,
                                                        const char *name)
{
    if (r->cap < n || r->busy) [[unlikely]] {
        if (r->p) {
            common::asan_unpoison(r->p, r->cap);
            port::memory_unmap(r->p, r->cap);
        }
        n = common::align_up_power(n, VJOB_REGION_PAGE);
        if (r->cap <
            n) /* sizes that grow with the TU: double, from 64 MB of address space */
            r->cap = r->cap * 2 > n        ? r->cap * 2
                     : n > VJOB_REGION_MIN ? n
                                           : VJOB_REGION_MIN;
        r->p = static_cast<char *>(port::job_region_map(r->cap));
    }
    r->name = name;
    r->busy = 1;
    return r->p;
}

/* the job is done with it; [0, used) may have been written (VJOB_REGION_SCRATCH: keep as is) */
static inline void job_region_release(port::JobRegion *r, size_t used)
{
    /* (still busy: whoever takes it all the same gets a fresh one) */
    if (port::process_shares_job)
        return;
    r->busy = 0;
    if (port::job_region_debug()) [[unlikely]]
        port::job_region_debug_release(r, used);
    if (used == VJOB_REGION_SCRATCH) {
        /* a process that runs many jobs and cares for its memory more than for
           the page faults of the next one (vtest): give back what is past the keep.
           Throttle trims on 64 MB base regions so tiny compiles don't pay mmap/munmap
           on every single job; oversized regions still trim immediately. */
        if (port::job_region_trim_scratch &&
            r->cap > port::job_region_keep_bytes &&
            (r->cap > VJOB_REGION_MIN || (++r->scratch_releases & 63u) == 0))
            port::vaddress_drop(r->p + port::job_region_keep_bytes,
                                r->cap - port::job_region_keep_bytes);
        return;
    }
    used = common::align_up_power(used, VJOB_REGION_PAGE);
    used = std::min(used, r->cap);
    if (used <= port::job_region_keep_bytes) {
        memset(r->p, 0, used);
    } else {
        memset(r->p, 0, port::job_region_keep_bytes);
        port::vaddress_drop(r->p + port::job_region_keep_bytes,
                            used - port::job_region_keep_bytes);
    }
}

/* ---- pools of region sets ---- */

struct JobRegionPool {
    port::Mutex mu;
    int n;      /* regions per set */
    void *free; /* sets handed back: a list through the word before the set */
};

#define VJOB_REGION_POOL_INIT(nreg) {PORT_MUTEX_INIT, (nreg), NULL}

static inline port::JobRegion *job_region_pool_take(port::JobRegionPool *pl)
{
    void **s = nullptr;

    port::mutex_lock(&pl->mu);
    s = static_cast<void **>(pl->free);
    if (s)
        pl->free = *s;
    port::mutex_unlock(&pl->mu);
    if (!s) {
        s = static_cast<void **>(
            calloc(1, sizeof(void *) + static_cast<size_t>(pl->n) *
                                           sizeof(port::JobRegion)));
        if (!s)
            common::out_of_memory();
    }
    return reinterpret_cast<port::JobRegion *>(s + 1);
}

static inline void job_region_pool_give(port::JobRegionPool *pl,
                                        port::JobRegion *r)
{
    void **s = reinterpret_cast<void **>(r) - 1;

    port::mutex_lock(&pl->mu);
    *s = pl->free;
    pl->free = s;
    port::mutex_unlock(&pl->mu);
}

/* ---------------- reservations, regions, arenas ---------------- */

/* n bytes of anonymous memory fails the job with msg and errno when the mapping fails */
static inline VUSE VRETNONNULL void *vreserve(size_t n, const char *msg)
{
    void *p = port::vaddress_reserve(n);

    if (!p)
        common::job_fail_errno(msg);
    return p;
}

} // namespace port
#endif
