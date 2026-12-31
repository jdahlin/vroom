/*
 * region.h: the bump allocator over address space the caller reserved: the
 * assembler's, the object writer's, the preprocessor's, the lexer's and the C++
 * front end's StableArray.  It maps nothing; the reservations come from
 * port/job-regions.h or port/reserve.h.  (One that takes blocks as it fills:
 * common/block-arena.h.  vtest --check arenas: there is no third.)
 *
 * Under ASan (common/asan.h) the bytes past `used` are poisoned, a window of
 * VASAN_WINDOW at a time, and each allocation is unpoisoned as it is handed
 * out: a read or write past what was allocated is reported.  Set a region up
 * with vregion_init and move `used` back (a reset, a mark) with
 * vregion_truncate, so the bytes given back are poisoned again.
 */
#ifndef VCC_COMMON_REGION_H
#define VCC_COMMON_REGION_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "common/allocator.h"
#include "common/asan.h"
#include "common/attributes.h"
#include "common/bytes.h"
#include "common/fail.h"

namespace common
{

struct Region {
    uint8_t *base;
    size_t used, cap;
    const char *full; /* what the job fails with when there is no room */
#if VCC_ASAN
    size_t poisoned; /* [used, poisoned) is poisoned */
#endif
};

#if VCC_ASAN
/* keep at least half a window poisoned past end */
inline void vregion_asan_extend(common::Region *r, size_t end)
{
    size_t stop;

    if (end + VASAN_WINDOW / 2 <= r->poisoned)
        return;
    stop = r->cap;
    if (end + VASAN_WINDOW < stop)
        stop = end + VASAN_WINDOW;
    if (r->poisoned < end)
        r->poisoned = end;
    if (stop > r->poisoned)
        common::asan_poison(r->base + r->poisoned, stop - r->poisoned);
    r->poisoned = stop;
}
#endif

/* an empty region over [base, base + cap) */
inline void region_init(common::Region *r, void *base, size_t cap,
                        const char *full)
{
    r->base = static_cast<uint8_t *>(base);
    r->used = 0;
    r->cap = cap;
    r->full = full;
#if VCC_ASAN
    r->poisoned = 0;
    vregion_asan_extend(r, 0);
#endif
}

/* back to used bytes (used <= r->used): what was allocated past it is gone */
#if VCC_ASAN
inline void vregion_truncate(common::Region *r, size_t used)
{
    if (r->poisoned > used)
        common::asan_poison(r->base + used, r->poisoned - used);
    else
        r->poisoned = used;
    r->used = used;
}
#else
inline void vregion_truncate(common::Region *r, size_t used)
{
    r->used = used;
}
#endif

/* the whole reservation addressable again, before it is unmapped or handed back */
#if VCC_ASAN
inline void vregion_unpoison(common::Region *r)
{
    if (r->poisoned)
        common::asan_unpoison(r->base, r->poisoned);
    r->poisoned = 0;
}
#else
inline void vregion_unpoison(common::Region *)
{
}
#endif

#ifdef _WIN32
/* Windows gives a reservation its pages a MiB at a time, in a handler of the
   fault at the first write.  A write across the end of such a chunk was
   sometimes lost (#2271), so a region asks for the next one before it hands
   the memory out.  host/memory.h sets this with its first reservation. */
inline void (*region_commit)(const void *p, size_t n) = nullptr;
#endif

/* the n bytes at offset u (aligned, u + n <= cap checked by the caller) */
inline VUSE VRETNONNULL VNONNULL(1) void *region_take(common::Region *r,
                                                      size_t u, size_t n)
{
    r->used = u + n;
#ifdef _WIN32
    if (((u + n) ^ (u ? u - 1 : 0)) >> 20 && region_commit)
        region_commit(r->base + u, n);
#endif
#if VCC_ASAN
    common::asan_unpoison(r->base + u, n);
    vregion_asan_extend(r, u + n);
#endif
    return r->base + u;
}

/* n bytes aligned to al (a power of two); a full region fails the job */
inline VUSE VRETNONNULL VNONNULL(1) void *region_push(common::Region *r,
                                                      size_t n, size_t al)
{
    size_t u = common::align_up_power(r->used, al);

    if (u + n > r->cap || u + n < u) [[unlikely]]
        common::job_fail(r->full);
    return common::region_take(r, u, n);
}

/* n bytes of a region used in 8-byte granules, as the preprocessor does (its
   marks are multiples of 8) */
inline VUSE VRETNONNULL VNONNULL(1) void *region_alloc(common::Region *a,
                                                       size_t n)
{
    return common::region_push(a, (n + 7) & ~static_cast<size_t>(7), 1);
}

/* a container's memory from a region, never given back alone */
struct RegionAllocator {
    static constexpr size_t alignment = 8;
    common::Region *region;
    void *allocate(size_t bytes) const
    {
        return common::region_push(region, (bytes + 7) & ~size_t{7}, 8);
    }
    void *allocate_zeroed(size_t bytes) const
    {
        void *p = common::region_push(region, (bytes + 7) & ~size_t{7}, 64);
        memset(p, 0, bytes);
        return p;
    }
    static void release(void *p, size_t bytes)
    {
        common::region_memory_release(p, bytes);
    }
};

} // namespace common
#endif
