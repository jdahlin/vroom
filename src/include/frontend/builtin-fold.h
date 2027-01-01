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

namespace frontend
{

enum class VfoldOp : uint8_t {
    None,
    /* the integer operations (vfold_integer, vfold_rotate) */
    Clz,
    Ctz,
    Ffs,
    Popcount,
    Parity,
    Clrsb,
    Bswap,
    Bitreverse,
    RotateLeft,
    RotateRight,
    Absolute,
    Expect,
    /* the type-generic counts: clzg, ctzg, popcountg and C23's stdc_* */
    ClzGeneric,
    CtzGeneric,
    PopcountGeneric,
    StdcRotateLeft,
    StdcRotateRight,
    StdcCountOnes,
    StdcTrailingZeros,
    /* the rest of C23's stdc_* and bitreverseg (C++ front end) */
    StdcBits,
    /* the byte swap of any integer width */
    BswapGeneric,
    /* clang's __builtin_align_up, _down and is_aligned (C++ front end) */
    Align,
    /* the queries about the argument or its type */
    ConstantP,
    LockFree,
    ClassifyType,
    ObjectSize,
    Identity,
    /* the floating operations */
    Fabs,
    Copysign,
    Fmin,
    Fmax,
    FminimumNum,
    FmaximumNum,
    Isnan,
    Isinf,
    IsinfSign,
    Isfinite,
    Isnormal,
    Signbit,
    Fpclassify,
    Isfpclass,
    Iszero,
    Issubnormal,
    Issignaling,
    Isgreater,
    Isgreaterequal,
    Isless,
    Islessequal,
    Islessgreater,
    Isunordered,
    HugeVal,
    Nan,
    Fp16Arithmetic,
    /* the string and memory functions on constant arrays */
    Strlen,
    Strcmp,
    Strncmp,
    Memcmp,
    Memchr,
    Wcslen,
    Wmemcmp,
    Wmemchr,
    Wcscmp,
    Wcsncmp,
    Strchr,
    Wcschr,
    /* the overflow checks and the add-with-carry */
    Overflow,
    AddCarry,
    /* clang's __builtin_assume: no value, the argument not evaluated */
    Assume,
};

/* the languages that evaluate a row (VFOLD_NEITHER: a builtin that is
   implemented and folds nowhere, which is said so that clang's answer, which
   is for clang's builtin, is not taken for it) */
inline constexpr uint8_t VFOLD_NEITHER = 0;
inline constexpr uint8_t VFOLD_C = 1;
inline constexpr uint8_t VFOLD_CXX = 2;
inline constexpr uint8_t VFOLD_BOTH = 3;

struct VfoldRow {
    const char *name;
    VfoldOp op;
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
    {.name = "__builtin_ffs", .op = VfoldOp::Ffs, .languages = VFOLD_BOTH},
    {.name = "__builtin_ffsl", .op = VfoldOp::Ffs, .languages = VFOLD_BOTH},
    {.name = "__builtin_ffsll", .op = VfoldOp::Ffs, .languages = VFOLD_BOTH},
    {.name = "__builtin_abs", .op = VfoldOp::Absolute, .languages = VFOLD_BOTH},
    {.name = "__builtin_labs",
     .op = VfoldOp::Absolute,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_llabs",
     .op = VfoldOp::Absolute,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_eh_return_data_regno",
     .op = VfoldOp::Expect,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_expect",
     .op = VfoldOp::Expect,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_expect_with_probability",
     .op = VfoldOp::Expect,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_bswapg",
     .op = VfoldOp::BswapGeneric,
     .languages = VFOLD_CXX},
    {.name = "__builtin_launder",
     .op = VfoldOp::Identity,
     .languages = VFOLD_CXX},
    {.name = "__builtin_align_up",
     .op = VfoldOp::Align,
     .languages = VFOLD_CXX},
    {.name = "__builtin_align_down",
     .op = VfoldOp::Align,
     .languages = VFOLD_CXX},
    {.name = "__builtin_is_aligned",
     .op = VfoldOp::Align,
     .languages = VFOLD_CXX},

