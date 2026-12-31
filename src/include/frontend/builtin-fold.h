/* builtin-fold.h: does a builtin fold in a constant expression, and how. */
#ifndef VCC_FRONTEND_BUILTIN_FOLD_H
#define VCC_FRONTEND_BUILTIN_FOLD_H
#include "common/constant-arithmetic.h"
#include "common/int128.h"
#include "common/softfloat.h"
#include "frontend/integer-builtins.h"
#include <array>
#include <bit>
/*
 * builtin-fold.h: does a builtin fold in a constant expression, and how.
 *
 * One fact, kept here (vfold_spelling_rows): each spelling that a front end
 * evaluates in a constant expression, the named operation (vfold_op) it is
 * an instance of, and the languages that evaluate it.  Three things read it:
 *
 *   - __has_constexpr_builtin(NAME) is vfold_claim's answer where vcc
 *     implements the builtin (frontend/pp/builtin.cpp, the C++ front end's
 *     feature checks), so a claim is the row, never a second table;
 *   - the C front end folds a library call through the row's operation
 *     (frontend/cplusplus/c/constant-eval.cpp) and its builtin nodes through the same
 *     operations;
 *   - the C++ front end evaluates a registry row only where the row has the
 *     C++ bit (ext/gnu/builtin-registry.cpp, constant-evaluation.cpp);
 *   - sema's constant evaluation computes its bit builtins and vector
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
 * The builtins a constant expression folds, besides integer-builtins.h's
 * (which every front end folds).  A row's languages bit is set when that
 * front end evaluates the builtin, and clear when it does not (yet): a
 * spelling not listed folds nowhere, and __has_constexpr_builtin says so.
 * A name where clang's answer differs is the exception that is stated with
 * it.  Maintained here; tools/gen-builtin-registrations.py reads the rows
 * as text.
 */
