/*
 * json.h: text as a JSON string.
 */
#ifndef VCC_COMMON_JSON_H
#define VCC_COMMON_JSON_H

#include <array>
#include <string_view>

#include "common/buffer.h"

namespace common
{

/* `text`, which is UTF-8, in quotes */
inline void json_string_append(Buffer &out, std::string_view text)
{
    static constexpr std::string_view digits = "0123456789abcdef";
    buffer_append(&out, "\"");
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x20) {
            const std::array<char, 6> escape = {
                '\\', 'u', '0', '0', digits[byte >> 4], digits[byte & 15]};
            buffer_append(&out, escape.data(), escape.size());
            continue;
        }
        if (c == '"' || c == '\\')
            buffer_append(&out, "\\");
        buffer_append(&out, &c, 1);
    }
    buffer_append(&out, "\"");
}

} // namespace common
#endif
