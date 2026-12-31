/* Per-thread bump arenas that every allocation of a link comes from, and the release of big mappings. */
module;

#include <atomic>
#include <stddef.h>
#include <string.h>
#include "port/sync.h"

module ld;

import :internal;

extern "C++" {

/* ---------------- arenas ---------------- */

namespace ld
{
/* where the arenas' blocks come from: mappings, zero until they are written */
struct RegionBlocks {
    static constexpr bool zeroed = true;
    static void *allocate(size_t bytes)
    {
        return ld::region_large_alloc(bytes);
    }
    static void release(void *p, size_t bytes)
    {
        ld::region_unmap(p, bytes);
    }
};
using RegionArena = common::BlockArena<size_t{8} << 20, ld::RegionBlocks>;

/* the arenas of the threads that allocated in this link, freed after it */
static common::vector<ld::RegionArena *> region_arenas;
static port::Mutex region_arenas_lock = PORT_MUTEX_INIT;
static std::atomic<unsigned>
    region_generation; /* bumped when all arenas are freed */
static thread_local ld::RegionArena *region_arena; /* this thread's, of ... */
static thread_local unsigned region_thread_generation; /* ... this one */

/* set by main for the last link of the process: exit tears the mappings down
 * in bulk, cheaper than ~900 munmap calls */
bool keep_mappings;
/* the files a link mapped, which it may not unmap itself (an archive, a shared
   object it read): unmapped with its regions, for a process that links thousands
   of times (vtest) */
struct FileMap {
    const void *p;
    size_t n;
};
static common::vector<ld::FileMap> file_maps;

void file_map_record(const void *p, size_t n)
{
    VLOCK(ld::region_arenas_lock);
    ld::file_maps.push_back({.p = p, .n = n});
}

const LinkHost *files_given;

/* whether the bytes at `p` are the caller's */
static bool is_given(const void *p)
{
    if (ld::files_given)
        for (const auto &entry : ld::files_given->given)
            if (entry.second.bytes == p)
                return true;
    return false;
}

void region_unmap(const void *p, size_t n)
{
    /* (the output's image is null once it is written.  The addresses from 0 on
       are the program's own, where it is not position-independent) */
    if (!p || ld::is_given(p))
        return;
    {
        VLOCK(ld::region_arenas_lock);
        for (ld::FileMap &map : ld::file_maps)
            if (map.p == p)
                map.p = nullptr; /* done: not again at the end */
    }
    if (!ld::keep_mappings) {
        common::asan_unpoison(p, n);
        port::memory_unmap(const_cast<void *>(p), n);
    }
}

void *region_large_alloc(size_t n)
{
    void *p = port::memory_map(n);
    if (p == nullptr) {
        common::out_of_memory();
    }
    return p;
}

void *RegionAllocator::allocate_zeroed(size_t bytes)
{
    return ld::region_alloc(bytes);
}

static void region_arena_start()
{
    ld::region_arena = static_cast<ld::RegionArena *>(
        common::HeapAllocator::allocate(sizeof(ld::RegionArena)));
    *ld::region_arena = {};
    ld::region_thread_generation = ld::region_generation;
    VLOCK(ld::region_arenas_lock);
    ld::region_arenas.push_back(ld::region_arena);
}

/* zeroed memory from this thread's arena */
void *region_alloc(size_t n)
{
    if (!ld::region_arena ||
        ld::region_thread_generation !=
            std::atomic_load_explicit(&ld::region_generation,
                                      std::memory_order_relaxed)) [[unlikely]]
        ld::region_arena_start();
    return ld::region_arena->allocate_zeroed(n);
}
void regions_free()
{
    for (ld::RegionArena *arena : ld::region_arenas) {
        arena->release();
        common::HeapAllocator::release(arena);
    }
    ld::region_arenas.clear();
    for (const ld::FileMap &map : ld::file_maps)
        if (map.p)
            ld::region_unmap(map.p, map.n);
    ld::file_maps.clear();
    std::atomic_fetch_add(&ld::region_generation, 1);
}
char *region_string_duplicate(const char *s)
{
    size_t n = strlen(s);
    char *p = static_cast<char *>(ld::region_alloc(n + 1));
    memcpy(p, s, n + 1);
    return p;
}

} // namespace ld

} // extern "C++"