    /* no value: the C front end has no constant expression it could be part of,
       which clang's __has_constexpr_builtin does not tell apart */
    {.name = "__builtin_assume", .op = VfoldOp::Assume, .languages = VFOLD_CXX},

    /* the type-generic counts */
    {.name = "__builtin_clzg",
     .op = VfoldOp::ClzGeneric,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_ctzg",
     .op = VfoldOp::CtzGeneric,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_popcountg",
     .op = VfoldOp::PopcountGeneric,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_count_ones",
     .op = VfoldOp::StdcCountOnes,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_trailing_zeros",
     .op = VfoldOp::StdcTrailingZeros,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_rotate_left",
     .op = VfoldOp::StdcRotateLeft,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_rotate_right",
     .op = VfoldOp::StdcRotateRight,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_stdc_leading_zeros",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_leading_ones",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_trailing_ones",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_leading_zero",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_leading_one",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_trailing_zero",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_first_trailing_one",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_count_zeros",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_bit_width",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_has_single_bit",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_bit_ceil",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_stdc_bit_floor",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},
    {.name = "__builtin_bitreverseg",
     .op = VfoldOp::StdcBits,
     .languages = VFOLD_CXX},

    /* AArch64's spellings of integer operations (target-builtins.h maps them
       to the C front end's nodes of the same operation) */
    {.name = "__builtin_arm_clz", .op = VfoldOp::Clz, .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_clz64",
     .op = VfoldOp::Clz,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_cls",
     .op = VfoldOp::Clrsb,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_cls64",
     .op = VfoldOp::Clrsb,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_rbit",
     .op = VfoldOp::Bitreverse,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_arm_rbit64",
     .op = VfoldOp::Bitreverse,
     .languages = VFOLD_BOTH},

    /* queries */
    {.name = "__builtin_constant_p",
     .op = VfoldOp::ConstantP,
     .languages = VFOLD_BOTH},
    {.name = "__atomic_always_lock_free",
     .op = VfoldOp::LockFree,
     .languages = VFOLD_BOTH},
    {.name = "__atomic_is_lock_free",
     .op = VfoldOp::LockFree,
     .languages = VFOLD_BOTH},
    {.name = "__c11_atomic_is_lock_free",
     .op = VfoldOp::LockFree,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_classify_type",
     .op = VfoldOp::ClassifyType,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_object_size",
     .op = VfoldOp::ObjectSize,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_dynamic_object_size",
     .op = VfoldOp::ObjectSize,
     .languages = VFOLD_BOTH},

