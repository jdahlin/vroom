/*
 * os-log-layout.cpp: frontend/cplusplus/c/os-log.h's reader of a format.
 */
#include <cstddef>
#include "frontend/cplusplus/c/os-log.h"

namespace cc
{

namespace
{

/* `format` read from left to right */
class OsLogFormat
{
  public:
    OsLogFormat(std::string_view format, uint32_t arguments,
                OsLogLayout &layout)
        : rest(format), arguments(arguments), layout(layout)
    {
    }
    void read()
    {
        while (!layout.error) {
            size_t percent = rest.find('%');
            if (percent == std::string_view::npos)
                return;
            rest.remove_prefix(percent + 1);
            conversion();
        }
    }

  private:
    /* a width or a precision */
    struct Count {
        enum class Kind : uint8_t { None, Constant, Argument };
        Kind kind = Kind::None;
        uint32_t argument = 0;
        uint64_t value = 0;
    };

    bool take(char c)
    {
        if (!rest.starts_with(c))
            return false;
        rest.remove_prefix(1);
        return true;
    }
    uint64_t number()
    {
        uint64_t value = 0;
        while (!rest.empty() && rest[0] >= '0' && rest[0] <= '9') {
            value = value * 10 + static_cast<uint64_t>(rest[0] - '0');
            rest.remove_prefix(1);
        }
        return value;
    }
    /* "N$": the argument N, one based; 0 when there is none, nothing read */
    uint32_t position()
    {
        std::string_view before = rest;
        auto n = static_cast<uint32_t>(number());
        if (n && take('$'))
            return n;
        rest = before;
        return 0;
    }
    /* the argument a '*' or a conversion takes: its position's, or the next */
    uint32_t argument(uint32_t position)
    {
        if (position)
            return position - 1;
        return next++;
    }
    Count count()
    {
        if (take('*'))
            return {.kind = Count::Kind::Argument,
                    .argument = argument(position())};
        return {.kind = Count::Kind::Constant, .value = number()};
    }
    void skip(std::string_view characters)
    {
        while (!rest.empty() && characters.contains(rest[0]))
            rest.remove_prefix(1);
    }

    void add(OsLogItem item)
    {
        if (layout.count == layout.items.size()) {
            layout.error = "os_log() format has too many arguments";
            return;
        }
        layout.items[layout.count++] = item;
    }
    void add_argument(unsigned descriptor, uint32_t of)
    {
        if (of < arguments)
            add({.descriptor = static_cast<uint8_t>(descriptor),
                 .size = 0,
                 .argument = static_cast<int>(of),
                 .value = 0});
    }

    /* "%{public, mask.X}": the flags, and the mask as an item's data */
    void annotation(unsigned &flags, bool &masked, uint64_t &mask);
    void conversion();

    std::string_view rest;
    uint32_t arguments;
    uint32_t next = 0;
    OsLogLayout &layout;
};

void OsLogFormat::annotation(unsigned &flags, bool &masked, uint64_t &mask)
{
    size_t end = rest.find('}');
    std::string_view words = rest.substr(0, end);
    if (end == std::string_view::npos)
        rest = {};
    else
        rest.remove_prefix(end + 1);
    unsigned hidden = 0;
    bool shown = false;
    while (!words.empty()) {
        size_t comma = words.find(',');
        std::string_view word = words.substr(0, comma);
        if (comma == std::string_view::npos)
            words = {};
        else
            words.remove_prefix(comma + 1);
        while (word.starts_with(' ') || word.starts_with('\t'))
            word.remove_prefix(1);
        while (word.ends_with(' ') || word.ends_with('\t'))
            word.remove_suffix(1);
        if (word == "public") {
            shown = true;
        } else if (word == "private") {
            hidden |= 1;
        } else if (word == "sensitive") {
            hidden |= 5;
        } else if (word.starts_with("mask.")) {
            word.remove_prefix(5);
            if (word.empty() || word.size() > 8) {
                layout.error =
                    "mask type size must be between 1-byte and 8-bytes";
                return;
            }
            masked = true;
            mask = 0;
            for (size_t i = 0; i < word.size(); i++)
                mask |= uint64_t{static_cast<uint8_t>(word[i])} << 8 * i;
        }
    }
    /* (private and sensitive win over public) */
    if (shown)
        flags = 2;
    if (hidden)
        flags = hidden;
}

void OsLogFormat::conversion()
{
    unsigned flags = 0;
    bool masked = false;
    uint64_t mask = 0;
    if (take('{')) {
        annotation(flags, masked, mask);
        if (layout.error)
            return;
    }
    if (take('%'))
        return;
    uint32_t at = position();
    skip("-+ #0'");
    Count width = count();
    Count precision;
    if (take('.'))
        precision = count();
    skip("hlLqjzt");
    if (rest.empty())
        return;
    unsigned kind = 0;
    char c = rest[0];
    if (c == 's' || c == 'S')
        kind = 2;
    else if (c == 'P')
        kind = 3;
    else if (c == '@')
        kind = 4;
    else if (c == 'm')
        kind = 6;
    else if (c == 'n')
        layout.error = "os_log() '%n' format specifier is not allowed";
    else if (!std::string_view("diuoxXcCpfFeEgGaADOU").contains(c))
        kind = 0xff; /* (no conversion: read, and nothing, as clang) */
    rest.remove_prefix(1);
    if (kind == 0xff)
        return;
    if (layout.error)
        return;

    if (masked)
        add({.descriptor = 0x70, .size = 8, .argument = -1, .value = mask});
    if (width.kind == Count::Kind::Argument)
        add_argument(0, width.argument);
    /* (a string's or a pointer's length is a count, another's a scalar) */
    bool counted = kind == 2 || kind == 3;
    if (precision.kind == Count::Kind::Argument) {
        unsigned descriptor = 0;
        if (counted)
            descriptor = 0x10;
        add_argument(descriptor, precision.argument);
    } else if (precision.kind == Count::Kind::Constant && counted) {
        add({.descriptor = static_cast<uint8_t>(0x10 | flags),
             .size = 4,
             .argument = -1,
             .value = precision.value});
    }
    if (kind == 6)
        add({.descriptor = static_cast<uint8_t>(0x60 | flags),
             .size = 0,
             .argument = -1,
             .value = 0});
    else
        add_argument(kind << 4 | flags, argument(at));
}

} // namespace

OsLogLayout os_log_layout(std::string_view format, uint32_t arguments)
{
    OsLogLayout layout{};
    OsLogFormat(format, arguments, layout).read();
    return layout;
}

} // namespace cc
