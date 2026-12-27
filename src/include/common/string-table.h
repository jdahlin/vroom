/*
 * Tail-merged string tables, as LLVM's StringTableBuilder lays them out for
 * ELF (.strtab) and COFF (the symbol table's string table): the strings
 * sorted by their characters from the end, greater first, so that a string
 * that is a suffix of the one before it shares that one's bytes.
 *
 *   string_table_layout(v, n, start)
 *       sorts v and stores each string's offset in *v[i].out, counting from
 *       start (ELF: 1, after the empty name; COFF: 4, after the size field);
 *       returns the table's size from 0 (start included)
 *   string_table_fill(t, v, n, bias)
 *       copies each string and its 0 to t + *out - bias
 *
 * Strings need no terminator (s, n); equal strings share one offset.
 *
 * The order is sorted by a key of the last 8 bytes, many strings by a radix
 * sort; the rest is compared among those whose key is the same.
 */
#ifndef VCC_COMMON_STRING_TABLE_H
#define VCC_COMMON_STRING_TABLE_H

#include <algorithm>
#include <array>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/bytes.h"
#include "common/span.h"
#include "common/vector.h"

namespace common
{

struct StringRef {
    const char *s;
    uint32_t n;
    uint32_t *out; /* where its offset goes */
};

/* the 8 bytes that end at end, the last one the most significant */
static inline uint64_t string_tail_word(const char *end)
{
    return vbytes_load_u64(end - 8);
}

struct StringTailEntry {
    uint64_t key; /* the last 8 bytes, zeros where the string is shorter */
    StringRef string;
};

static inline uint64_t string_tail_key(const StringRef &string)
{
    if (string.n >= 8)
        return string_tail_word(string.s + string.n);
    uint64_t key = 0;
    for (uint32_t i = 0; i < string.n; i++)
        key = key >> 8 | uint64_t{static_cast<uint8_t>(string.s[i])} << 56;
    return key;
}

/* whether a sorts before b: by the reversed bytes, descending, so that a
   suffix comes after the longer string it ends */
static inline bool string_tail_before(const StringTailEntry &a,
                                      const StringTailEntry &b)
{
    if (a.key != b.key)
        return a.key > b.key;
    const uint32_t shorter = std::min(a.string.n, b.string.n);
    const char *p = a.string.s + a.string.n, *q = b.string.s + b.string.n;
    uint32_t i = 8;
    for (; i + 8 <= shorter; i += 8) {
        const uint64_t x = string_tail_word(p - i), y = string_tail_word(q - i);
        if (x != y)
            return x > y;
    }
    for (; i < shorter; i++) {
        const char *x = p - i - 1, *y = q - i - 1;
        if (*x != *y)
            return static_cast<uint8_t>(*x) > static_cast<uint8_t>(*y);
    }
    return a.string.n > b.string.n;
}

/* from this many strings on the keys are sorted a byte at a time */
constexpr uint32_t string_table_radix_from = 256;

/* sorts entries by key, descending; *spare is as long, for the passes */
static inline void string_tail_radix_sort(vector<StringTailEntry> *entries,
                                          vector<StringTailEntry> *spare)
{
    const uint32_t n = entries->size();
    for (int shift = 0; shift < 64; shift += 8) {
        std::array<uint32_t, 257> next = {};
        auto place = [&](const StringTailEntry &entry) {
            return 255 - (entry.key >> shift & 255);
        };
        for (const auto &entry : *entries)
            next[place(entry) + 1]++;
        if (next[place((*entries)[0]) + 1] == n)
            continue; /* one byte in all of them */
        for (uint32_t i = 0; i < 256; i++)
            next[i + 1] += next[i];
        for (const auto &entry : *entries)
            (*spare)[next[place(entry)]++] = entry;
        std::swap(*entries, *spare);
    }
}

static inline void string_table_sort(StringRef *v, uint32_t n)
{
    Owned<vector<StringTailEntry>> entries, spare;
    entries.resize_for_overwrite(n);
    for (uint32_t i = 0; i < n; i++)
        entries[i] = {.key = string_tail_key(v[i]), .string = v[i]};
    if (n < string_table_radix_from) {
        std::sort(entries.begin(), entries.end(), string_tail_before);
    } else {
        spare.resize_for_overwrite(n);
        string_tail_radix_sort(&entries, &spare);
        for (uint32_t i = 0, j = 0; i < n; i = j) {
            for (j = i + 1; j < n && entries[j].key == entries[i].key; j++)
                ;
            if (j - i > 1)
                std::sort(entries.begin() + i, entries.begin() + j,
                          string_tail_before);
        }
    }
    for (uint32_t i = 0; i < n; i++)
        v[i] = entries[i].string;
}

static inline uint32_t string_table_layout(common::StringRef *v, uint32_t n,
                                           uint32_t start)
{
    uint32_t size = start, prevoff = 0, prevn = 0;
    const char *prev = nullptr;

    string_table_sort(v, n);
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
