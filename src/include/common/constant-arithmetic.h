/*
 * The operations of constant folding on values, shared by the C and C++
 * evaluators and the code generator.  No
 * types of any front end, and no policy: an operation answers its value and
 * what happened, and the caller decides what a flag means (C++: an overflow
 * is not a constant expression; C: wrap; the walker: leave a trap to run
 * time).
 *
 * An integer is held in 128 bits, sign- or zero-extended from its type.
 * A floating-point value is held as binary128 bits (softfloat.h), which
 * represents every value of the narrower formats and x87's exactly.
 */
#ifndef VCC_COMMON_CONSTANT_ARITHMETIC_H
#define VCC_COMMON_CONSTANT_ARITHMETIC_H

#include "common/int128.h"
#include <cstdint>

namespace common
{

struct IntegerType {
    unsigned bits; /* 1 to 128 */
    bool is_signed;
};

enum class IntegerOperation : uint8_t {
    Add,
    Subtract,
    Multiply,
    Divide,
    Remainder,
    And,
    Or,
    Xor,
    ShiftLeft,
    ShiftRight, /* arithmetic for a signed type */
    Negate,     /* unary: the right operand is not read */
    Complement, /* unary */
};

enum class Comparison : uint8_t {
    Less,
    LessEqual,
    Greater,
    GreaterEqual,
    Equal,
    NotEqual,
};

struct IntegerResult {
    common::Int128 value; /* wrapped to the type */
    /* a signed result is not the mathematical one (a remainder by -1 is
       0, so never); for ShiftLeft: a
       negative left operand, or a bit shifted out of the type (C++17
       [expr.shift]/2) */
    bool overflowed;
    /* the target's instruction traps or is undefined: a division by zero,
       the least value divided by -1 (value then holds the wrapped
       quotient or remainder), a shift count outside the type (value 0) */
    bool trapped;
};

/* v modulo 2^bits, extended to 128 bits as the type's signedness says */
common::Int128 integer_extend(IntegerType type, common::UInt128 v);

/* a operation b in type.  The operands are taken modulo the type, except a
   shift's count b, which has a type of its own and is read as it is. */
IntegerResult integer_operate(IntegerOperation operation, IntegerType type,
                              common::Int128 a, common::Int128 b);

/* a comparison of two values already extended to 128 bits */
bool integer_compare(Comparison comparison, bool is_signed, common::Int128 a,
                     common::Int128 b);

enum class FloatFormat : uint8_t {
    Binary16,
    BFloat16,
    Binary32,
    Binary64,
    X87Extended,
    Binary128,
};

enum class FloatOperation : uint8_t { Add, Subtract, Multiply, Divide };

enum class FloatRounding : uint8_t {
    NearestEven,
    /* a pragma or the program may have set another: nothing is folded */
    Dynamic,
};

struct FloatResult {
    common::UInt128 value;
    bool folded; /* false: value is not to be used (Dynamic rounding) */
    /* the exceptions the operation may raise at run time, inexact and
       underflow not tracked */
    bool invalid;         /* a NaN from non-NaN operands, or a signaling one */
    bool divided_by_zero; /* a finite nonzero value divided by zero */
    bool overflowed;      /* an infinity from finite operands */
};

/* the classes of a floating-point value, a bit each: a mask of them is
   __builtin_isfpclass's second argument ([impl.clang]) */
inline constexpr uint32_t FloatClassSignalingNan = 0x1;
inline constexpr uint32_t FloatClassQuietNan = 0x2;
inline constexpr uint32_t FloatClassNegativeInfinity = 0x4;
inline constexpr uint32_t FloatClassNegativeNormal = 0x8;
inline constexpr uint32_t FloatClassNegativeSubnormal = 0x10;
inline constexpr uint32_t FloatClassNegativeZero = 0x20;
inline constexpr uint32_t FloatClassPositiveZero = 0x40;
inline constexpr uint32_t FloatClassPositiveSubnormal = 0x80;
inline constexpr uint32_t FloatClassPositiveNormal = 0x100;
inline constexpr uint32_t FloatClassPositiveInfinity = 0x200;
inline constexpr uint32_t FloatClassNan = 0x3;
inline constexpr uint32_t FloatClassInfinity = 0x204;
inline constexpr uint32_t FloatClassNormal = 0x108;
inline constexpr uint32_t FloatClassSubnormal = 0x90;
inline constexpr uint32_t FloatClassZero = 0x60;
inline constexpr uint32_t FloatClassFinite = 0x1f8;

/* the one class of v, a value of format */
uint32_t float_class(FloatFormat format, common::UInt128 v);

/* the fraction bits a format stores (x87's are more than a double's) */
int float_fraction_bits(FloatFormat format);

/* v rounded to format, to nearest, ties to even */
common::UInt128 float_round(FloatFormat format, common::UInt128 v);

/* an integer in format, rounded once; one beyond its range is an infinity */
common::UInt128 float_of_integer(FloatFormat format, common::Int128 v,
                                 bool is_signed);

/* a operation b, each already a value of format, rounded once to format.
   A NaN operand's payload is kept (the left one's first), quieted, and an
   invalid operation gives the positive quiet NaN, as clang folds. */
FloatResult float_operate(FloatOperation operation, FloatFormat format,
                          FloatRounding rounding, common::UInt128 a,
                          common::UInt128 b);

/* false for unordered operands, except NotEqual */
bool float_compare(Comparison comparison, common::UInt128 a, common::UInt128 b);

} // namespace common
#endif
