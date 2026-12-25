/*
 * identifiers.cpp: the identifier table ([lex.name]; a universal-character-name
 * spells the character it designates, [lex.charset]/2) and the numbers the
 * pragma and feature handlers give a name.
 */
#include <array>
#include <stdio.h>

#include "../cplusplus-internal.h"
#include "common/hash.h"
#include "common/span.h"

namespace cplusplus
{

uint32_t hash_spelling(const char *s, size_t n)
{
    /* (eight bytes at a time: most identifiers are a load or two) */
    return common::hash_bytes(s, n);
}

uint32_t IdentifierTable::intern(const char *s, size_t n)
{
    uint32_t h = hash_spelling(s, n);
    if (slots.size() < 2 * entries.size() + 16) {
        /* grow the table to keep it at most half full */
        size_t size = 1024;
        if (!slots.empty())
            size = slots.size() * 2;
        slots.resize(size);
        memset(slots.data(), 0, size * sizeof(uint32_t));
        for (uint32_t i = 0; i < entries.size(); i++) {
            size_t k = entries[i].hash & (size - 1);
            while (slots[k])
                k = (k + 1) & (size - 1);
            slots[k] = i + 1;
        }
    }
    size_t mask = slots.size() - 1;
    for (size_t k = h & mask;; k = (k + 1) & mask) {
        uint32_t slot = slots[k];
        if (!slot) {
            Entry e{};
            e.spelling_offset = spellings.size();
            e.length = static_cast<uint32_t>(n);
            e.hash = h;
            memcpy(spellings.extend(n + 1), s, n);
            spellings[spellings.size() - 1] = 0;
            entries.append(e);
            slots[k] = entries.size();
            return entries.size() - 1;
        }
        const Entry &e = entries[slot - 1];
        if (e.hash == h && e.length == n &&
            !memcmp(spellings.data() + e.spelling_offset, s, n))
            return slot - 1;
    }
}

namespace
{

void append_utf8(common::Buffer *out, uint32_t c)
{
    std::array<unsigned char, 4> b;
    size_t n = 0;
    if (c < 0x80)
        b[0] = static_cast<unsigned char>(c), n = 1;
    else if (c < 0x800)
        b[0] = static_cast<unsigned char>(0xC0 | c >> 6),
        b[1] = static_cast<unsigned char>(0x80 | (c & 0x3F)), n = 2;
    else if (c < 0x10000)
        b[0] = static_cast<unsigned char>(0xE0 | c >> 12),
        b[1] = static_cast<unsigned char>(0x80 | (c >> 6 & 0x3F)),
        b[2] = static_cast<unsigned char>(0x80 | (c & 0x3F)), n = 3;
    else
        b[0] = static_cast<unsigned char>(0xF0 | c >> 18),
        b[1] = static_cast<unsigned char>(0x80 | (c >> 12 & 0x3F)),
        b[2] = static_cast<unsigned char>(0x80 | (c >> 6 & 0x3F)),
        b[3] = static_cast<unsigned char>(0x80 | (c & 0x3F)), n = 4;
    common::buffer_append(out, b.data(), n);
}

/* the value of a hexadecimal digit */
uint32_t hexadecimal_value(char c)
{
    if (is_digit(static_cast<unsigned char>(c)))
        return static_cast<uint32_t>(c - '0');
    return static_cast<uint32_t>((c | 32) - 'a' + 10);
}

} // namespace

/* the code point of the universal-character-name at s[i] ('\' 'u' or 'U'
   or 'N'), and its length; 0 if there is none */
VPRIV size_t universal_character_name(const char *s, size_t n, size_t i,
                                      uint32_t *c)
{
    if (i + 1 >= n || s[i] != '\\')
        return 0;
    char kind = s[i + 1];
    size_t j = i + 2;
    uint32_t v = 0;
    if ((kind == 'u' || kind == 'N') && j < n && s[j] == '{') {
        size_t close = j + 1;
        while (close < n && s[close] != '}')
            close++;
        if (close >= n)
            return 0;
        if (kind == 'N')
            v = code_point_of_unicode_name(s + j + 1, close - j - 1);
        else
            for (size_t k = j + 1; k < close; k++) {
                if (!is_hexadecimal_digit(static_cast<unsigned char>(s[k])))
                    return 0;
                v = v * 16 + hexadecimal_value(s[k]);
            }
        *c = v;
        if (!v || v == UINT32_MAX)
            return 0;
        return close + 1 - i;
    }
    size_t digits = 0;
    if (kind == 'u')
        digits = 4;
    else if (kind == 'U')
        digits = 8;
    if (!digits || j + digits > n)
        return 0;
    for (size_t k = j; k < j + digits; k++) {
        if (!is_hexadecimal_digit(static_cast<unsigned char>(s[k])))
            return 0;
        v = v * 16 + hexadecimal_value(s[k]);
    }
    *c = v;
    return 2 + digits;
}

/* [lex.charset]/2: a universal-character-name designates the character
   whose code point it gives, so ü and the character itself spell one
   identifier: the table keys on its UTF-8 */
uint32_t IdentifierTable::intern_written(const char *s, size_t n)
{
    if (!memchr(s, '\\', n))
        return intern(s, n);
    OwnedBuffer canonical;
    for (size_t i = 0; i < n;) {
        uint32_t c = 0;
        size_t length = universal_character_name(s, n, i, &c);
        if (length) {
            append_utf8(canonical.get(), c);
            i += length;
        } else
            common::buffer_append(canonical.get(), s + i++, 1);
    }
    return intern(canonical.data(), canonical.size());
}

} // namespace cplusplus
