/* The builtins a constant expression folds, besides integer-builtins.inc's
 * (which every front end folds): BUILTIN_FOLD (spelling, operation,
 * languages).  See builtin-fold.h for how it is read.
 *
 * operation   the vfold_op the spelling is an instance of
 * languages   VFOLD_C, VFOLD_CXX or VFOLD_BOTH: where it folds.  A bit is
 *             set when that front end evaluates the builtin, and clear
 *             when it does not (yet): a spelling not listed folds nowhere,
 *             and __has_constexpr_builtin says so.
 *
 * A name where clang's answer differs is the exception that is stated
 * with it.
 */

/* the integer operations on more spellings than integer-builtins.inc has */
BUILTIN_FOLD("__builtin_ffs", Ffs, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_ffsl", Ffs, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_ffsll", Ffs, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_abs", Absolute, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_labs", Absolute, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_llabs", Absolute, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_eh_return_data_regno", Expect, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_expect", Expect, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_expect_with_probability", Expect, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_bswapg", BswapGeneric, VFOLD_CXX)
BUILTIN_FOLD("__builtin_launder", Identity, VFOLD_CXX)
BUILTIN_FOLD("__builtin_align_up", Align, VFOLD_CXX)
BUILTIN_FOLD("__builtin_align_down", Align, VFOLD_CXX)
BUILTIN_FOLD("__builtin_is_aligned", Align, VFOLD_CXX)

/* no value: the C front end has no constant expression it could be part of,
   which clang's __has_constexpr_builtin does not tell apart */
BUILTIN_FOLD("__builtin_assume", Assume, VFOLD_CXX)

/* the type-generic counts */
BUILTIN_FOLD("__builtin_clzg", ClzGeneric, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_ctzg", CtzGeneric, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_popcountg", PopcountGeneric, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_stdc_count_ones", StdcCountOnes, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_stdc_trailing_zeros", StdcTrailingZeros, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_stdc_rotate_left", StdcRotateLeft, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_stdc_rotate_right", StdcRotateRight, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_stdc_leading_zeros", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_leading_ones", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_trailing_ones", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_first_leading_zero", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_first_leading_one", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_first_trailing_zero", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_first_trailing_one", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_count_zeros", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_bit_width", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_has_single_bit", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_bit_ceil", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_stdc_bit_floor", StdcBits, VFOLD_CXX)
BUILTIN_FOLD("__builtin_bitreverseg", StdcBits, VFOLD_CXX)

/* AArch64's spellings of integer operations (target-builtins.inc maps them
   to the C front end's nodes of the same operation) */
BUILTIN_FOLD("__builtin_arm_clz", Clz, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_arm_clz64", Clz, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_arm_cls", Clrsb, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_arm_cls64", Clrsb, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_arm_rbit", Bitreverse, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_arm_rbit64", Bitreverse, VFOLD_BOTH)

/* queries */
BUILTIN_FOLD("__builtin_constant_p", ConstantP, VFOLD_BOTH)
BUILTIN_FOLD("__atomic_always_lock_free", LockFree, VFOLD_BOTH)
BUILTIN_FOLD("__atomic_is_lock_free", LockFree, VFOLD_BOTH)
BUILTIN_FOLD("__c11_atomic_is_lock_free", LockFree, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_classify_type", ClassifyType, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_object_size", ObjectSize, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_dynamic_object_size", ObjectSize, VFOLD_BOTH)

/* floating values: the sign operations, the constants, the classes and
   the comparisons of <math.h>; infl and nanl fold as an operand. */
BUILTIN_FOLD("__builtin_fabs", Fabs, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_fabsf", Fabs, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_fabsl", Fabs, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_copysign", Copysign, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_copysignf", Copysign, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_copysignl", Copysign, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_fmin", Fmin, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fminf", Fmin, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fminl", Fmin, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fmax", Fmax, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fmaxf", Fmax, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fmaxl", Fmax, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fminimum_num", FminimumNum, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fminimum_numf", FminimumNum, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fminimum_numl", FminimumNum, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fmaximum_num", FmaximumNum, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fmaximum_numf", FmaximumNum, VFOLD_CXX)
BUILTIN_FOLD("__builtin_fmaximum_numl", FmaximumNum, VFOLD_CXX)
BUILTIN_FOLD("__builtin_huge_val", HugeVal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_huge_valf", HugeVal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_huge_vall", HugeVal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_inf", HugeVal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_inff", HugeVal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_infl", HugeVal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_nan", Nan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_nanf", Nan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_nanl", Nan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_nans", Nan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_nansf", Nan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_nansl", Nan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isnan", Isnan, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isinf", Isinf, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isinf_sign", IsinfSign, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isfinite", Isfinite, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isnormal", Isnormal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_signbit", Signbit, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_signbitf", Signbit, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_signbitl", Signbit, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_fpclassify", Fpclassify, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isfpclass", Isfpclass, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_iszero", Iszero, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_issubnormal", Issubnormal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_issignaling", Issignaling, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isgreater", Isgreater, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isgreaterequal", Isgreaterequal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isless", Isless, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_islessequal", Islessequal, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_islessgreater", Islessgreater, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_isunordered", Isunordered, VFOLD_BOTH)
/* AArch64's scalar half-precision add and subtract fold as the + and - they
   lower to; the C++ front end does not yet (a _Float16 operation) */
BUILTIN_FOLD("__builtin_neon_vaddh_f16", Fp16Arithmetic, VFOLD_C)
BUILTIN_FOLD("__builtin_neon_vsubh_f16", Fp16Arithmetic, VFOLD_C)

/* the string and memory functions on arrays of constants */
BUILTIN_FOLD("__builtin_strlen", Strlen, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_strcmp", Strcmp, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_strncmp", Strncmp, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_memcmp", Memcmp, VFOLD_BOTH)
BUILTIN_FOLD("__builtin_memchr", Memchr, VFOLD_CXX)
BUILTIN_FOLD("__builtin_char_memchr", Memchr, VFOLD_CXX)
BUILTIN_FOLD("__builtin_wcslen", Wcslen, VFOLD_CXX)
BUILTIN_FOLD("__builtin_wmemcmp", Wmemcmp, VFOLD_CXX)
BUILTIN_FOLD("__builtin_wmemchr", Wmemchr, VFOLD_CXX)
BUILTIN_FOLD("__builtin_bcmp", Memcmp, VFOLD_CXX)
BUILTIN_FOLD("__builtin_wcscmp", Wcscmp, VFOLD_CXX)
BUILTIN_FOLD("__builtin_wcsncmp", Wcsncmp, VFOLD_CXX)
BUILTIN_FOLD("__builtin_strchr", Strchr, VFOLD_CXX)
BUILTIN_FOLD("__builtin_wcschr", Wcschr, VFOLD_CXX)

/* the overflow checks (they write the object the third argument points to) */
BUILTIN_FOLD("__builtin_add_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_sub_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_mul_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_sadd_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_saddl_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_saddll_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_uadd_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_uaddl_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_uaddll_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_ssub_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_ssubl_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_ssubll_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_usub_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_usubl_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_usubll_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_smul_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_smull_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_smulll_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_umul_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_umull_overflow", Overflow, VFOLD_CXX)
BUILTIN_FOLD("__builtin_umulll_overflow", Overflow, VFOLD_CXX)

/* clang's add and subtract with carry (they write the object the last
   argument points to) */
BUILTIN_FOLD("__builtin_addcb", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_addcs", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_addc", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_addcl", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_addcll", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_subcb", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_subcs", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_subc", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_subcl", AddCarry, VFOLD_CXX)
BUILTIN_FOLD("__builtin_subcll", AddCarry, VFOLD_CXX)

/* x86's add with carry writes through its last argument: no front end
   evaluates it (clang says it does) */
BUILTIN_FOLD("__builtin_ia32_addcarryx_u64", AddCarry, VFOLD_NEITHER)
