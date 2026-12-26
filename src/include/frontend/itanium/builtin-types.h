/*
 * The encodings of the fundamental types, the one table of them.
 * [abi:mangling-builtin]:
 *
 *     <builtin-type> ::= v
 *                    ::= w
 *                    ::= b
 *                    ::= c
 *                    ::= a
 *                    ::= h
 *                    ::= s
 *                    ::= t
 *                    ::= i
 *                    ::= j
 *                    ::= l
 *                    ::= m
 *                    ::= x
 *                    ::= y
 *                    ::= n
 *                    ::= o
 *                    ::= f
 *                    ::= d
 *                    ::= e
 *                    ::= g
 *                    ::= Di
 *                    ::= Ds
 *                    ::= Du
 *                    ::= Dn
 *                    ::= DF <number> _
 *                    ::= DF16b
 *                    ::= Dh
 *
 * In the order of the section's table: void, wchar_t, bool, char, signed
 * char, unsigned char, short, unsigned short, int, unsigned int, long,
 * unsigned long, long long, unsigned long long, __int128, unsigned
 * __int128, float, double, long double, __float128, char32_t, char16_t,
 * char8_t, std::nullptr_t; _Float16 is DF16_ (the DF <number> _ form) and
 * __bf16 DF16b ([impl.clang] on x86-64; arm64's is AAPCS64's vendor type,
 * builtin_type).  _BitInt(N) is type::Kind::bit_int's (DB, DU: type()).
 *
 * A row: the C++ front end's fundamental_type name and its code.
 */
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace itanium
{

/* the builtin types, by the C++ front end's fundamental_type names */
enum class Builtin : uint8_t {
    Void,
    WcharT,
    Bool,
    Char,
    SignedChar,
    UnsignedChar,
    ShortInt,
    UnsignedShortInt,
    Int,
    UnsignedInt,
    LongInt,
    UnsignedLongInt,
    LongLongInt,
    UnsignedLongLongInt,
    Int128,
    UnsignedInt128,
    Float,
    Double,
    LongDouble,
    Float128,
    Char32T,
    Char16T,
    Char8T,
    StdNullptrT,
    Float16,
    Bfloat16,
    Fp16,
    None,
};

struct BuiltinEncoding {
    Builtin kind;
    const char *encoding;
};

/* in Builtin's order: code(Builtin) reads it by index */
inline constexpr auto builtin_encodings = std::to_array<BuiltinEncoding>({
    {.kind = Builtin::Void, .encoding = "v"},
    {.kind = Builtin::WcharT, .encoding = "w"},
    {.kind = Builtin::Bool, .encoding = "b"},
    {.kind = Builtin::Char, .encoding = "c"},
    {.kind = Builtin::SignedChar, .encoding = "a"},
    {.kind = Builtin::UnsignedChar, .encoding = "h"},
    {.kind = Builtin::ShortInt, .encoding = "s"},
    {.kind = Builtin::UnsignedShortInt, .encoding = "t"},
    {.kind = Builtin::Int, .encoding = "i"},
    {.kind = Builtin::UnsignedInt, .encoding = "j"},
    {.kind = Builtin::LongInt, .encoding = "l"},
    {.kind = Builtin::UnsignedLongInt, .encoding = "m"},
    {.kind = Builtin::LongLongInt, .encoding = "x"},
    {.kind = Builtin::UnsignedLongLongInt, .encoding = "y"},
    {.kind = Builtin::Int128, .encoding = "n"},
    {.kind = Builtin::UnsignedInt128, .encoding = "o"},
    {.kind = Builtin::Float, .encoding = "f"},
    {.kind = Builtin::Double, .encoding = "d"},
    {.kind = Builtin::LongDouble, .encoding = "e"},
    {.kind = Builtin::Float128, .encoding = "g"},
    {.kind = Builtin::Char32T, .encoding = "Di"},
    {.kind = Builtin::Char16T, .encoding = "Ds"},
    {.kind = Builtin::Char8T, .encoding = "Du"},
    {.kind = Builtin::StdNullptrT, .encoding = "Dn"},
    {.kind = Builtin::Float16, .encoding = "DF16_"},
    {.kind = Builtin::Bfloat16, .encoding = "DF16b"},
    {.kind = Builtin::Fp16, .encoding = "Dh"},
});

/* row i is the row of the enumerator of value i, and no enumerator lacks
   one */
consteval bool builtin_encodings_in_order()
{
    for (size_t i = 0; i < builtin_encodings.size(); i++)
        if (static_cast<size_t>(builtin_encodings[i].kind) != i)
            return false;
    return true;
}
static_assert(builtin_encodings_in_order(),
              "builtin_encodings: a row out of Builtin's order");
static_assert(builtin_encodings.size() == static_cast<size_t>(Builtin::None),
              "builtin_encodings: a row for each enumerator of Builtin");

constexpr const char *code(Builtin kind)
{
    return builtin_encodings[static_cast<size_t>(kind)].encoding;
}

} // namespace itanium
