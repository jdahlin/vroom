/*
 * A table from a string to the index of an entry, over entries the caller
 * keeps in its own array (symbols, sections, names): the table stores only
 * indexes, so an entry is never copied or moved by it.  Open addressing with
 * linear probing on vhash_string (hash.h); the slots hold index + 1, so zero
 * is empty.  No deletion.
 *
 * The caller says where an entry's name is with a function
 *   const char *name(const void *entries, uint32_t index, uint32_t *length)
 * (entries is what was passed to the call, usually the array).
 *
 *   vstring_index_find(t, entries, name, s, n)   the index of the entry named s[0..n),
 *                                                or VSTRING_INDEX_NONE
 *   vstring_index_add(t, entries, name, index)   enter entries[index] (its name is read
 *                                                through `name`); the caller has checked
 *                                                that no entry has that name.  Grows at
 *                                                half full, so a probe is short; out of
 *                                                memory fails the job (vout_of_memory)
 *   vstring_index_free(t)                        the slots; the table is empty again
 *
 * A zero table is empty and ready.  Do not add under a scope that holds a
 * scoped resource (common/scoped-cleanup.h) (it can fail the job).
 */
#ifndef VCC_COMMON_STRING_INDEX_H
#define VCC_COMMON_STRING_INDEX_H

#include "common/literal.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include "common/keep-extremum.h"

#include "common/fail.h"
#include "common/hash.h"

#define VSTRING_INDEX_NONE UINT32_MAX

namespace common
{

struct StringIndex {
    uint32_t *slot; /* index + 1, or 0 */
    uint32_t nslot; /* a power of two, or 0 */
    uint32_t count;
};

using StringIndexNameFn = const char *(*)(const void *entries, uint32_t index,
                                          uint32_t *length);

/* string_index_find with s's hash_string already computed */
static inline uint32_t string_index_find_hashed(const common::StringIndex *t,
                                                const void *entries,
                                                common::StringIndexNameFn name,
                                                const char *s, uint32_t n,
                                                uint32_t hash)
{
    uint32_t mask = 0, i = 0;

    if (!t->nslot)
        return VSTRING_INDEX_NONE;
    mask = t->nslot - 1;
    for (i = hash & mask; t->slot[i]; i = (i + 1) & mask) {
        uint32_t len = 0, index = t->slot[i] - 1;
        const char *e = name(entries, index, &len);

        if (len == n && !memcmp(e, s, n))
            return index;
    }
    return VSTRING_INDEX_NONE;
}

static inline uint32_t string_index_find(const common::StringIndex *t,
                                         const void *entries,
                                         common::StringIndexNameFn name,
                                         const char *s, uint32_t n)
{
    return common::string_index_find_hashed(t, entries, name, s, n,
                                            common::hash_string(s, n));
}

static inline void string_index_insert_(uint32_t *slot, uint32_t nslot,
                                        uint32_t hash, uint32_t index)
{
    uint32_t mask = nslot - 1, i = hash & mask;

    while (slot[i])
        i = (i + 1) & mask;
    slot[i] = index + 1;
}

/* room for count entries in all without growing: a table sized once for what
   is known to come is not rehashed (each growth hashes every name again) */
static inline void string_index_reserve(common::StringIndex *t,
                                        const void *entries,
                                        common::StringIndexNameFn name,
                                        uint32_t count)
{
    uint32_t len = 0;
    uint32_t nn = 16;

    while (static_cast<uint64_t>(count) * 2 > nn)
        nn *= 2;
    if (nn <= t->nslot)
        return;
    auto *ns = static_cast<uint32_t *>(calloc(nn, sizeof(uint32_t)));

    if (!ns)
        common::out_of_memory();
    for (uint32_t i = 0; i < t->nslot; i++) {
        if (t->slot[i]) {
            const char *old = name(entries, t->slot[i] - 1, &len);

            common::string_index_insert_(ns, nn, common::hash_string(old, len),
                                         t->slot[i] - 1);
        }
    }
    free(t->slot);
    t->slot = ns;
    t->nslot = nn;
}

/* string_index_add with entries[index]'s hash_string already computed */
static inline void string_index_add_hashed(common::StringIndex *t,
                                           const void *entries,
                                           common::StringIndexNameFn name,
                                           uint32_t index, uint32_t hash)
{
    if (static_cast<uint64_t>(t->count + 1) * 2 > t->nslot) {
        uint32_t want = t->count + 1;
        common::keep_max(want, t->nslot);
        common::string_index_reserve(t, entries, name, want);
    }
    common::string_index_insert_(t->slot, t->nslot, hash, index);
    t->count++;
}

static inline void string_index_add(common::StringIndex *t, const void *entries,
                                    common::StringIndexNameFn name,
                                    uint32_t index)
{
    uint32_t len = 0;
    const char *s = name(entries, index, &len);

    common::string_index_add_hashed(t, entries, name, index,
                                    common::hash_string(s, len));
}

static inline void string_index_free(common::StringIndex *t)
{
    free(t->slot);
    *t = VCC_LITERAL(common::StringIndex, 0);
}

} // namespace common
#endif
