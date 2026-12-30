/*
 * zero-squeeze.h: bytes without most of their zeros, for records of numbers that are small beside their fields.
 *
 * Each 8 bytes are a mask of which of them are not zero, and those; a mask of zero is followed by how many more
 * words of zeros there are, up to 255.
 */
#ifndef VCC_COMMON_ZERO_SQUEEZE_H
#define VCC_COMMON_ZERO_SQUEEZE_H

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "common/buffer.h"

namespace common
{

/* the n bytes at p squeezed, appended to out */
inline void zero_squeeze(common::Buffer *out, const char *p, size_t n)
{
    const size_t words = (n + 7) / 8;
    if (!common::buffer_reserve(out, words * 9 + 16))
        return;
    auto *to = static_cast<uint8_t *>(static_cast<void *>(out->p + out->n));
    const uint8_t *const start = to;
    for (size_t i = 0; i < words;) {
        std::array<uint8_t, 8> bytes{};
        const size_t left = n - i * 8;
        memcpy(bytes.data(), p + i * 8, left < 8 ? left : 8);
        i++;
        if (bytes == std::array<uint8_t, 8>{}) {
            uint8_t more = 0;
            uint64_t next = 0;
            while (more < 255 && i * 8 + 8 <= n) {
                memcpy(&next, p + i * 8, 8);
                if (next)
                    break;
                more++;
                i++;
            }
            *to++ = 0;
            *to++ = more;
            continue;
        }
        uint8_t *const mask = to++;
        unsigned present = 0;
        for (unsigned k = 0; k < 8; k++) {
            *to = bytes[k];
            to += bytes[k] != 0;
            present |= static_cast<unsigned>(bytes[k] != 0) << k;
        }
        *mask = static_cast<uint8_t>(present);
    }
    out->n += static_cast<size_t>(to - start);
}

/* `size` bytes from the n squeezed ones at p; out has room for the 8 bytes a last word may write.  false: they are
   not so many */
inline bool zero_expand(const char *p, size_t n, char *out, size_t size)
{
    const auto *at = static_cast<const uint8_t *>(static_cast<const void *>(p));
    const uint8_t *const end = at + n;
    size_t written = 0;
    while (written < size) {
        if (at == end)
            return false;
        unsigned mask = *at++;
        if (!mask) {
            if (at == end)
                return false;
            const size_t zeros = (size_t{*at++} + 1) * 8;
            if (zeros > size - written + 7)
                return false;
            memset(out + written, 0, zeros);
            written += zeros;
            continue;
        }
        if (end - at < std::popcount(mask))
            return false;
        memset(out + written, 0, 8);
        for (; mask; mask &= mask - 1)
            out[written + static_cast<size_t>(std::countr_zero(mask))] =
                static_cast<char>(*at++);
        written += 8;
    }
    return at == end;
}

} // namespace common
#endif
