/* Per-thread bump arenas that every allocation of a link comes from, and the release of big mappings. */

#include "common/asan.h"
#include "common/attributes.h"
#include "ld-internal.h"

/* ---------------- arenas ---------------- */

constexpr auto LD_REGION_BLOCK_SIZE = 8u << 20;

namespace ld
{
struct RegionBlock {
    ld::RegionBlock *next;
    size_t size;
};
static ld::RegionBlock *region_blocks; /* all blocks, freed after the link */
static pthread_mutex_t region_blocks_lock = PTHREAD_MUTEX_INITIALIZER;
static __thread uint8_t *region_current, *region_end;
static std::atomic<unsigned>
    region_generation; /* bumped when all arenas are freed */
static __thread unsigned region_thread_generation;

/* set by main for the last link of the process: exit tears the mappings down
 * in bulk, cheaper than ~900 munmap calls */
bool keep_mappings;
VPRIV void region_unmap(const void *p, size_t n)
{
    if (!ld::keep_mappings) {
        VASAN_UNPOISON(p, n);
        munmap(VUNCONST(void *, p), n);
    }
}

VPRIV void *region_large_alloc(size_t n)
{
    void *p =
        mmap(nullptr, n, PROT_READ | PROT_WRITE, MAP_ANON | MAP_PRIVATE, -1, 0);
    if (p == MAP_FAILED) {
        fprintf(stderr, "vld: out of memory (%zu bytes)\n", n);
        abort();
    }
    return p;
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
        size_t bs;
        if (n + sizeof(ld::RegionBlock) + 16 > LD_REGION_BLOCK_SIZE) {
            bs = n + sizeof(ld::RegionBlock) + 16;
        } else {
            bs = LD_REGION_BLOCK_SIZE;
        }
        ld::RegionBlock *b =
            static_cast<ld::RegionBlock *>(ld::region_large_alloc(bs));
        b->size = bs;
        {
            VLOCK(ld::region_blocks_lock);
            b->next = ld::region_blocks;
            ld::region_blocks = b;
        }
        ld::region_current = reinterpret_cast<uint8_t *>(b) + 32;
        ld::region_end = reinterpret_cast<uint8_t *>(b) + bs;
        /* ASan: what the block has not handed out yet is poisoned */
        VASAN_POISON(ld::region_current, bs - 32);
    }
    void *p = ld::region_current;
    ld::region_current += n;
    VASAN_UNPOISON(p, asked);
    (void)asked;
    return p;
}
VPRIV void regions_free(void)
{
    /* Every thread's current block is in the list; drop all of them. */
    for (ld::RegionBlock *b = ld::region_blocks, *n; b; b = n) {
        n = b->next;
        ld::region_unmap(b, b->size);
    }
    ld::region_blocks = nullptr;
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
