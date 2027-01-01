#ifndef VCC_PORT_INTERN_H
#define VCC_PORT_INTERN_H
/*
 * Identifier interning, shared by all threads.
 *
 * Open addressing over 2^23 64-bit slots (hash << 32 | id), inserted with a
 * single CAS; lookups take no lock.  Hashing is CRC32C over 8-byte words.
 * Entries point at the spelling in the (immortal) source mapping, so
 * interning copies nothing except for identifiers that contain splices.
 *
 * The first ids are the names a language registers with vintern_preset (for C:
 * frontend/lex/keywords.h), in order, so the preprocessor and parser can switch
 * on them.
 */
#include <array>
#include <stddef.h>
#include <stdint.h>

namespace port
{

struct Vident {
    const char *s;
    uint32_t len;
    uint32_t hash;
    uint64_t w0, w1; /* the first 16 bytes, zero padded */
};

/* the interned identifiers, indexed by id (do not hold across inserts) */
extern port::Vident *intern_ents;

/* the names that take ids 1..n, in order: call before the first vintern_init */
void intern_preset(const char *const *names, size_t n);
void intern_init();
uint32_t intern_hash(const char *s, size_t len);
/* s must be immortal and readable to s[len + 7] */
uint32_t vintern(const char *s, size_t len, uint32_t hash);
/* vintern(s, len, vintern_hash(s, len)) in one call */
uint32_t intern_long(const char *s, size_t len);
/* the id of s if already interned, else 0 (s readable to s[16]) */
uint32_t intern_find(const char *s, size_t len, uint32_t hash);
/* copies s unless interned (for spellings that are not immortal; s readable to s[16]) */
uint32_t intern_copy(const char *s, size_t len);
/* before memory that spellings were interned from goes away: every
   identifier whose spelling `leaving` says is there gets a copy of its own;
   the bytes copied.  The memory must stay readable until this returns. */
size_t intern_spellings_keep(bool (*leaving)(const char *s));
/* vintern_copy of a NUL-terminated string with no padding (< 64 bytes) */
uint32_t intern_cstr(const char *s);
uint32_t intern_count();

/*
 * Per-thread front cache: direct mapped, identifiers of up to 16 bytes kept
 * inline, so a hit compares two words in L1 and touches neither the shared
 * table nor the spelling.  Hashes agree with vintern_hash().
 */
} // namespace port
#include "common/attributes.h"
#include "port/crc32c.h"
namespace port
{
} // namespace port
#include <string.h>
namespace port
{

/* identifier ids are below 1 << VINTERN_ID_BITS: tables indexed by id are sized by it */
inline constexpr unsigned VINTERN_ID_BITS = 23;

inline constexpr auto VINTERN_CACHE_BITS = 11;
struct InternCacheEntry {
    uint64_t w0, w1;
    uint32_t _hash, id;
    uint64_t _pad;
};
struct InternCache {
    std::array<InternCacheEntry, 1u << VINTERN_CACHE_BITS> e;
};

port::InternCache *intern_local();

#ifdef VLEX_STATS
extern unsigned long vlex_stat[512];
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): nothing without VLEX_STATS
#define VI_STAT(i) (vlex_stat[310 + (i)]++)
#else
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage): nothing without VLEX_STATS
#define VI_STAT(i) ((void)0)
#endif

/* vintern_wmask[len]: the bytes of the first 16 kept for len <= 16 */
extern const std::array<std::array<uint64_t, 2>, 17> intern_wmask;

/* vintern_words for len <= 16: two loads and a mask from a table */
inline VALWAYS_INLINE void intern_words16(const char *s, size_t len,
                                          uint64_t *w0, uint64_t *w1)
{
    memcpy(w0, s, 8);
    memcpy(w1, s + 8, 8);
    *w0 &= port::intern_wmask[len][0];
    *w1 &= port::intern_wmask[len][1];
}

/* the first 16 bytes of s, zero past len (s readable to s[16]) */
inline VALWAYS_INLINE void intern_words(const char *s, size_t len, uint64_t *w0,
                                        uint64_t *w1)
{
    size_t selected = 0;
    if (len < 16) {
        selected = len;
    } else {
        selected = 16;
    }
    port::intern_words16(s, selected, w0, w1);
}

/* s must be readable to s[16]; no data-dependent branch for len <= 16 */
inline VALWAYS_INLINE uint32_t intern_fast(port::InternCache *c, const char *s,
                                           size_t len)
{
    uint64_t w0 = 0, w1 = 0;
    uint32_t h = 0;

    if (len > 16) [[unlikely]] {
        VI_STAT(2);
        return port::intern_long(s, len);
    }
    port::intern_words16(s, len, &w0, &w1);
    h = port::crc32c_pair(static_cast<uint32_t>(len), w0, w1) * 0x9E3779B1u;
    {
        decltype(&c->e[0]) e = &c->e[h & ((1u << VINTERN_CACHE_BITS) - 1)];

        VI_STAT(0);
        /* identifiers hold no NUL: the zero-padded words determine len */
        if (((e->w0 ^ w0) | (e->w1 ^ w1)) == 0)
            return e->id;
        VI_STAT(1);
        e->id = port::vintern(s, len, h);
        e->w0 = w0;
        e->w1 = w1;
        return e->id;
    }
}

} // namespace port
#endif
