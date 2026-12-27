/*
 * stable-memory.h: the address space of one array whose elements never move
 * (common/stable-array.h).  The reservations are kept from one job to the next
 * (job-regions.h).
 */
#ifndef VCC_PORT_STABLE_MEMORY_H
#define VCC_PORT_STABLE_MEMORY_H

#include <stddef.h>

#include "port/job-regions.h"
#include "port/page-snapshot.h"
#ifdef __linux__
#include <sys/mman.h>
#endif

namespace port
{

inline JobRegionPool stable_memory_regions = VJOB_REGION_POOL_INIT(1);

class StableMemory : public PageSnapshots
{
  public:
    /* address space per array, not memory: pages are mapped as they are
       touched (port/reserve.h), so only what a job writes counts toward
       ulimit -v (OpenTTD's network_command.cpp outgrows 1 GiB in one table) */
    static constexpr size_t bytes = size_t{1} << 32;

    StableMemory()
        : region(job_region_pool_take(&stable_memory_regions)),
          start(job_region_acquire(region, bytes, "stable array"))
    {
    }
    ~StableMemory() = default; /* (release) */
    StableMemory(const StableMemory &) = delete;
    StableMemory &operator=(const StableMemory &) = delete;

    void *base() const
    {
        return start;
    }
    bool is_mapped() const
    {
        return mapped;
    }
    /* (the region taken from the pool stays untouched, and goes back) */
    void *map(int snapshot, size_t n)
    {
        void *p = snapshot_map(snapshot, n, bytes);
        if (!p)
            return nullptr;
        start = p;
        mapped = true;
        return p;
    }
    void protect(size_t n)
    {
        n &= ~size_t{4095};
        if (n && make_writable(start, n, false))
            protected_bytes = n;
    }
    void release(size_t used)
    {
        if (protected_bytes)
            make_writable(start, protected_bytes, true);
        if (mapped) {
            snapshot_unmap(start, bytes);
            used = 0;
        }
        /* the elements are written before they are read, so a region goes
           back as it is unless it holds more than the pool should keep */
        if (used <= VJOB_REGION_KEEP)
            used = VJOB_REGION_SCRATCH;
        job_region_release(region, used);
        job_region_pool_give(&stable_memory_regions, region);
    }

  private:
    /* full pages writable or read only; false where the host does not do it */
    static bool make_writable([[maybe_unused]] void *p,
                              [[maybe_unused]] size_t n,
                              [[maybe_unused]] bool writable)
    {
#ifdef __linux__
        int access = PROT_READ;
        if (writable)
            access |= PROT_WRITE;
        return mprotect(p, n, access) == 0;
#else
        return false;
#endif
    }
    JobRegion *region;
    void *start;
    size_t protected_bytes = 0;
    bool mapped = false;
};

} // namespace port
#endif
