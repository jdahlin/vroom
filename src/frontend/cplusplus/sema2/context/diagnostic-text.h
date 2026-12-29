/*
 * diagnostic-text.h: the text of one diagnostic, built in a buffer on the
 * stack: a message with types and values in it needs no heap
 * (doc/STYLE-sema.md: diagnostics are the cold path, but they still do
 * not allocate).  A longer text moves to the heap: __PRETTY_FUNCTION__ is
 * built here too, and is never cut.
 */
#pragma once

#include "common/int128.h"
#include "frontend/cplusplus/owned.h"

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
    DiagnosticText()
    {
        common::buffer_inline(&buffer, first_bytes.data(), first_bytes.size());
    }
    ~DiagnosticText()
    {
        if (!(buffer.flags & common::VbufferInline))
            heap_free(buffer.p);
    }
    DiagnosticText(const DiagnosticText &) = delete;
    DiagnosticText &operator=(const DiagnosticText &) = delete;

    void append(const char *text, size_t length)
    {
        (void)common::buffer_append(&buffer, text, length);
    }
    void append(const char *text)
    {
        append(text, strlen(text));
    }
    void append(const DiagnosticText &other)
    {
        append(other.buffer.p, other.buffer.n);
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
    /* a list's last element is empty after all: without the ", " before it */
    void drop_separator()
    {
        while (buffer.n &&
               (buffer.p[buffer.n - 1] == ' ' || buffer.p[buffer.n - 1] == ','))
            buffer.n--;
        buffer.p[buffer.n] = '\0';
    }
    /* text was lost: the heap had no more */
    bool truncated() const
    {
        return buffer.failed;
    }
    size_t size() const
    {
        return buffer.n;
    }
    bool empty() const
    {
        return buffer.n == 0;
    }
    char first() const
    {
        return text()[0];
    }
    /* (NUL of an empty text) */
    char last() const
    {
        if (!buffer.n)
            return '\0';
        return buffer.p[buffer.n - 1];
    }
    void clear()
    {
        buffer.n = 0;
        buffer.p[0] = '\0';
    }
    const char *text() const
    {
        return buffer.p;
    }

  private:
    common::Buffer buffer{};
    std::array<char, 1024> first_bytes{};
};

} // namespace cplusplus::sema2
