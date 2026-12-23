/*
 * diagnostic-text.h: the text of one diagnostic, built in a fixed buffer
 * on the stack: a message with types and values in it needs no heap
 * (doc/STYLE-sema.md: diagnostics are the cold path, but they still do
 * not allocate).  Text past the buffer is cut off.
 */
#pragma once

#include "common/int128.h"

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace cplusplus::sema2
{

class DiagnosticText
{
  public:
    void append(const char *text, size_t length)
    {
        length = std::min(length, buffer.size() - 1 - used);
        memcpy(buffer.data() + used, text, length);
        used += static_cast<uint32_t>(length);
        buffer[used] = '\0';
    }
    void append(const char *text)
    {
        append(text, strlen(text));
    }
    void append(const DiagnosticText &other)
    {
        append(other.buffer.data(), other.used);
    }
    /* a value in decimal: of a signed type, `value` holds it sign-extended */
    void append_integer(uint64_t value, bool is_signed)
    {
        common::Int128 wide = value;
        if (is_signed)
            wide = static_cast<int64_t>(value);
        append_integer(wide, '\0');
    }
    /* a value in decimal, its digits grouped by three with `separator`
       (none when it is '\0') */
    void append_integer(common::Int128 value, char separator)
    {
        bool negative = value < 0;
        auto magnitude = static_cast<common::UInt128>(value);
        if (negative)
            magnitude = ~magnitude + 1;
        append_magnitude(magnitude, negative, separator);
    }
    void append_magnitude(common::UInt128 magnitude, bool negative,
                          char separator)
    {
        std::array<char, 56> digits{};
        size_t at = digits.size();
        unsigned count = 0;
        do {
            if (separator != '\0' && count != 0 && count % 3 == 0)
                digits[--at] = separator;
            digits[--at] =
                static_cast<char>('0' + static_cast<int>(magnitude % 10));
            magnitude /= 10;
            count++;
        } while (magnitude != 0);
        if (negative)
            digits[--at] = '-';
        append(digits.data() + at, digits.size() - at);
    }
    /* [impl.clang] a floating-point value as clang's diagnostics print
       it (APFloat's toString): rounded to `precision` significant digits,
       trailing zeros dropped, in scientific notation ("1.0E+10", "3.0E-5")
       when plain digits would need more than three zeros of padding */
    void append_floating(double value, unsigned precision);
    /* text past the buffer was cut off */
    bool truncated() const
    {
        return used + 1 == buffer.size();
    }
    size_t size() const
    {
        return used;
    }
    bool empty() const
    {
        return used == 0;
    }
    char first() const
    {
        return buffer[0];
    }
    /* (NUL of an empty text) */
    char last() const
    {
        if (!used)
            return '\0';
        return buffer[used - 1];
    }
    void clear()
    {
        used = 0;
        buffer[0] = '\0';
    }
    const char *text() const
    {
        return buffer.data();
    }

  private:
    std::array<char, 1024> buffer{};
    uint32_t used = 0;
};

} // namespace cplusplus::sema2
