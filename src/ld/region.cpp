/* Per-thread bump arenas that every allocation of a link comes from, and the release of big mappings. */

#include "port/memory.h"
#include "port/sync.h"
#include "common/asan.h"
#include "common/attributes.h"
#include "ld-internal.h"
#include "common/fail.h"

/* ---------------- arenas ---------------- */

constexpr auto LD_REGION_BLOCK_SIZE = 8u << 20;

namespace ld
{
struct RegionBlock {
    ld::RegionBlock *next;
    size_t size;
};
static ld::RegionBlock *region_blocks; /* all blocks, freed after the link */
static port::Mutex region_blocks_lock = PORT_MUTEX_INIT;
static thread_local uint8_t *region_current, *region_end;
static std::atomic<unsigned>
    region_generation; /* bumped when all arenas are freed */
static thread_local unsigned region_thread_generation;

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
static ld::FileMap *file_maps;
static size_t file_map_count, file_map_capacity;

VPRIV void file_map_record(const void *p, size_t n)
{
    VLOCK(ld::region_blocks_lock);
    if (ld::file_map_count == ld::file_map_capacity) {
        ld::file_map_capacity = ld::file_map_capacity * 2 + 64;
        ld::file_maps = static_cast<ld::FileMap *>(realloc(
            ld::file_maps, ld::file_map_capacity * sizeof(ld::FileMap)));
        if (!ld::file_maps)
            common::out_of_memory();
    }
    ld::file_maps[ld::file_map_count++] = {.p = p, .n = n};
}

VPRIV void region_unmap(const void *p, size_t n)
{
    {
        VLOCK(ld::region_blocks_lock);
        for (size_t i = 0; i < ld::file_map_count; i++)
            if (ld::file_maps[i].p == p)
                ld::file_maps[i].p = nullptr; /* done: not again at the end */
    }
    if (!ld::keep_mappings) {
        common::asan_unpoison(p, n);
        port::memory_unmap(VUNCONST(void *, p), n);
    }
}

VPRIV void *region_large_alloc(size_t n)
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

/* zeroed memory from this thread's arena */
VPRIV void *region_alloc(size_t n)
{
    size_t asked = n;

    n = (n + 15) & ~static_cast<size_t>(15);
    if (ld::region_thread_generation !=
        std::atomic_load_explicit(&ld::region_generation,
                                  std::memory_order_relaxed)) {
        ld::region_current = ld::region_end = nullptr;
        ld::region_thread_generation = ld::region_generation;
    }
    if (static_cast<size_t>(ld::region_end - ld::region_current) < n) {
        size_t bs = 0;
        if (n + sizeof(ld::RegionBlock) + 16 > LD_REGION_BLOCK_SIZE) {
            bs = n + sizeof(ld::RegionBlock) + 16;
        } else {
            bs = LD_REGION_BLOCK_SIZE;
        }
        auto *b = static_cast<ld::RegionBlock *>(ld::region_large_alloc(bs));
        b->size = bs;
        {
            VLOCK(ld::region_blocks_lock);
            b->next = ld::region_blocks;
            ld::region_blocks = b;
        }
        ld::region_current = reinterpret_cast<uint8_t *>(b) + 32;
        ld::region_end = reinterpret_cast<uint8_t *>(b) + bs;
        /* ASan: what the block has not handed out yet is poisoned */
        common::asan_poison(ld::region_current, bs - 32);
    }
    void *p = ld::region_current;
    ld::region_current += n;
    common::asan_unpoison(p, asked);
    (void)asked;
    return p;
}
VPRIV void regions_free()
{
    /* Every thread's current block is in the list; drop all of them. */
    for (ld::RegionBlock *b = ld::region_blocks, *n = nullptr; b; b = n) {
        n = b->next;
        ld::region_unmap(b, b->size);
    }
    ld::region_blocks = nullptr;
    for (size_t i = 0; i < ld::file_map_count; i++)
        if (ld::file_maps[i].p)
            ld::region_unmap(ld::file_maps[i].p, ld::file_maps[i].n);
    ld::file_map_count = 0;
    std::atomic_fetch_add(&ld::region_generation, 1);
}
VPRIV char *region_string_duplicate(const char *s)
{
    size_t n = strlen(s);
    char *p = static_cast<char *>(ld::region_alloc(n + 1));
    memcpy(p, s, n + 1);
    return p;
}

} // namespace ld
