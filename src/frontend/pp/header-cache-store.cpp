/* vcc preprocessor: header cache: the shared store of deduplicated chunks and blobs */
#include "pp-internal.h"
#include "port/crc32c.h"

namespace pp
{

/* ---------------- deduplicated chunks and blobs ---------------- */

VPRIV void *header_cache_allocate(pp::Context *p, size_t n)
{
    p->entry_bytes += (n + 15) & ~static_cast<size_t>(15);
    return pp::shared_allocate(n);
}

constexpr auto PP_HEADER_CACHE_CHUNK_TABLE_BITS = 22;
static _Atomic(const pp::HeaderCacheChunk *) *_Atomic header_cache_chunk_table;
static pthread_once_t header_cache_chunk_once = PTHREAD_ONCE_INIT;

static void header_cache_chunk_table_init(void)
{
    atomic_store_explicit(&pp::header_cache_chunk_table,
                          static_cast<_Atomic(const pp::HeaderCacheChunk *) *>(
                              pp::address_space_reserve(
                                  sizeof(_Atomic(const pp::HeaderCacheChunk *))
                                  << PP_HEADER_CACHE_CHUNK_TABLE_BITS)),
                          memory_order_release);
}

static uint64_t header_cache_chunk_hash(const void *s, size_t n, uint32_t esz)
{
    const unsigned char *b = static_cast<const unsigned char *>(s);
    uint32_t h0 = static_cast<uint32_t>(n), h1 = esz;
    size_t i = 0;

    for (; i + 16 <= n; i += 16) {
        uint64_t w0, w1;

        memcpy(&w0, b + i, 8);
        memcpy(&w1, b + i + 8, 8);
        h0 = __crc32cd(h0, w0);
        h1 = __crc32cd(h1, w1);
    }
    for (; i < n; i++)
        h0 = __crc32cb(h0, b[i]);
    return (static_cast<uint64_t>(h0) << 32 | h1) * 0x9E3779B97F4A7C15ull;
}

/* the shared chunk holding n elements of size esz equal to a (stored once) */
static const pp::HeaderCacheChunk *
header_cache_chunk_get(pp::Context *p, const void *a, uint32_t n, uint32_t esz)
{
    size_t bytes = static_cast<size_t>(n) * esz;
    uint64_t h = pp::header_cache_chunk_hash(a, bytes, esz);
    pp::HeaderCacheChunk *mine = nullptr;

    if (unlikely(!atomic_load_explicit(&pp::header_cache_chunk_table,
                                       memory_order_acquire)))
        pthread_once(&pp::header_cache_chunk_once,
                     pp::header_cache_chunk_table_init);
    const pp::HeaderCacheChunk **cc = &p->chunk_cache_by_hash[h >> 52];
    _Atomic(const pp::HeaderCacheChunk *) *tab;

    if (*cc && (*cc)->h == h && (*cc)->n == n && (*cc)->element_size == esz &&
        !memcmp(pp::header_chunk_data((*cc)), a, bytes))
        return *cc;
    tab = atomic_load_explicit(&pp::header_cache_chunk_table,
                               memory_order_relaxed);

    for (uint32_t i = static_cast<uint32_t>(
                      h >> (64 - PP_HEADER_CACHE_CHUNK_TABLE_BITS)),
                  k = 0;
         k < 64;
         i = (i + 1) & ((1u << PP_HEADER_CACHE_CHUNK_TABLE_BITS) - 1), k++) {
        const pp::HeaderCacheChunk *e =
            atomic_load_explicit(&tab[i], memory_order_acquire);

        if (!e) {
            if (!mine) {
                mine = static_cast<pp::HeaderCacheChunk *>(
                    pp::header_cache_allocate(p, sizeof(pp::HeaderCacheChunk) +
                                                     bytes + 16));
                mine->h = h;
                mine->n = n;
                mine->element_size = esz;
                memcpy((reinterpret_cast<char *>(mine + 1)), a, bytes);
                memset((reinterpret_cast<char *>(mine + 1)) + bytes, 0, 16);
            }
            if (atomic_compare_exchange_strong_explicit(&tab[i], &e, mine,
                                                        memory_order_acq_rel,
                                                        memory_order_acquire))
                return *cc = mine;
        }
        if (e->h == h && e->n == n && e->element_size == esz &&
            !memcmp(pp::header_chunk_data(e), a, bytes))
            return *cc =
                       e; /* (a chunk of ours that lost a race stays unused) */
    }
    if (!mine) {
        mine = static_cast<pp::HeaderCacheChunk *>(pp::header_cache_allocate(
            p, sizeof(pp::HeaderCacheChunk) + bytes + 16));
        mine->h = h;
        mine->n = n;
        mine->element_size = esz;
        memcpy((reinterpret_cast<char *>(mine + 1)), a, bytes);
        memset((reinterpret_cast<char *>(mine + 1)) + bytes, 0, 16);
    }
    return mine; /* table crowded here: not shared */
}

/* n bytes equal to s, NUL and 15 more zero bytes after them, stored once */
VPRIV const void *header_cache_blob_get(pp::Context *p, const void *s, size_t n)
{
    if (n >= 0xffffffffu) {
        char *d = static_cast<char *>(pp::header_cache_allocate(p, n + 16));

        memcpy(d, s, n);
        memset(d + n, 0, 16);
        return d;
    }
    return pp::header_chunk_data(
        pp::header_cache_chunk_get(p, s, static_cast<uint32_t>(n), 1));
}

/*
 * Elements whose first 4 bytes are an id, cut into shared chunks after
 * every id whose hash has its low 5 bits clear (~32 per chunk, at most 256).
 */
VPRIV pp::HeaderCacheVector header_cache_vector_store(pp::Context *p,
                                                      const void *a, uint32_t n,
                                                      uint32_t esz)
{
    const char *b = static_cast<const char *>(a);
    const pp::HeaderCacheChunk **c, **tmp;
    uint32_t nc = 0, st = 0;
    pp::HeaderCacheVector v = {nullptr, 0, n};

    if (!n)
        return v;
    tmp = static_cast<const pp::HeaderCacheChunk **>(common::arena_alloc(
        &p->temporary_region, static_cast<size_t>(n) * sizeof(*tmp)));
    for (uint32_t i = 0; i < n; i++) {
        uint32_t id;

        memcpy(&id, b + static_cast<size_t>(i) * esz, 4);
        if (((id * 0x9E3779B1u) >> 27) == 0 || i + 1 - st == 256 ||
            i + 1 == n) {
            /* a chunk this TU met lately, found by its ids before any hashing */
            uint32_t m = i + 1 - st, id0;
            const char *q = b + static_cast<size_t>(st) * esz;
            const pp::HeaderCacheChunk **vc;

            memcpy(&id0, q, 4);
            vc = &p->chunk_cache_by_ids
                      [((static_cast<uint64_t>(id0) * 0x9E3779B97F4A7C15ull) ^
                        (static_cast<uint64_t>(id) * 0xc2b2ae3d27d4eb4full) ^
                        (static_cast<uint64_t>(m) << 8 | esz)) *
                           0xff51afd7ed558ccdull >>
                       52];
            if (!*vc || (*vc)->n != m || (*vc)->element_size != esz ||
                memcmp(pp::header_chunk_data((*vc)), q,
                       static_cast<size_t>(m) * esz))
                *vc = pp::header_cache_chunk_get(p, q, m, esz);
            tmp[nc++] = *vc;
            st = i + 1;
        }
    }
    c = static_cast<const pp::HeaderCacheChunk **>(
        pp::header_cache_allocate(p, nc * sizeof(*c)));
    memcpy(c, tmp, nc * sizeof(*c));
    v.chunks = c;
    v.chunk_count = nc;
    return v;
}

} // namespace pp
