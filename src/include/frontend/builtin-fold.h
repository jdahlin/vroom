/* builtin-fold.h: does a builtin fold in a constant expression, and how. */
#ifndef VCC_FRONTEND_BUILTIN_FOLD_H
#define VCC_FRONTEND_BUILTIN_FOLD_H
#include "common/int128.h"
#include <bit>
/*
 * builtin-fold.h: does a builtin fold in a constant expression, and how.
 *
 * One fact, kept in builtin-fold.inc: each spelling that a front end
 * evaluates in a constant expression, the named operation (vfold_op) it is
 * an instance of, and the languages that evaluate it.  Three things read it:
 *
 *   - __has_constexpr_builtin(NAME) is vfold_claim's answer where vcc
 *     implements the builtin (frontend/pp/builtin.cpp, the C++ front end's
 *     feature checks), so a claim is the row, never a second table;
 *   - the C front end folds a library call through the row's operation
 *     (frontend/c/constant-eval.cpp) and its builtin nodes through the same
 *     operations;
 *   - the C++ front end evaluates a registry row only where the row has the
 *     C++ bit (ext/gnu/builtin-registry.cpp, constant-evaluation.cpp);
 *   - sema2's constant evaluation computes its bit builtins and vector
 *     lanes with vfold_integer and vfold_stdc (context/evaluation/).
 *
 * The operation is the key, not the spelling: __builtin_clz, clzl and clzll
 * are one operation at three widths, and so are fabs, fabsf and fabsl; the
 * width comes from the converted argument.  An operation's arithmetic that
 * does not depend on a front end's values is here too (vfold_integer,
 * vfold_rotate), so the two front ends cannot disagree about it.
 *
 * Portable C and C++, no library beyond <string.h>.
 */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum VfoldOp {
    VfoldNone,
    /* the integer operations (vfold_integer, vfold_rotate) */
    VfoldClz,
    VfoldCtz,
    VfoldFfs,
    VfoldPopcount,
    VfoldParity,
    VfoldClrsb,
    VfoldBswap,
    VfoldBitreverse,
    VfoldRotateLeft,
    VfoldRotateRight,
    VfoldAbsolute,
    VfoldExpect,
    /* the type-generic counts: clzg, ctzg, popcountg and C23's stdc_* */
    VfoldClzGeneric,
    VfoldCtzGeneric,
    VfoldPopcountGeneric,
    VfoldStdcRotateLeft,
    VfoldStdcRotateRight,
    VfoldStdcCountOnes,
    VfoldStdcTrailingZeros,
    /* the rest of C23's stdc_* and bitreverseg (C++ front end) */
    VfoldStdcBits,
    /* the byte swap of any integer width */
    VfoldBswapGeneric,
    /* clang's __builtin_align_up, _down and is_aligned (C++ front end) */
    VfoldAlign,
    /* the queries about the argument or its type */
    VfoldConstantP,
    VfoldLockFree,
    VfoldClassifyType,
    VfoldObjectSize,
    VfoldIdentity,
    /* the floating operations */
    VfoldFabs,
    VfoldCopysign,
    VfoldFmin,
    VfoldFmax,
    VfoldFminimumNum,
    VfoldFmaximumNum,
    VfoldIsnan,
    VfoldIsinf,
    VfoldIsinfSign,
    VfoldIsfinite,
    VfoldIsnormal,
    VfoldSignbit,
    VfoldFpclassify,
    VfoldIsfpclass,
    VfoldIszero,
    VfoldIssubnormal,
    VfoldIssignaling,
    VfoldIsgreater,
    VfoldIsgreaterequal,
    VfoldIsless,
    VfoldIslessequal,
    VfoldIslessgreater,
    VfoldIsunordered,
    VfoldHugeVal,
    VfoldNan,
    VfoldFp16Arithmetic,
    /* the string and memory functions on constant arrays */
    VfoldStrlen,
    VfoldStrcmp,
    VfoldStrncmp,
    VfoldMemcmp,
    VfoldMemchr,
    VfoldWcslen,
    VfoldWmemcmp,
    VfoldWmemchr,
    VfoldWcscmp,
    VfoldWcsncmp,
    VfoldStrchr,
    VfoldWcschr,
    /* the overflow checks and the add-with-carry */
    VfoldOverflow,
    VfoldAddCarry,
    /* clang's __builtin_assume: no value, the argument not evaluated */
    VfoldAssume,
};

