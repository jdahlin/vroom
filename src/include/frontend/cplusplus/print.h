#pragma once
/*
 * print(buffer, pieces...): append each piece to a common::Buffer, in
 * order, by its type: a C string, a Text (a pointer and a length: printf's
 * "%.*s"), a char, or an integer of either signedness, at most 64 bits wide,
 * in decimal.
 * The pieces are typed, so there is no format string to keep in step with
 * the arguments, and nothing is parsed at run time.  A width, padding or
 * another base is no piece: those few places keep buffer_format_append.
 */

#include <string_view>
#include <stddef.h>
#include <stdint.h>

#include <array>
#include <concepts>

#include "common/buffer.h"

namespace cplusplus
{

/* length bytes at data, not NUL-terminated */
struct Text {
    const char *data;
    size_t length;
};

inline void write_piece(common::Buffer *b, const char *s)
{
    common::buffer_string_append(b, s);
}

inline void write_piece(common::Buffer *b, Text t)
{
    common::buffer_append(b, t.data, t.length);
}

inline void write_piece(common::Buffer *b, std::string_view s)
{
    common::buffer_append(b, s.data(), s.size());
}

inline void write_piece(common::Buffer *b, char c)
{
    common::buffer_append(b, &c, 1);
}

/* an integer in decimal, digits written from the end of a local array */
template <std::integral I>
    requires(!std::same_as<I, char> && !std::same_as<I, bool> &&
             sizeof(I) <= sizeof(unsigned long long))
void write_piece(common::Buffer *b, I value)
{
    std::array<char, 24> digits;
    char *end = digits.data() + digits.size();
    char *p = end;
    bool negative = false;
    auto magnitude = static_cast<unsigned long long>(value);
    if constexpr (std::signed_integral<I>) {
        if (value < 0) {
            negative = true;
            /* (0 - x in unsigned arithmetic: also the most negative value) */
            magnitude = 0ULL - magnitude;
        }
    }
    do {
        *--p = static_cast<char>('0' + magnitude % 10);
        magnitude /= 10;
    } while (magnitude);
    if (negative)
        *--p = '-';
    common::buffer_append(b, p, static_cast<size_t>(end - p));
}

template <typename... Pieces>
void print(common::Buffer *b, const Pieces &...pieces)
{
    (write_piece(b, pieces), ...);
}

} // namespace cplusplus
