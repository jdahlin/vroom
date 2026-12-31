/*
 * utf8.h: decoding UTF-8, encoding UTF-8 and UTF-16.
 *
 *   utf8_decode(bytes, available, &code_point)
 *       the length of the sequence at `bytes`, of which `available` may be
 *       read, and its code point; 0 when it is not well-formed: Unicode's
 *       Table 3-7, so no overlong form, no surrogate, nothing above U+10FFFF
 *   utf8_encode(code_point, units), utf16_encode(code_point, units)
 *       the code units of a code point, and how many there are
 */
#ifndef VCC_COMMON_UTF8_H
#define VCC_COMMON_UTF8_H

#include <array>
#include <stdint.h>

namespace common
{

inline uint32_t utf8_decode(const unsigned char *bytes, uint32_t available,
                            uint32_t *code_point)
{
    unsigned char b = bytes[0];
    uint32_t length = 0, value = 0;
    if (b < 0x80) {
        *code_point = b;
        return 1;
    }
    if (b >= 0xC2 && b <= 0xDF)
        length = 2, value = b & 0x1F;
    else if (b >= 0xE0 && b <= 0xEF)
        length = 3, value = b & 0x0F;
    else if (b >= 0xF0 && b <= 0xF4)
        length = 4, value = b & 0x07;
    else
        return 0;
    if (length > available)
        return 0;
    for (uint32_t i = 1; i < length; i++) {
        if ((bytes[i] & 0xC0) != 0x80)
            return 0;
        value = value << 6 | (bytes[i] & 0x3F);
    }
    static constexpr auto minimum =
        std::to_array<uint32_t>({0, 0, 0x80, 0x800, 0x10000});
    if (value < minimum[length] || value > 0x10FFFF ||
        (value >= 0xD800 && value <= 0xDFFF))
        return 0;
    *code_point = value;
    return length;
}

inline uint32_t utf8_encode(uint32_t code_point, unsigned char *units)
{
    if (code_point < 0x80) {
        units[0] = static_cast<unsigned char>(code_point);
        return 1;
    }
    uint32_t length = 4;
    if (code_point < 0x800)
        length = 2;
    else if (code_point < 0x10000)
        length = 3;
    for (uint32_t i = length - 1; i; i--) {
        units[i] = static_cast<unsigned char>(0x80 | (code_point & 0x3F));
        code_point >>= 6;
    }
    units[0] = static_cast<unsigned char>(0xF00 >> length | code_point);
    return length;
}

inline uint32_t utf16_encode(uint32_t code_point, uint16_t *units)
{
    if (code_point < 0x10000) {
        units[0] = static_cast<uint16_t>(code_point);
        return 1;
    }
    units[0] = static_cast<uint16_t>(0xD800 + ((code_point - 0x10000) >> 10));
    units[1] = static_cast<uint16_t>(0xDC00 + ((code_point - 0x10000) & 0x3FF));
    return 2;
}

} // namespace common
#endif
