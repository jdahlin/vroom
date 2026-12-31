/*
 * dump-formats.h: [impl.clang] how __builtin_dump_struct has a member printed:
 * the conversion specification printf takes a value of its type with.
 */
#pragma once

#include <array>
#include <stdint.h>

#include "frontend/itanium/builtin-types.h"

namespace frontend
{

enum class DumpedAs : uint8_t {
    Value,
    Lane,       /* of a vector: what follows %v and the number of lanes */
    Enumerator, /* of an enumeration with the type below it */
    PointedTo,  /* a pointer to it */
};

struct DumpFormat {
    itanium::Builtin type;
    const char *value;
    const char *lane;
    const char *enumerator;
    const char *pointed_to;
};

consteval DumpFormat dump_row(itanium::Builtin type, const char *value,
                              const char *lane, const char *enumerator,
                              const char *pointed_to = "%p")
{
    return {.type = type,
            .value = value,
            .lane = lane,
            .enumerator = enumerator,
            .pointed_to = pointed_to};
}

inline constexpr auto dump_formats = std::to_array<DumpFormat>({
    dump_row(itanium::Builtin::Bool, "d", "", ""),
    dump_row(itanium::Builtin::Char, "hhd", "hhd", "c", "\"%.32s\""),
    dump_row(itanium::Builtin::SignedChar, "hhd", "hhd", "c", "\"%.32s\""),
    dump_row(itanium::Builtin::UnsignedChar, "hhu", "hhu", "c", "\"%.32s\""),
    dump_row(itanium::Builtin::Char8T, "", "", "", "\"%.32s\""),
    dump_row(itanium::Builtin::WcharT, "", "", "", "\"%.32ls\""),
    dump_row(itanium::Builtin::ShortInt, "hd", "hd", "hd"),
    dump_row(itanium::Builtin::UnsignedShortInt, "hu", "hu", "hu"),
    dump_row(itanium::Builtin::Int, "d", "hld", "d"),
    dump_row(itanium::Builtin::UnsignedInt, "u", "hlu", "u"),
    dump_row(itanium::Builtin::LongInt, "ld", "ld", "ld"),
    dump_row(itanium::Builtin::UnsignedLongInt, "lu", "lu", "lu"),
    dump_row(itanium::Builtin::LongLongInt, "lld", "lld", "lld"),
    dump_row(itanium::Builtin::UnsignedLongLongInt, "llu", "llu", "llu"),
    dump_row(itanium::Builtin::Float, "f", "hlf", ""),
    dump_row(itanium::Builtin::Double, "f", "lf", ""),
    dump_row(itanium::Builtin::LongDouble, "Lf", "Lf", ""),
});

/* without the %, but a pointer's; "": nothing prints it, its address is */
constexpr const char *dump_format(itanium::Builtin type, DumpedAs as)
{
    for (const DumpFormat &row : dump_formats) {
        if (row.type != type)
            continue;
        switch (as) {
        case DumpedAs::Value:
            return row.value;
        case DumpedAs::Lane:
            return row.lane;
        case DumpedAs::Enumerator:
            return row.enumerator;
        case DumpedAs::PointedTo:
            return row.pointed_to;
        }
    }
    return as == DumpedAs::PointedTo ? "%p" : "";
}

} // namespace frontend
