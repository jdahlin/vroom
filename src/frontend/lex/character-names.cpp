/*
 * character-names.cpp: the characters of Unicode by name.
 */
#include "frontend/lex/character-names.h"
#include "common/format.h"
#include "common/keep-extremum.h"
#include <array>
#include <string_view>
#include <stdio.h>
#include <string.h>

namespace lex
{

#include "character-names.inc"

namespace
{

int base64_digit(char c)
{
    if (c >= 'A' && c <= 'Z')
        return c - 'A';
    if (c >= 'a' && c <= 'z')
        return c - 'a' + 26;
    if (c >= '0' && c <= '9')
        return c - '0' + 52;
    if (c == '+')
        return 62;
    return 63;
}

/* one entry of unicode_names at `at`, decoded onto the previous name in
   `name` (*length its length); returns the next entry's offset */
size_t decode_name_entry(size_t at, char *name, size_t *length,
                         uint32_t *code_point)
{
    auto shared = static_cast<size_t>(base64_digit(unicode_names[at++]));
    *length = shared;
    while (unicode_names[at] != ';')
        name[(*length)++] = unicode_names[at++];
    at++;
    uint32_t cp = 0;
    for (int k = 0; k < 4; k++)
        cp = cp << 6 | static_cast<uint32_t>(base64_digit(unicode_names[at++]));
    *code_point = cp;
    return at;
}

int compare_names(const char *a, size_t an, const char *b, size_t bn)
{
    size_t common = an;
    common::keep_min(common, bn);
    int c = memcmp(a, b, common);
    if (c)
        return c;
    if (an < bn)
        return -1;
    if (an > bn)
        return 1;
    return 0;
}

/* The Unicode Standard 3.12, "Conjoining Jamo Behavior": the names of the
   Hangul syllables U+AC00 to U+D7A3 are made of their jamo's short names */
constexpr auto hangul_l = std::to_array<const char *>(
    {"G", "GG", "N", "D", "DD", "R", "M", "B", "BB", "S", "SS", "", "J", "JJ",
     "C", "K", "T", "P", "H"});
constexpr auto hangul_v = std::to_array<const char *>(
    {"A",  "AE", "YA", "YAE", "EO", "E",  "YEO", "YE", "O",  "WA", "WAE",
     "OE", "YO", "U",  "WEO", "WE", "WI", "YU",  "EU", "YI", "I"});
constexpr auto hangul_t = std::to_array<const char *>(
    {"",   "G",  "GG", "GS", "N",  "NJ", "NH", "D", "L",  "LG",
     "LM", "LB", "LS", "LT", "LP", "LH", "M",  "B", "BS", "S",
     "SS", "NG", "J",  "C",  "K",  "T",  "P",  "H"});

} // namespace

/*
 * P2071R2 (C++23), named-universal-character:
 *
 *     named-universal-character:
 *         '\N{' n-char-sequence '}'
 *
 * "designates the character" whose Unicode name, or name alias, is the
 * n-char-sequence: matched exactly, as clang matches it, with every kind of
 * alias of NameAliases.txt (control, correction, alternate, figment,
 * abbreviation).  Returns the code point, or UINT32_MAX for none.
 */
uint32_t code_point_of_unicode_name(const char *name, size_t n)
{
    static constexpr std::string_view hangul = "HANGUL SYLLABLE ";
    if (n > hangul.size() && !memcmp(name, hangul.data(), hangul.size())) {
        const char *rest = name + hangul.size();
        size_t rest_length = n - hangul.size();
        for (uint32_t s = 0; s < 19 * 21 * 28; s++) {
            std::array<char, 16> syllable{};
            int k = snprintf(syllable.data(), sizeof syllable, "%s%s%s",
                             hangul_l[s / (21 * 28)],
                             hangul_v[s % (21 * 28) / 28], hangul_t[s % 28]);
            if (static_cast<size_t>(k) == rest_length &&
                !memcmp(syllable.data(), rest, rest_length))
                return 0xAC00 + s;
        }
        return UINT32_MAX;
    }
    for (const NamedRange &r : unicode_named_ranges) {
        size_t p = strlen(r.prefix);
        if (n < p + 5 || memcmp(name, r.prefix, p) || name[p] != '-')
            continue;
        uint32_t cp = 0;
        size_t digits = n - p - 1;
        bool hex = digits == 4 || digits == 5;
        for (size_t k = p + 1; hex && k < n; k++) {
            char c = name[k];
            hex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
            cp = cp << 4 | static_cast<uint32_t>(common::hex_digit_value(c));
        }
        /* the name is spelled with exactly four digits below U+10000 */
        unsigned expected = 4;
        if (cp > 0xFFFF)
            expected = 5;
        if (hex && cp >= r.first && cp <= r.last && digits == expected)
            return cp;
    }

    /* the last block whose first name is not after the name */
    std::array<char, 128> current{};
    size_t length = 0;
    uint32_t cp = 0;
    size_t blocks =
        sizeof unicode_name_block_offsets / sizeof *unicode_name_block_offsets;
    size_t lo = 0, hi = blocks;
    while (hi - lo > 1) {
        size_t mid = (lo + hi) / 2;
        decode_name_entry(unicode_name_block_offsets[mid], current.data(),
                          &length, &cp);
        if (compare_names(current.data(), length, name, n) <= 0)
            lo = mid;
        else
            hi = mid;
    }
    size_t at = unicode_name_block_offsets[lo];
    for (size_t k = 0; k < UNICODE_NAME_BLOCK &&
                       lo * UNICODE_NAME_BLOCK + k < UNICODE_NAME_COUNT;
         k++) {
        at = decode_name_entry(at, current.data(), &length, &cp);
        int c = compare_names(current.data(), length, name, n);
        if (!c)
            return cp;
        if (c > 0)
            break;
    }
    return UINT32_MAX;
}

} // namespace lex
