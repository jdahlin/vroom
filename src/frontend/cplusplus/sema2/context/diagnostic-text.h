/*
 * diagnostic-text.h: the text of one diagnostic, built in a fixed buffer
 * on the stack: a message with types and values in it needs no heap
 * (doc/STYLE-sema.md: diagnostics are the cold path, but they still do
 * not allocate).  Text past the buffer is cut off.
 */
#pragma once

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
        std::array<char, 24> digits{};
        size_t at = digits.size();
        bool negative = is_signed && static_cast<int64_t>(value) < 0;
        /* (the magnitude of the most negative value is 2^63, which
           uint64_t holds) */
        uint64_t magnitude = value;
        if (negative)
            magnitude = ~value + 1;
        do {
            digits[--at] = static_cast<char>('0' + magnitude % 10);
            magnitude /= 10;
        } while (magnitude);
        if (negative)
            digits[--at] = '-';
        append(digits.data() + at, digits.size() - at);
    }
    bool empty() const
    {
        return used == 0;
    }
    char first() const
    {
        return buffer[0];
    }
    const char *text() const
    {
        return buffer.data();
    }

  private:
    std::array<char, 512> buffer{};
    uint32_t used = 0;
};

} // namespace cplusplus::sema2