inline constexpr auto vfold_spelling_rows = std::to_array<VfoldRow>({
    /* the integer operations on more spellings than integer-builtins.h has */
    {.name = "__builtin_ffs", .op = VfoldFfs, .languages = VFOLD_BOTH},
    {.name = "__builtin_ffsl", .op = VfoldFfs, .languages = VFOLD_BOTH},
    {.name = "__builtin_ffsll", .op = VfoldFfs, .languages = VFOLD_BOTH},
    {.name = "__builtin_abs", .op = VfoldAbsolute, .languages = VFOLD_BOTH},
    {.name = "__builtin_labs", .op = VfoldAbsolute, .languages = VFOLD_BOTH},
    {.name = "__builtin_llabs", .op = VfoldAbsolute, .languages = VFOLD_BOTH},
    {.name = "__builtin_eh_return_data_regno",
     .op = VfoldExpect,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_expect", .op = VfoldExpect, .languages = VFOLD_BOTH},
    {.name = "__builtin_expect_with_probability",
     .op = VfoldExpect,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_bswapg",
     .op = VfoldBswapGeneric,
     .languages = VFOLD_CXX},
    {.name = "__builtin_launder", .op = VfoldIdentity, .languages = VFOLD_CXX},
    {.name = "__builtin_align_up", .op = VfoldAlign, .languages = VFOLD_CXX},
    {.name = "__builtin_align_down", .op = VfoldAlign, .languages = VFOLD_CXX},
    {.name = "__builtin_is_aligned", .op = VfoldAlign, .languages = VFOLD_CXX},

    /* no value: the C front end has no constant expression it could be part of,
       which clang's __has_constexpr_builtin does not tell apart */
    {.name = "__builtin_assume", .op = VfoldAssume, .languages = VFOLD_CXX},

    /* the type-generic counts */
    {.name = "__builtin_clzg", .op = VfoldClzGeneric, .languages = VFOLD_BOTH},
    {.name = "__builtin_ctzg", .op = VfoldCtzGeneric, .languages = VFOLD_BOTH},
    {.name = "__builtin_popcountg",
     .op = VfoldPopcountGeneric,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_count_ones",
     .op = VfoldStdcCountOnes,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_trailing_zeros",
     .op = VfoldStdcTrailingZeros,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_rotate_left",
     .op = VfoldStdcRotateLeft,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_rotate_right",
     .op = VfoldStdcRotateRight,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_leading_zeros",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_leading_ones",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_trailing_ones",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_leading_zero",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_leading_one",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_trailing_zero",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_trailing_one",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_count_zeros",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_bit_width",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_has_single_bit",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_bit_ceil",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_bit_floor",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_bitreverseg",
     .op = VfoldStdcBits,
     .languages = VFOLD_CXX},

    /* AArch64's spellings of integer operations (target-builtins.h maps them
       to the C front end's nodes of the same operation) */
    {.name = "__builtin_arm_clz", .op = VfoldClz, .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_clz64", .op = VfoldClz, .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_cls", .op = VfoldClrsb, .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_cls64", .op = VfoldClrsb, .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_rbit",
     .op = VfoldBitreverse,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_rbit64",
     .op = VfoldBitreverse,
     .languages = VFOLD_BOTH},

    /* queries */
    {.name = "__builtin_constant_p",
     .op = VfoldConstantP,
     .languages = VFOLD_BOTH},
    {.name = "__atomic_always_lock_free",
     .op = VfoldLockFree,
     .languages = VFOLD_BOTH},
    {.name = "__atomic_is_lock_free",
     .op = VfoldLockFree,
     .languages = VFOLD_BOTH},
    {.name = "__c11_atomic_is_lock_free",
     .op = VfoldLockFree,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_classify_type",
     .op = VfoldClassifyType,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_object_size",
     .op = VfoldObjectSize,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_dynamic_object_size",
     .op = VfoldObjectSize,
     .languages = VFOLD_BOTH},

    /* floating values: the sign operations, the constants, the classes and
       the comparisons of <math.h>; infl and nanl fold as an operand. */
    {.name = "__builtin_fabs", .op = VfoldFabs, .languages = VFOLD_BOTH},
    {.name = "__builtin_fabsf", .op = VfoldFabs, .languages = VFOLD_BOTH},
    {.name = "__builtin_fabsl", .op = VfoldFabs, .languages = VFOLD_BOTH},
    {.name = "__builtin_copysign",
     .op = VfoldCopysign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_copysignf",
     .op = VfoldCopysign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_copysignl",
     .op = VfoldCopysign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmin", .op = VfoldFmin, .languages = VFOLD_BOTH},
    {.name = "__builtin_fminf", .op = VfoldFmin, .languages = VFOLD_BOTH},
    {.name = "__builtin_fminl", .op = VfoldFmin, .languages = VFOLD_BOTH},
    {.name = "__builtin_fmax", .op = VfoldFmax, .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaxf", .op = VfoldFmax, .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaxl", .op = VfoldFmax, .languages = VFOLD_BOTH},
    {.name = "__builtin_fminimum_num",
     .op = VfoldFminimumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fminimum_numf",
     .op = VfoldFminimumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fminimum_numl",
     .op = VfoldFminimumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaximum_num",
     .op = VfoldFmaximumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaximum_numf",
     .op = VfoldFmaximumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaximum_numl",
     .op = VfoldFmaximumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_huge_val", .op = VfoldHugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_huge_valf",
     .op = VfoldHugeVal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_huge_vall",
     .op = VfoldHugeVal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_inf", .op = VfoldHugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_inff", .op = VfoldHugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_infl", .op = VfoldHugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_nan", .op = VfoldNan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nanf", .op = VfoldNan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nanl", .op = VfoldNan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nans", .op = VfoldNan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nansf", .op = VfoldNan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nansl", .op = VfoldNan, .languages = VFOLD_BOTH},
    {.name = "__builtin_isnan", .op = VfoldIsnan, .languages = VFOLD_BOTH},
    {.name = "__builtin_isinf", .op = VfoldIsinf, .languages = VFOLD_BOTH},
    {.name = "__builtin_isinf_sign",
     .op = VfoldIsinfSign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isfinite",
     .op = VfoldIsfinite,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isnormal",
     .op = VfoldIsnormal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_signbit", .op = VfoldSignbit, .languages = VFOLD_BOTH},
    {.name = "__builtin_signbitf", .op = VfoldSignbit, .languages = VFOLD_BOTH},
    {.name = "__builtin_signbitl", .op = VfoldSignbit, .languages = VFOLD_BOTH},
    {.name = "__builtin_fpclassify",
     .op = VfoldFpclassify,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isfpclass",
     .op = VfoldIsfpclass,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_iszero", .op = VfoldIszero, .languages = VFOLD_BOTH},
    {.name = "__builtin_issubnormal",
     .op = VfoldIssubnormal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_issignaling",
     .op = VfoldIssignaling,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isgreater",
     .op = VfoldIsgreater,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isgreaterequal",
     .op = VfoldIsgreaterequal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isless", .op = VfoldIsless, .languages = VFOLD_BOTH},
    {.name = "__builtin_islessequal",
     .op = VfoldIslessequal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_islessgreater",
     .op = VfoldIslessgreater,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isunordered",
     .op = VfoldIsunordered,
     .languages = VFOLD_BOTH},
    /* AArch64's scalar half-precision add and subtract fold as the + and - they
       lower to; the C++ front end does not yet (a _Float16 operation) */
    {.name = "__builtin_neon_vaddh_f16",
     .op = VfoldFp16Arithmetic,
     .languages = VFOLD_C},
    {.name = "__builtin_neon_vsubh_f16",
     .op = VfoldFp16Arithmetic,
     .languages = VFOLD_C},

    /* the string and memory functions on arrays of constants */
    {.name = "__builtin_strlen", .op = VfoldStrlen, .languages = VFOLD_BOTH},
    {.name = "__builtin_strcmp", .op = VfoldStrcmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_strncmp", .op = VfoldStrncmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_memcmp", .op = VfoldMemcmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_memchr", .op = VfoldMemchr, .languages = VFOLD_BOTH},
    {.name = "__builtin_char_memchr",
     .op = VfoldMemchr,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_wcslen", .op = VfoldWcslen, .languages = VFOLD_BOTH},
    {.name = "__builtin_wmemcmp", .op = VfoldWmemcmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_wmemchr", .op = VfoldWmemchr, .languages = VFOLD_BOTH},
    {.name = "__builtin_bcmp", .op = VfoldMemcmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_wcscmp", .op = VfoldWcscmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_wcsncmp", .op = VfoldWcsncmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_strchr", .op = VfoldStrchr, .languages = VFOLD_BOTH},
    {.name = "__builtin_wcschr", .op = VfoldWcschr, .languages = VFOLD_BOTH},

    /* the overflow checks (they write the object the third argument points to) */
    {.name = "__builtin_add_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_sub_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_mul_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_sadd_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_saddl_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_saddll_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_uadd_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_uaddl_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_uaddll_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_ssub_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_ssubl_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_ssubll_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_usub_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_usubl_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_usubll_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_smul_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_smull_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_smulll_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_umul_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_umull_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_umulll_overflow",
     .op = VfoldOverflow,
     .languages = VFOLD_CXX},

    /* clang's add and subtract with carry (they write the object the last
       argument points to) */
    {.name = "__builtin_addcb", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_addcs", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_addc", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_addcl", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_addcll", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_subcb", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_subcs", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_subc", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_subcl", .op = VfoldAddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_subcll", .op = VfoldAddCarry, .languages = VFOLD_CXX},

    /* x86's add with carry writes through its last argument: no front end
       evaluates it (clang says it does) */
    {.name = "__builtin_ia32_addcarryx_u64",
     .op = VfoldAddCarry,
     .languages = VFOLD_NEITHER},
});

namespace frontend
{
/* the operation an integer builtin's row folds with */
constexpr VfoldOp integer_fold_operation(IntegerFold fold)
{
    switch (fold) {
    case IntegerFold::Clz:
        return VfoldClz;
    case IntegerFold::Ctz:
        return VfoldCtz;
    case IntegerFold::Popcount:
        return VfoldPopcount;
    case IntegerFold::Parity:
        return VfoldParity;
    case IntegerFold::Clrsb:
        return VfoldClrsb;
    case IntegerFold::Bswap:
        return VfoldBswap;
    case IntegerFold::Bitreverse:
        return VfoldBitreverse;
    case IntegerFold::RotateLeft:
        return VfoldRotateLeft;
    case IntegerFold::RotateRight:
        return VfoldRotateRight;
    }
    return VfoldNone;
}

constexpr std::array<VfoldRow, integer_builtins.size()> integer_fold_rows()
{
    std::array<VfoldRow, integer_builtins.size()> rows = {};

    for (size_t i = 0; i < rows.size(); i++)
        rows[i] = {.name = integer_builtins[i].name,
                   .op = static_cast<uint8_t>(
                       integer_fold_operation(integer_builtins[i].fold)),
                   .languages = VFOLD_BOTH};
    return rows;
}
} // namespace frontend

/* integer-builtins.h's spellings: every front end folds them */
inline constexpr auto vfold_integer_rows = frontend::integer_fold_rows();

/*
 * The row of a spelling, or NULL when no front end evaluates it.  The rows
 * are in no order; a lookup is a scan, made when a builtin is declared or a
 * feature macro is asked, not per evaluation.
 */
inline const VfoldRow *vfold_find(const char *name, size_t length)
{
    for (const auto &row : vfold_integer_rows)
        if (!strncmp(row.name, name, length) && !row.name[length])
            return &row;
    for (const auto &row : vfold_spelling_rows)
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
inline int vfold_claim(const char *name, size_t length, int cxx)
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
inline int vfold_in_language(const VfoldRow *row, int cxx)
{
    unsigned wanted = VFOLD_C;

    if (!row)
        return 0;
    if (cxx)
        wanted = VFOLD_CXX;
    return (row->languages & wanted) != 0;
}

/* ---- the integer operations, on the value's low `width` bits ----------- */

inline common::UInt128 vfold_mask(common::UInt128 value, unsigned width)
{
    if (width >= 128)
        return value;
    return value & (((static_cast<common::UInt128>(1)) << width) - 1);
}

inline unsigned vfold_count_ones(common::UInt128 value)
{
    return static_cast<unsigned>(
        std::popcount(static_cast<uint64_t>(value)) +
        std::popcount(static_cast<uint64_t>(value >> 64)));
}

/* the leading zeros of a width-bit value (width when it is 0) */
inline unsigned vfold_leading_zeros(common::UInt128 value, unsigned width)
{
    common::UInt128 bits = vfold_mask(value, width);

    if (auto high = static_cast<uint64_t>(bits >> 64))
        return width - 128 + static_cast<unsigned>(std::countl_zero(high));
    return width - 64 +
           static_cast<unsigned>(std::countl_zero(static_cast<uint64_t>(bits)));
}

/* the trailing zeros of a nonzero value */
inline unsigned vfold_trailing_zeros(common::UInt128 value)
{
    if (auto low = static_cast<uint64_t>(value))
        return static_cast<unsigned>(std::countr_zero(low));
    return 64 + static_cast<unsigned>(
                    std::countr_zero(static_cast<uint64_t>(value >> 64)));
}

namespace frontend
{

/*
 * The classification op of value, a value of format.  False when op is none.
 */
inline bool fold_float_class(int op, common::FloatFormat format,
                             common::UInt128 value, int *result)
{
    const uint32_t is = common::float_class(format, value);
    uint32_t wanted = 0;

    switch (op) {
    case VfoldIsnan:
        wanted = common::FloatClassNan;
        break;
    case VfoldIsinf:
        wanted = common::FloatClassInfinity;
        break;
    case VfoldIsinfSign:
        *result = (is == common::FloatClassPositiveInfinity) -
                  (is == common::FloatClassNegativeInfinity);
        return true;
    case VfoldIsfinite:
        wanted = common::FloatClassFinite;
        break;
    case VfoldIsnormal:
        wanted = common::FloatClassNormal;
        break;
    case VfoldIssubnormal:
        wanted = common::FloatClassSubnormal;
        break;
    case VfoldIszero:
        wanted = common::FloatClassZero;
        break;
    case VfoldIssignaling:
        wanted = common::FloatClassSignalingNan;
        break;
    case VfoldSignbit: /* (a NaN's too, which its class does not say) */
        *result = static_cast<int>(value >> 127);
        return true;
    default:
        return false;
    }
    *result = (is & wanted) != 0;
    return true;
}

/* the comparison op of two values of one format; false when op is none */
inline bool fold_float_compare(int op, common::UInt128 a, common::UInt128 b,
                               int *result)
{
    /* (-1, 0, 1; 2 unordered) */
    const int order = common::softfloat_compare(a, b);

    switch (op) {
    case VfoldIsgreater:
        *result = order == 1;
        return true;
    case VfoldIsgreaterequal:
        *result = order == 1 || order == 0;
        return true;
    case VfoldIsless:
        *result = order == -1;
        return true;
    case VfoldIslessequal:
        *result = order == -1 || order == 0;
        return true;
    case VfoldIslessgreater:
        *result = order == -1 || order == 1;
        return true;
    case VfoldIsunordered:
        *result = order == 2;
        return true;
    default:
        return false;
    }
}

/* fmin, fmax and the *_num forms, as llvm's minnum, maxnum, minimumnum and
   maximumnum: the *_num ones ignore a signaling NaN as any other, the others
   give it quieted; -0 is below +0 */
inline common::UInt128 fold_float_extremum(int op, common::UInt128 a,
                                           common::UInt128 b)
{
    const common::UInt128 sign = common::UInt128{1} << 127;
    const common::UInt128 quiet = common::UInt128{1} << 111;
    const bool maximum = op == VfoldFmax || op == VfoldFmaximumNum;
    const bool numbers = op == VfoldFminimumNum || op == VfoldFmaximumNum;
    const bool a_nan = common::softfloat_is_nan(a);
    const bool b_nan = common::softfloat_is_nan(b);

    if (!numbers && a_nan && !(a & quiet))
        return a | quiet;
    if (b_nan && (a_nan || (!numbers && !(b & quiet))))
        return b | quiet;
    if (a_nan)
        return b;
    if (b_nan)
        return a;
    if (!common::softfloat_is_nonzero(a) && !common::softfloat_is_nonzero(b))
        return ((a & sign) != 0) == maximum ? b : a;
    return common::softfloat_compare(a, b) == (maximum ? -1 : 1) ? b : a;
}

} // namespace frontend

/*
 * The integer operation op of the low width bits of value.  False when the
 * result is undefined and so not a constant: clz and ctz of 0 (clang's
 * ExprConstant says the same).  The result is not yet converted to the
 * call's type; for absolute it is the magnitude of the width-bit value read
 * as signed.
 */
inline int vfold_integer(int op, common::UInt128 value, unsigned width,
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
inline common::UInt128 vfold_rotate(common::UInt128 value, unsigned width,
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
inline unsigned vfold_trailing_zeros_of(common::UInt128 value, unsigned width)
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
inline int vfold_stdc(int kind, common::UInt128 value, unsigned width,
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
inline int vfold_align_integer(int kind, common::UInt128 value,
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
