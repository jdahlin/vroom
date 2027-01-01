/*
 * format-conversion.h: what a printf conversion expects of its argument, for
 * C and C++ and every target: clang's PrintfSpecifier::getArgType,
 * ArgType::matchesType and fixType ([impl.clang], -Wformat).
 *
 * An argument is one of the classes below, which each language's types map to.
 */
#pragma once

#include <array>
#include <stdint.h>
#include <string_view>

namespace frontend
{

/* an argument's type, before the default argument promotions */
enum class FormatArgument : uint8_t {
    None, /* a type -Wformat has no opinion of here */
    Bool,
    Char,
    SignedChar,
    UnsignedChar,
    Short,
    UnsignedShort,
    Int,
    UnsignedInt,
    Long,
    UnsignedLong,
    LongLong,
    UnsignedLongLong,
    Int128,
    UnsignedInt128,
    Float,
    Double,
    LongDouble,
    PointerChar,
    PointerConstChar,
    PointerSignedChar,
    PointerUnsignedChar,
    PointerShort,
    PointerInt,
    PointerUnsignedInt,
    PointerLong,
    PointerLongLong,
    PointerWchar, /* C++'s, of its own type */
    PointerVoid,
    PointerOther,
    Class /* a class or union */
};

struct FormatTarget {
    bool cplusplus = false;
    bool char_is_signed = true;
    bool darwin = false;
    bool windows = false;
    bool pointers_of_32_bits = false;
    /* wchar_t's and wint_t's types */
    FormatArgument wchar = FormatArgument::Int;
    FormatArgument wint = FormatArgument::UnsignedInt;
    /* size_t's and uintmax_t's */
    FormatArgument size = FormatArgument::UnsignedLong;
    FormatArgument intmax = FormatArgument::UnsignedLong;
};

/* of one of pp.h's targets */
FormatTarget format_target(int target, bool cplusplus, bool unsigned_char);

struct FormatAnswer {
    enum class Verdict : uint8_t { Matches, Mismatch, BooleanAsCharacter };
    /* the conversion is none of the target's: nothing else is set */
    bool unknown = false;
    /* the length modifier has no meaning with the conversion */
    bool bad_length = false;
    Verdict verdict = Verdict::Matches;
    /* of a mismatch: the type expected, quoted, with what it is an alias of,
       and the length modifier and conversion to write instead ("": none) */
    std::array<char, 64> expected{};
    std::array<char, 4> instead{};
};

FormatAnswer format_answer(const FormatTarget &target, std::string_view length,
                           char conversion, FormatArgument argument);

constexpr bool is_format_pointer(FormatArgument a)
{
    return a >= FormatArgument::PointerChar &&
           a <= FormatArgument::PointerOther;
}

} // namespace frontend
