/* basic-type.cpp: the basic machine type of a fundamental type, from the analysis and the target alone (basic-type.h) */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus
{

BasicType basic_type_of(FundamentalType f, const BasicTypeTarget &target)
{
    switch (f) {
    case FundamentalType::Void:
        return BasicType::Void;
    case FundamentalType::Bool:
        return BasicType::Bool;
    case FundamentalType::Char:
        return BasicType::Char;
    case FundamentalType::SignedChar:
        return BasicType::SignedChar;
    case FundamentalType::UnsignedChar:
    case FundamentalType::Char8T:
        return BasicType::UnsignedChar;
    case FundamentalType::ShortInt:
        return BasicType::Short;
    case FundamentalType::UnsignedShortInt:
    case FundamentalType::Char16T:
        return BasicType::UnsignedShort;
    case FundamentalType::Int:
        return BasicType::Int;
    case FundamentalType::UnsignedInt:
    case FundamentalType::Char32T:
        return BasicType::UnsignedInt;
    case FundamentalType::WcharT:
        /* [impl.clang]: the target's wchar_t, as C's (unsigned on Linux
           arm64) */
        if (target.linux_arm64)
            return BasicType::UnsignedInt;
        return BasicType::Int;
    case FundamentalType::LongInt:
        return BasicType::Long;
    case FundamentalType::UnsignedLongInt:
        return BasicType::UnsignedLong;
    case FundamentalType::LongLongInt:
        return BasicType::LongLong;
    case FundamentalType::UnsignedLongLongInt:
        return BasicType::UnsignedLongLong;
    case FundamentalType::Int128:
        return BasicType::Int128;
    case FundamentalType::UnsignedInt128:
        return BasicType::UnsignedInt128;
    case FundamentalType::Float:
        return BasicType::Float;
    case FundamentalType::Double:
        return BasicType::Double;
    case FundamentalType::LongDouble:
        /* the Microsoft ABI's long double is a double (8 bytes, SSE) */
        if (target.microsoft_abi)
            return BasicType::Double;
        return BasicType::LongDouble;
    case FundamentalType::Float16:
        return BasicType::Float16;
    case FundamentalType::Bfloat16:
        return BasicType::Bfloat16;
    case FundamentalType::Float128:
        /* as C: a type of its own on x86-64, long double elsewhere */
        if (target.linux_x86_64)
            return BasicType::Float128;
        return BasicType::LongDouble;
    case FundamentalType::StdNullptrT:
        /* [basic.fundamental]/14: "A value of type std::nullptr_t is a
           null pointer constant"; it has a pointer's size */
        return BasicType::NullPointer;
    case FundamentalType::BuiltinVaList:
        return BasicType::VaList;
    case FundamentalType::BuiltinVaListTag:
        return BasicType::VaListTag;
    default:
        return BasicType::None;
    }
}

BasicType bit_int_basic_type(uint64_t bound, bool is_unsigned)
{
    if (bound <= 8) {
        if (is_unsigned)
            return BasicType::UnsignedChar;
        return BasicType::SignedChar;
    }
    if (bound <= 16) {
        if (is_unsigned)
            return BasicType::UnsignedShort;
        return BasicType::Short;
    }
    if (bound <= 32) {
        if (is_unsigned)
            return BasicType::UnsignedInt;
        return BasicType::Int;
    }
    if (bound <= 64) {
        if (is_unsigned)
            return BasicType::UnsignedLongLong;
        return BasicType::LongLong;
    }
    return BasicType::None;
}

} // namespace cplusplus

} // extern "C++"