    /* floating values: the sign operations, the constants, the classes and
       the comparisons of <math.h>; infl and nanl fold as an operand. */
    {.name = "__builtin_fabs", .op = VfoldOp::Fabs, .languages = VFOLD_BOTH},
    {.name = "__builtin_fabsf", .op = VfoldOp::Fabs, .languages = VFOLD_BOTH},
    {.name = "__builtin_fabsl", .op = VfoldOp::Fabs, .languages = VFOLD_BOTH},
    {.name = "__builtin_copysign",
     .op = VfoldOp::Copysign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_copysignf",
     .op = VfoldOp::Copysign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_copysignl",
     .op = VfoldOp::Copysign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmin", .op = VfoldOp::Fmin, .languages = VFOLD_BOTH},
    {.name = "__builtin_fminf", .op = VfoldOp::Fmin, .languages = VFOLD_BOTH},
    {.name = "__builtin_fminl", .op = VfoldOp::Fmin, .languages = VFOLD_BOTH},
    {.name = "__builtin_fmax", .op = VfoldOp::Fmax, .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaxf", .op = VfoldOp::Fmax, .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaxl", .op = VfoldOp::Fmax, .languages = VFOLD_BOTH},
    {.name = "__builtin_fminimum_num",
     .op = VfoldOp::FminimumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fminimum_numf",
     .op = VfoldOp::FminimumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fminimum_numl",
     .op = VfoldOp::FminimumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaximum_num",
     .op = VfoldOp::FmaximumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaximum_numf",
     .op = VfoldOp::FmaximumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fmaximum_numl",
     .op = VfoldOp::FmaximumNum,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_huge_val",
     .op = VfoldOp::HugeVal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_huge_valf",
     .op = VfoldOp::HugeVal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_huge_vall",
     .op = VfoldOp::HugeVal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_inf", .op = VfoldOp::HugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_inff", .op = VfoldOp::HugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_infl", .op = VfoldOp::HugeVal, .languages = VFOLD_BOTH},
    {.name = "__builtin_nan", .op = VfoldOp::Nan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nanf", .op = VfoldOp::Nan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nanl", .op = VfoldOp::Nan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nans", .op = VfoldOp::Nan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nansf", .op = VfoldOp::Nan, .languages = VFOLD_BOTH},
    {.name = "__builtin_nansl", .op = VfoldOp::Nan, .languages = VFOLD_BOTH},
    {.name = "__builtin_isnan", .op = VfoldOp::Isnan, .languages = VFOLD_BOTH},
    {.name = "__builtin_isinf", .op = VfoldOp::Isinf, .languages = VFOLD_BOTH},
    {.name = "__builtin_isinf_sign",
     .op = VfoldOp::IsinfSign,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isfinite",
     .op = VfoldOp::Isfinite,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isnormal",
     .op = VfoldOp::Isnormal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_signbit",
     .op = VfoldOp::Signbit,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_signbitf",
     .op = VfoldOp::Signbit,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_signbitl",
     .op = VfoldOp::Signbit,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_fpclassify",
     .op = VfoldOp::Fpclassify,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isfpclass",
     .op = VfoldOp::Isfpclass,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_iszero",
     .op = VfoldOp::Iszero,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_issubnormal",
     .op = VfoldOp::Issubnormal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_issignaling",
     .op = VfoldOp::Issignaling,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isgreater",
     .op = VfoldOp::Isgreater,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isgreaterequal",
     .op = VfoldOp::Isgreaterequal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isless",
     .op = VfoldOp::Isless,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_islessequal",
     .op = VfoldOp::Islessequal,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_islessgreater",
     .op = VfoldOp::Islessgreater,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_isunordered",
     .op = VfoldOp::Isunordered,
     .languages = VFOLD_BOTH},
    /* AArch64's scalar half-precision add and subtract fold as the + and - they
       lower to; the C++ front end does not yet (a _Float16 operation) */
    {.name = "__builtin_neon_vaddh_f16",
     .op = VfoldOp::Fp16Arithmetic,
     .languages = VFOLD_C},
    {.name = "__builtin_neon_vsubh_f16",
     .op = VfoldOp::Fp16Arithmetic,
     .languages = VFOLD_C},

    /* the string and memory functions on arrays of constants */
    {.name = "__builtin_strlen",
     .op = VfoldOp::Strlen,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_strcmp",
     .op = VfoldOp::Strcmp,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_strncmp",
     .op = VfoldOp::Strncmp,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_memcmp",
     .op = VfoldOp::Memcmp,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_memchr",
     .op = VfoldOp::Memchr,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_char_memchr",
     .op = VfoldOp::Memchr,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_wcslen",
     .op = VfoldOp::Wcslen,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_wmemcmp",
     .op = VfoldOp::Wmemcmp,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_wmemchr",
     .op = VfoldOp::Wmemchr,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_bcmp", .op = VfoldOp::Memcmp, .languages = VFOLD_BOTH},
    {.name = "__builtin_wcscmp",
     .op = VfoldOp::Wcscmp,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_wcsncmp",
     .op = VfoldOp::Wcsncmp,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_strchr",
     .op = VfoldOp::Strchr,
     .languages = VFOLD_BOTH},
    {.name = "__builtin_wcschr",
     .op = VfoldOp::Wcschr,
     .languages = VFOLD_BOTH},

    /* the overflow checks (they write the object the third argument points to) */
    {.name = "__builtin_add_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_sub_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_mul_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_sadd_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_saddl_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_saddll_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_uadd_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_uaddl_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_uaddll_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_ssub_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_ssubl_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_ssubll_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_usub_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_usubl_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_usubll_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_smul_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_smull_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_smulll_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_umul_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_umull_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},
    {.name = "__builtin_umulll_overflow",
     .op = VfoldOp::Overflow,
     .languages = VFOLD_CXX},

    /* clang's add and subtract with carry (they write the object the last
       argument points to) */
    {.name = "__builtin_addcb",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_addcs",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_addc", .op = VfoldOp::AddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_addcl",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_addcll",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_subcb",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_subcs",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_subc", .op = VfoldOp::AddCarry, .languages = VFOLD_CXX},
    {.name = "__builtin_subcl",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},
    {.name = "__builtin_subcll",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_CXX},

    /* x86's add with carry writes through its last argument: no front end
       evaluates it (clang says it does) */
    {.name = "__builtin_ia32_addcarryx_u64",
     .op = VfoldOp::AddCarry,
     .languages = VFOLD_NEITHER},
});

/* the operation an integer builtin's row folds with */
constexpr VfoldOp integer_fold_operation(IntegerFold fold)
{
    switch (fold) {
    case IntegerFold::Clz:
        return VfoldOp::Clz;
    case IntegerFold::Ctz:
        return VfoldOp::Ctz;
    case IntegerFold::Popcount:
        return VfoldOp::Popcount;
    case IntegerFold::Parity:
        return VfoldOp::Parity;
    case IntegerFold::Clrsb:
        return VfoldOp::Clrsb;
    case IntegerFold::Bswap:
        return VfoldOp::Bswap;
    case IntegerFold::Bitreverse:
        return VfoldOp::Bitreverse;
    case IntegerFold::RotateLeft:
        return VfoldOp::RotateLeft;
    case IntegerFold::RotateRight:
        return VfoldOp::RotateRight;
    }
    return VfoldOp::None;
}

constexpr std::array<VfoldRow, integer_builtins.size()> integer_fold_rows()
{
    std::array<VfoldRow, integer_builtins.size()> rows = {};

    for (size_t i = 0; i < rows.size(); i++)
        rows[i] = {.name = integer_builtins[i].name,
                   .op = integer_fold_operation(integer_builtins[i].fold),
                   .languages = VFOLD_BOTH};
    return rows;
}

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

/*
 * The classification op of value, a value of format.  False when op is none.
 */
inline bool fold_float_class(VfoldOp op, common::FloatFormat format,
                             common::UInt128 value, int *result)
{
    const uint32_t is = common::float_class(format, value);
    uint32_t wanted = 0;

    switch (op) {
    case VfoldOp::Isnan:
        wanted = common::FloatClassNan;
        break;
    case VfoldOp::Isinf:
        wanted = common::FloatClassInfinity;
        break;
    case VfoldOp::IsinfSign:
        *result = (is == common::FloatClassPositiveInfinity) -
                  (is == common::FloatClassNegativeInfinity);
        return true;
    case VfoldOp::Isfinite:
        wanted = common::FloatClassFinite;
        break;
    case VfoldOp::Isnormal:
        wanted = common::FloatClassNormal;
        break;
    case VfoldOp::Issubnormal:
        wanted = common::FloatClassSubnormal;
        break;
    case VfoldOp::Iszero:
        wanted = common::FloatClassZero;
        break;
    case VfoldOp::Issignaling:
        wanted = common::FloatClassSignalingNan;
        break;
    case VfoldOp::Signbit: /* (a NaN's too, which its class does not say) */
        *result = static_cast<int>(value >> 127);
        return true;
    default:
        return false;
    }
    *result = (is & wanted) != 0;
    return true;
}

/* the comparison op of two values of one format; false when op is none */
inline bool fold_float_compare(VfoldOp op, common::UInt128 a, common::UInt128 b,
                               int *result)
{
    /* (-1, 0, 1; 2 unordered) */
    const int order = common::softfloat_compare(a, b);

    switch (op) {
    case VfoldOp::Isgreater:
        *result = order == 1;
        return true;
    case VfoldOp::Isgreaterequal:
        *result = order == 1 || order == 0;
        return true;
    case VfoldOp::Isless:
        *result = order == -1;
        return true;
    case VfoldOp::Islessequal:
        *result = order == -1 || order == 0;
        return true;
    case VfoldOp::Islessgreater:
        *result = order == -1 || order == 1;
        return true;
    case VfoldOp::Isunordered:
        *result = order == 2;
        return true;
    default:
        return false;
    }
}

/* fmin, fmax and the *_num forms, as llvm's minnum, maxnum, minimumnum and
   maximumnum: the *_num ones ignore a signaling NaN as any other, the others
   give it quieted; -0 is below +0 */
inline common::UInt128 fold_float_extremum(VfoldOp op, common::UInt128 a,
                                           common::UInt128 b)
{
    const common::UInt128 sign = common::UInt128{1} << 127;
    const common::UInt128 quiet = common::UInt128{1} << 111;
    const bool maximum = op == VfoldOp::Fmax || op == VfoldOp::FmaximumNum;
    const bool numbers =
        op == VfoldOp::FminimumNum || op == VfoldOp::FmaximumNum;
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

/*
 * The integer operation op of the low width bits of value.  False when the
 * result is undefined and so not a constant: clz and ctz of 0 (clang's
 * ExprConstant says the same).  The result is not yet converted to the
 * call's type; for absolute it is the magnitude of the width-bit value read
 * as signed.
 */
inline int vfold_integer(VfoldOp op, common::UInt128 value, unsigned width,
                         common::UInt128 *result)
{
    common::UInt128 bits = vfold_mask(value, width), r = 0;

    switch (op) {
    case VfoldOp::Clz:
        if (!bits)
            return 0;
        r = vfold_leading_zeros(bits, width);
        break;
    case VfoldOp::Ctz:
        if (!bits)
            return 0;
        r = vfold_trailing_zeros(bits);
        break;
    case VfoldOp::Ffs:
        if (bits)
            r = vfold_trailing_zeros(bits) + 1;
        break;
    case VfoldOp::Popcount:
        r = vfold_count_ones(bits);
        break;
    case VfoldOp::Parity:
        r = vfold_count_ones(bits) & 1;
        break;
    case VfoldOp::Clrsb: {
        /* the redundant sign bits: the leading bits equal to the sign bit,
           less that bit */
        common::UInt128 s = bits;

        if ((bits >> (width - 1)) & 1)
            s = vfold_mask(~bits, width);
        r = vfold_leading_zeros(s, width) - 1;
        break;
    }
    case VfoldOp::Bswap:
        for (unsigned i = 0; i < width / 8; i++)
            r = (r << 8) | ((bits >> (8 * i)) & 0xff);
        break;
    case VfoldOp::Bitreverse:
        for (unsigned i = 0; i < width; i++)
            r = (r << 1) | ((bits >> i) & 1);
        break;
    case VfoldOp::Absolute: {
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

/* ... of C23's rotations: a negative count turns the other way, by its
   magnitude */
inline common::UInt128 vfold_rotate_by(common::UInt128 bits, unsigned width,
                                       common::UInt128 count,
                                       bool count_negative, bool right)
{
    if (width <= 1)
        return bits;
    if (count_negative) {
        count = 0 - count;
        right = !right;
    }
    return vfold_rotate(bits, width, count % width, right);
}

/* ---- clang's __builtin_align_up, _down and is_aligned (vfold_align) ---- */

inline constexpr int VfoldAlignUp = 0, VfoldAlignDown = 1,
                     VfoldAlignIsAligned = 2;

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

} // namespace frontend

#endif
