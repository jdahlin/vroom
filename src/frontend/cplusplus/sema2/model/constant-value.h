/*
 * constant-value.h: the value of a constant of any scalar type
 * (doc/PLAN-sema2-migration.md, "Arithmetic types").
 *
 * Of an integral or enumeration type the low word holds the value, sign-
 * or zero-extended as the type's signedness says, and of `float` and
 * `double` the bits of a double; a pointer's or a glvalue's is its
 * ConstantAddress.  A type of two words ([basic.fundamental]: __int128,
 * long double, __float128) has its other half in `high`: the integer's
 * upper 64 bits, or of a floating-point one the binary128 bits
 * (common/softfloat.h).  `high` of any other type says nothing.  A _BitInt
 * wider than 128 bits has the number's index in the context's BigIntegers
 * (context/big-integer.h) as its low word, which 0 alone has zero.
 */
#pragma once

#include <stdint.h>

#include "common/int128.h"
#include "frontend/cplusplus/cplusplus.h"

namespace cplusplus::sema2
{

struct ConstantValue {
    uint64_t low = 0, high = 0;
    static constexpr ConstantValue of(uint64_t bits)
    {
        return {.low = bits};
    }
    static ConstantValue of_bits(common::UInt128 bits)
    {
        return {.low = static_cast<uint64_t>(bits),
                .high = static_cast<uint64_t>(bits >> 64)};
    }
    common::UInt128 bits() const
    {
        return static_cast<common::UInt128>(high) << 64 | low;
    }
    friend constexpr bool operator==(ConstantValue, ConstantValue) = default;
};

/* [ext:clang_float16] _Float16, __bf16 or __fp16 */
constexpr bool is_half_format(FundamentalType type)
{
    return type == FundamentalType::Float16 ||
           type == FundamentalType::Bfloat16 || type == FundamentalType::Fp16;
}

/* a type whose constant needs both words */
constexpr bool has_two_words(FundamentalType type)
{
    return type == FundamentalType::Int128 ||
           type == FundamentalType::UnsignedInt128 ||
           type == FundamentalType::LongDouble ||
           type == FundamentalType::Float128 ||
           (is_bit_int(type) && bit_int_width(type) > 64 &&
            bit_int_width(type) <= 128);
}

/* [ext:clang_bit_int]: one whose constants are BigIntegers */
constexpr bool is_big_integer(FundamentalType type)
{
    return is_bit_int(type) && bit_int_width(type) > 128;
}

/* a type whose value no word holds: an object of its own does */
constexpr bool is_held_in_object(FundamentalType type)
{
    return has_two_words(type) || is_big_integer(type);
}

} // namespace cplusplus::sema2
