/*
 * Tail-merged string tables, as LLVM's StringTableBuilder lays them out for
 * ELF (.strtab) and COFF (the symbol table's string table): the strings
 * sorted by their characters from the end, greater first, so that a string
 * that is a suffix of the one before it shares that one's bytes.
 *
 *   vstring_table_layout(v, n, start)
 *       sorts v and stores each string's offset in *v[i].out, counting from
 *       start (ELF: 1, after the empty name; COFF: 4, after the size field);
 *       returns the table's size from 0 (start included)
 *   vstring_table_fill(t, v, n, bias)
 *       copies each string and its 0 to t + *out - bias
 *
 * Strings need no terminator (s, n); equal strings share one offset.
 */
#ifndef VCC_COMMON_STRING_TABLE_H
#define VCC_COMMON_STRING_TABLE_H

#include <algorithm>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/span.h"

namespace common
{

struct StringRef {
    const char *s;
    uint32_t n;
    uint32_t *out; /* where its offset goes */
};

/* whether a sorts before b: by the reversed bytes, descending, so that a
   suffix comes after the longer string it ends */
static inline bool string_ref_tail_before(const common::StringRef &a,
                                          const common::StringRef &b)
{
    for (uint32_t i = 0;; i++) {
        int ca = -1, cb = -1;
        if (i < a.n)
            ca = static_cast<unsigned char>(a.s[a.n - 1 - i]);
        if (i < b.n)
            cb = static_cast<unsigned char>(b.s[b.n - 1 - i]);
        if (ca != cb)
            return ca > cb;
        if (ca < 0)
            return false;
    }
}

static inline uint32_t string_table_layout(common::StringRef *v, uint32_t n,
                                           uint32_t start)
{
    uint32_t size = start, prevoff = 0, prevn = 0;
    const char *prev = nullptr;

    std::sort(v, v + n, common::string_ref_tail_before);
    for (const auto &ref : common::vspan(v, n)) {
        if (prev && prevn >= ref.n &&
            !memcmp(prev + prevn - ref.n, ref.s, ref.n)) {
            *ref.out = prevoff + prevn - ref.n;
            continue;
        }
        *ref.out = size;
        prevoff = size, prev = ref.s, prevn = ref.n;
        size += ref.n + 1;
    }
    return size;
}

static inline void string_table_fill(uint8_t *t, const common::StringRef *v,
                                     uint32_t n, uint32_t bias)
{
    for (const auto &ref : common::vspan(v, n)) {
        memcpy(t + *ref.out - bias, ref.s, ref.n);
        t[*ref.out - bias + ref.n] = 0;
    }
}

} // namespace common
#endif