/* the languages that evaluate a row (VFOLD_NEITHER: a builtin that is
   implemented and folds nowhere, which is said so that clang's answer, which
   is for clang's builtin, is not taken for it) */
#define VFOLD_NEITHER 0
#define VFOLD_C 1
#define VFOLD_CXX 2
#define VFOLD_BOTH 3

struct VfoldRow {
    const char *name;
    uint8_t op;
    uint8_t languages;
};

/*
 * The row of a spelling, or NULL when no front end evaluates it.  The rows
 * are in no order; a lookup is a scan, made when a builtin is declared or a
 * feature macro is asked, not per evaluation.
 */
static inline const VfoldRow *vfold_find(const char *name, size_t length)
{
    static constexpr VfoldRow rows[] = {
#define INTEGER_BUILTIN(spelling, id, flags, prototype, operation)             \
    {spelling, Vfold##operation, VFOLD_BOTH},
#include "frontend/integer-builtins.inc"
#undef INTEGER_BUILTIN
#define BUILTIN_FOLD(spelling, operation, languages)                           \
    {spelling, Vfold##operation, languages},
#include "frontend/builtin-fold.inc"
#undef BUILTIN_FOLD
    };

    for (const auto &row : rows)
        if (!strncmp(row.name, name, length) && !row.name[length])
            return &row;
    return nullptr;
}

/*
 * What __has_constexpr_builtin answers for a spelling vcc implements: 1 when
 * the language evaluates it, 0 when it does not, -1 when the spelling has
 * no row (the caller says 0 for a builtin vcc implements and has no row
 * for; clang's table answers for one vcc does not implement at all).
 */
static inline int vfold_claim(const char *name, size_t length, int cxx)
{
    const VfoldRow *row = vfold_find(name, length);
    unsigned wanted = VFOLD_C;

    if (!row)
        return -1;
    if (cxx)
        wanted = VFOLD_CXX;
    return (row->languages & wanted) != 0;
}

/* whether the row is evaluated by the language (the gate of an evaluator) */
static inline int vfold_in_language(const VfoldRow *row, int cxx)
{
    unsigned wanted = VFOLD_C;

    if (!row)
        return 0;
    if (cxx)
        wanted = VFOLD_CXX;
    return (row->languages & wanted) != 0;
}

/* ---- the integer operations, on the value's low `width` bits ----------- */

static inline common::UInt128 vfold_mask(common::UInt128 value, unsigned width)
{
    if (width >= 128)
        return value;
    return value & (((static_cast<common::UInt128>(1)) << width) - 1);
}

static inline unsigned vfold_count_ones(common::UInt128 value)
{
    return static_cast<unsigned>(
        std::popcount(static_cast<uint64_t>(value)) +
        std::popcount(static_cast<uint64_t>(value >> 64)));
}

/* the leading zeros of a width-bit value (width when it is 0) */
static inline unsigned vfold_leading_zeros(common::UInt128 value,
                                           unsigned width)
{
    common::UInt128 bits = vfold_mask(value, width);

    if (auto high = static_cast<uint64_t>(bits >> 64))
        return width - 128 + static_cast<unsigned>(std::countl_zero(high));
    return width - 64 +
           static_cast<unsigned>(std::countl_zero(static_cast<uint64_t>(bits)));
}

/* the trailing zeros of a nonzero value */
static inline unsigned vfold_trailing_zeros(common::UInt128 value)
{
    if (auto low = static_cast<uint64_t>(value))
        return static_cast<unsigned>(std::countr_zero(low));
    return 64 + static_cast<unsigned>(
                    std::countr_zero(static_cast<uint64_t>(value >> 64)));
}

/*
 * The integer operation op of the low width bits of value.  False when the
 * result is undefined and so not a constant: clz and ctz of 0 (clang's
 * ExprConstant says the same).  The result is not yet converted to the
 * call's type; for absolute it is the magnitude of the width-bit value read
 * as signed.
 */
static inline int vfold_integer(int op, common::UInt128 value, unsigned width,
                                common::UInt128 *result)
{
    common::UInt128 bits = vfold_mask(value, width), r = 0;

    switch (op) {
    case VfoldClz:
        if (!bits)
            return 0;
        r = vfold_leading_zeros(bits, width);
        break;
    case VfoldCtz:
        if (!bits)
            return 0;
        r = vfold_trailing_zeros(bits);
        break;
    case VfoldFfs:
        if (bits)
            r = vfold_trailing_zeros(bits) + 1;
        break;
    case VfoldPopcount:
        r = vfold_count_ones(bits);
        break;
    case VfoldParity:
        r = vfold_count_ones(bits) & 1;
        break;
    case VfoldClrsb: {
        /* the redundant sign bits: the leading bits equal to the sign bit,
           less that bit */
        common::UInt128 s = bits;

        if ((bits >> (width - 1)) & 1)
            s = vfold_mask(~bits, width);
        r = vfold_leading_zeros(s, width) - 1;
        break;
    }
    case VfoldBswap:
        for (unsigned i = 0; i < width / 8; i++)
            r = (r << 8) | ((bits >> (8 * i)) & 0xff);
        break;
    case VfoldBitreverse:
        for (unsigned i = 0; i < width; i++)
            r = (r << 1) | ((bits >> i) & 1);
        break;
    case VfoldAbsolute: {
        auto s = static_cast<common::Int128>(bits);

        if ((bits >> (width - 1)) & 1 && width < 128)
            s = static_cast<common::Int128>(
                bits | ~(((static_cast<common::UInt128>(1)) << width) - 1));
        if (s < 0)
            s = -s;
        r = static_cast<common::UInt128>(s);
        break;
    }
    default:
        return 0;
    }
    *result = r;
    return 1;
}

/* the width-bit value rotated by count (taken modulo the width) */
static inline common::UInt128 vfold_rotate(common::UInt128 value,
                                           unsigned width,
                                           common::UInt128 count, int right)
{
    common::UInt128 bits = vfold_mask(value, width);
    auto amount = static_cast<unsigned>(count % width);

    if (right)
        amount = (width - amount) % width;
    if (!amount)
        return bits;
    return vfold_mask((bits << amount) | (bits >> (width - amount)), width);
}

/* ---- C23's stdc_* and bitreverseg (vfold_stdc_bits) -------------------- */

/* the operations of the vfold_stdc_bits rows, C23 7.18.2-7.18.14 */
enum VfoldStdcKind {
    VfoldStdcLeadingZeros,
    VfoldStdcLeadingOnes,
    VfoldStdcTrailingOnes,
    VfoldStdcFirstLeadingZero,
    VfoldStdcFirstLeadingOne,
    VfoldStdcFirstTrailingZero,
    VfoldStdcFirstTrailingOne,
    VfoldStdcCountZeros,
    VfoldStdcBitWidth,
    VfoldStdcHasSingleBit,
    VfoldStdcBitCeil,
    VfoldStdcBitFloor,
    VfoldStdcRotateLeftBy,
    VfoldStdcRotateRightBy,
    VfoldStdcBitreverse,
};

/* the zero bits from the least significant end, width for a value with none */
static inline unsigned vfold_trailing_zeros_of(common::UInt128 value,
                                               unsigned width)
{
    if (!value)
        return width;
    return vfold_trailing_zeros(value);
}

/*
 * The stdc operation kind of the low width bits of value (width 1 for a
 * bool).  A rotation's count is count, read as negative when
 * count_negative (a signed count rotates the other way when negative, by
 * its magnitude modulo the width); the other operations ignore it.  False
 * when the result is not a constant.  The result is not yet converted to
 * the call's type.
 */
static inline int vfold_stdc(int kind, common::UInt128 value, unsigned width,
                             common::UInt128 count, int count_negative,
                             common::UInt128 *result)
{
    common::UInt128 bits = vfold_mask(value, width);
    common::UInt128 inverse = vfold_mask(~bits, width);
    common::UInt128 r = 0;

    switch (kind) {
    case VfoldStdcLeadingZeros:
        r = vfold_leading_zeros(bits, width);
        break;
    case VfoldStdcLeadingOnes:
        r = vfold_leading_zeros(inverse, width);
        break;
    case VfoldStdcTrailingOnes:
        r = vfold_trailing_zeros_of(inverse, width);
        break;
    case VfoldStdcFirstLeadingZero:
        if (inverse)
            r = vfold_leading_zeros(inverse, width) + 1;
        break;
    case VfoldStdcFirstLeadingOne:
        if (bits)
            r = vfold_leading_zeros(bits, width) + 1;
        break;
    case VfoldStdcFirstTrailingZero:
        if (inverse)
            r = vfold_trailing_zeros(inverse) + 1;
        break;
    case VfoldStdcFirstTrailingOne:
        if (bits)
            r = vfold_trailing_zeros(bits) + 1;
        break;
    case VfoldStdcCountZeros:
        r = width - vfold_count_ones(bits);
        break;
    case VfoldStdcBitWidth:
        r = width - vfold_leading_zeros(bits, width);
        break;
    case VfoldStdcHasSingleBit:
        r = vfold_count_ones(bits) == 1;
        break;
    case VfoldStdcBitCeil:
        /* 1 for 0 and 1; the power of two above x - 1, which wraps to 0
           when the type has none (clang) */
        r = 1;
        if (bits > 1) {
            unsigned shift = width - vfold_leading_zeros(bits - 1, width);

            r = 0;
            if (shift < width)
                r = (static_cast<common::UInt128>(1)) << shift;
        }
        break;
    case VfoldStdcBitFloor:
        if (bits)
            r = (static_cast<common::UInt128>(1))
                << (width - 1 - vfold_leading_zeros(bits, width));
        break;
    case VfoldStdcRotateLeftBy:
    case VfoldStdcRotateRightBy: {
        int right = kind == VfoldStdcRotateRightBy;

        r = bits;
        if (width <= 1)
            break;
        if (count_negative) {
            count = 0 - count;
            right = !right;
        }
        r = vfold_rotate(bits, width, count % width, right);
        break;
    }
    case VfoldStdcBitreverse:
        r = bits;
        if (width > 1 && !vfold_integer(VfoldBitreverse, bits, width, &r))
            return 0;
        break;
    default:
        return 0;
    }
    *result = r;
    return 1;
}

/* ---- clang's __builtin_align_up, _down and is_aligned (vfold_align) ---- */

enum VfoldAlignKind {
    VfoldAlignUp,
    VfoldAlignDown,
    VfoldAlignIsAligned,
};

/*
 * The align operation kind of an integer: modulo its width-bit type,
 * (x + a - 1) & ~(a - 1), x & ~(a - 1), x & (a - 1) == 0.  False unless
 * the alignment is a power of two of at most 2^(width-1) (clang: other
 * alignments are errors) and the width at most 128.
 */
static inline int vfold_align_integer(int kind, common::UInt128 value,
                                      common::UInt128 alignment, unsigned width,
                                      common::UInt128 *result)
{
    common::UInt128 bits = 0, mask = 0;

    if (!alignment || (alignment & (alignment - 1)) || width > 128 ||
        alignment > ((static_cast<common::UInt128>(1)) << (width - 1)))
        return 0;
    bits = vfold_mask(value, width);
    mask = vfold_mask(~(alignment - 1), width);
    switch (kind) {
    case VfoldAlignUp:
        *result = vfold_mask(bits + alignment - 1, width) & mask;
        return 1;
    case VfoldAlignDown:
        *result = bits & mask;
        return 1;
    default:
        *result = (bits & (alignment - 1)) == 0;
        return 1;
    }
}

#endif
