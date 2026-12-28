/*
 * text.h: cutting an option's text.
 *
 * Purpose: string_view::substr checks its position and throws, for which vroom
 * has no library to link; these clamp instead.
 * Boundary: text only, of no option's meaning.
 */
#ifndef VCC_COMMAND_TEXT_H
#define VCC_COMMAND_TEXT_H

#include <algorithm>
#include <stddef.h>
#include <string_view>

#include "common/checked-arithmetic.h"

namespace command
{

/* at most the first `size` characters; npos: all */
constexpr std::string_view text_first(std::string_view text, size_t size)
{
    return {text.data(), std::min(size, text.size())};
}

/* what is left without them */
constexpr std::string_view text_after(std::string_view text, size_t size)
{
    text.remove_prefix(std::min(size, text.size()));
    return text;
}

/* the text up to `separator`, which goes with it from `rest`; or all of it */
constexpr std::string_view text_cut(std::string_view &rest, char separator)
{
    const size_t end = rest.find(separator);
    const std::string_view cut = text_first(rest, end);
    rest = text_after(rest, end == rest.npos ? end : end + 1);
    return cut;
}

/* a decimal number without a sign; false: it is none, or more than `value`'s
   type holds, and `value` is as it was */
template <class T>
[[nodiscard]] constexpr bool number_parse(std::string_view text, T &value)
{
    T parsed = 0;
    for (const char c : text) {
        const int digit = c - '0';
        if (digit < 0 || digit > 9 ||
            !common::checked_multiply(parsed, 10, &parsed) ||
            !common::checked_add(parsed, digit, &parsed))
            return false;
    }
    if (text.empty())
        return false;
    value = parsed;
    return true;
}

/* the same, or a hexadecimal number behind 0x */
template <class T>
[[nodiscard]] constexpr bool address_parse(std::string_view text, T &value)
{
    if (!text.starts_with("0x") && !text.starts_with("0X"))
        return number_parse(text, value);
    text = text_after(text, 2);
    T parsed = 0;
    for (const char c : text) {
        const int letter = (c | 0x20) - 'a';
        const int digit = c >= '0' && c <= '9' ? c - '0' : letter + 10;
        if (digit < 0 || digit > 15 || (digit > 9 && letter < 0) ||
            !common::checked_multiply(parsed, 16, &parsed) ||
            !common::checked_add(parsed, digit, &parsed))
            return false;
    }
    if (text.empty())
        return false;
    value = parsed;
    return true;
}

} // namespace command
#endif
