#ifndef VCC_CPLUSPLUS_BASIC_TYPE_H
#define VCC_CPLUSPLUS_BASIC_TYPE_H

/*
 * The basic machine type of a C++ fundamental type or _BitInt, from the
 * analysis's type and the target alone (doc/PLAN-cxx-emit.md U2c): the part
 * of the type conversion that needs no table, no node and no failure path.
 * [impl.clang]: the choices are clang's for the target.
 */

#include <cstdint>

#include "frontend/cplusplus/cplusplus.h"

namespace cplusplus
{

enum class BasicType : uint8_t {
    Void,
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
    Bfloat16,
    Float16,
    Float,
    Double,
    LongDouble,
    Float128,
    /* not one scalar: std::nullptr_t is a pointer's size ([basic.fundamental]/14),
       the va_list types are the target's, anything else is not built */
    NullPointer,
    VaList,
    VaListTag,
    None,
};

struct BasicTypeTarget {
    bool microsoft_abi;
    bool linux_arm64;  /* wchar_t is unsigned */
    bool linux_x86_64; /* __float128 is a type of its own */
};

BasicType basic_type_of(FundamentalType f, const BasicTypeTarget &target);

/* [ext:clang_bitint] a _BitInt of up to 64 bits as the integer that holds it;
   None for a wider one */
BasicType bit_int_basic_type(uint64_t bound, bool is_unsigned);

} // namespace cplusplus

#endif
