/*
 * builtin-registry.cpp: [ext:gnu_library_builtins] the registry of the
 * compiler builtins: one row for each builtin whose call is not a call of
 * one function type with the standard conversions.  A name of the registry
 * says how its call is checked and typed (builtin_form), and whether and
 * how a constant expression evaluates it (builtin_fold); a name of the C
 * front end's builtin table (frontend/c/builtins-registry.cpp) that is not here
 * is a function of the prototype that table gives it
 * (library-builtins.cpp, compiler_builtin).  The registry is the one place
 * the names of these special cases are spelled: analysis, constant
 * evaluation and lowering look a builtin up by the row its entity holds
 * (entity::gnu_builtin_row).
 */
#include <array>
#include "../../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/c-front-end.h"
#include "frontend/cplusplus/c-builtin-fold.h"
#include "frontend/cplusplus/builtin-registry.h"

namespace cplusplus
{

#define ROW(n, f, w, k)                                                        \
    {n, BuiltinForm::f, w, BuiltinFold::k, BuiltinLowering::Node, "", ""}
/* a builtin of the C++ front end alone: its lowering, prototype and library
   function */
#define ROWL(n, f, w, k, l, p, s)                                              \
    {n, BuiltinForm::f, w, BuiltinFold::k, BuiltinLowering::l, p, s}

/* the rows, in no order: gnu_builtin_find searches them */
static const auto builtin_registry = std::to_array<const GnuBuiltin>({
    /* the atomic builtins: any name ast_builder_atomic_shape knows, found by
       gnu_builtin_find (one row stands for all) */
    ROW("__atomic_", Atomic, 0, None),
    /* a builtin of the C front end whose signature this front end has no
       types for (gnu_builtin_unsupported_row) */
    ROW("", Unsupported, 0, None),
    /* the builtins of the C front end's table that are calls of the C
       library function (library-builtins.cpp, library_function_builtin) */
    /* clang's builtins of no C front end node */
    ROWL("__builtin_verbose_trap", Signature, 0, None, Trap, "vSS", ""),
    ROWL("__builtin_assume_dereferenceable", Signature, 0, None, Discard, "vPz",
         ""),
    ROWL("__builtin_memcpy_inline", LibraryAlias, 0, None, Node, "vpPz",
         "memcpy"),
    ROWL("__builtin_char_memchr", LibraryAlias, 4, String, Node, "sSiz",
         "memchr"),
    ROWL("__builtin_launder", Launder, 0, Identity, Identity, "", ""),
    ROWL("__builtin_clear_padding", ClearPadding, 0, None, ClearPadding, "",
         ""),
    ROW("__builtin_addcb", Carry, 1, Carry),
    ROW("__builtin_addcs", Carry, 1, Carry),
    ROW("__builtin_addc", Carry, 1, Carry),
    ROW("__builtin_addcl", Carry, 1, Carry),
    ROW("__builtin_addcll", Carry, 1, Carry),
    ROW("__builtin_subcb", Carry, 2, Carry),
    ROW("__builtin_subcs", Carry, 2, Carry),
    ROW("__builtin_subc", Carry, 2, Carry),
    ROW("__builtin_subcl", Carry, 2, Carry),
    ROW("__builtin_subcll", Carry, 2, Carry),
    ROW("__builtin_complex", Complex, 0, None),
    ROW("__builtin_creal", ComplexPart, 0, None),
    ROW("__builtin_crealf", ComplexPart, 0, None),
    ROW("__builtin_creall", ComplexPart, 0, None),
    ROW("__builtin_cimag", ComplexPart, 0, None),
    ROW("__builtin_cimagf", ComplexPart, 0, None),
    ROW("__builtin_cimagl", ComplexPart, 0, None),
    ROW("__builtin_conj", ComplexConjugate, 0, None),
    ROW("__builtin_conjf", ComplexConjugate, 0, None),
    ROW("__builtin_conjl", ComplexConjugate, 0, None),
/* the builtins of clang's records the C++ front end type checks itself,
       generated (cxx-builtins.inc): the alignment builtins (a call outside
       a constant expression of a pointer is refused when lowered),
       __builtin_get_vtable_pointer, __builtin_invoke */
#define CXX_BUILTIN(name, form, which, fold, lowering)                         \
    ROWL(name, form, which, fold, lowering, "", ""),
#include "frontend/cxx-builtins.inc"
#undef CXX_BUILTIN
    ROWL("__builtin_bswapg", Bswapg, 0, Bswap, Bswap, "", ""),
/* the builtins a constant expression folds: the integer operations,
       the floating ones, the string functions; a `library` row is a call
       of the C library function (library_function_builtin) */
#define INTEGER_BUILTIN(name, id, flags, prototype, fold)                      \
    ROW(name, Signature, static_cast<uint8_t>(BuiltinIntegerOp::fold), Integer),
#include "frontend/integer-builtins.inc"
#undef INTEGER_BUILTIN
    ROW("__builtin_ffsl", Signature, 3, Integer),
    ROW("__builtin_ffsll", Signature, 3, Integer),
    ROW("__builtin_ffs", Library, 3, Integer),
    ROW("__builtin_eh_return_data_regno", Signature, 11, Integer),
    ROW("__builtin_expect", Signature, 11, Integer),
    ROW("__builtin_assume", Signature, 0, Assume),
    ROW("__builtin_expect_with_probability", Signature, 11, Integer),
    ROW("__builtin_abs", Library, 10, Integer),
    ROW("__builtin_labs", Library, 10, Integer),
    ROW("__builtin_llabs", Library, 10, Integer),
    ROW("__builtin_fabs", Library, 13, Floating),
    ROW("__builtin_fabsf", Library, 13, Floating),
    ROW("__builtin_fabsl", Library, 13, Floating),
    ROW("__builtin_copysign", Library, 14, Floating),
    ROW("__builtin_copysignf", Library, 14, Floating),
    ROW("__builtin_copysignl", Library, 14, Floating),
    ROW("__builtin_fmin", Library, 18, Floating),
    ROW("__builtin_fminf", Library, 18, Floating),
    ROW("__builtin_fminl", Library, 18, Floating),
    ROW("__builtin_fmax", Library, 19, Floating),
    ROW("__builtin_fmaxf", Library, 19, Floating),
    ROW("__builtin_fmaxl", Library, 19, Floating),
    ROW("__builtin_fminimum_num", Library, 20, Floating),
    ROW("__builtin_fminimum_numf", Library, 20, Floating),
    ROW("__builtin_fminimum_numl", Library, 20, Floating),
    ROW("__builtin_fmaximum_num", Library, 21, Floating),
    ROW("__builtin_fmaximum_numf", Library, 21, Floating),
    ROW("__builtin_fmaximum_numl", Library, 21, Floating),
    ROW("__builtin_strlen", Library, 0, String),
    ROW("__builtin_strcmp", Library, 1, String),
    ROW("__builtin_strncmp", Library, 2, String),
    ROW("__builtin_memcmp", Library, 3, String),
    ROW("__builtin_memchr", Library, 4, String),
    ROW("__builtin_wcslen", Library, 5, String),
    ROW("__builtin_wmemcmp", Library, 6, String),
    ROW("__builtin_wmemchr", Library, 7, String),
    ROW("__builtin_bcmp", Library, 3, String),
    ROW("__builtin_wcscmp", Library, 8, String),
    ROW("__builtin_wcsncmp", Library, 9, String),
    ROW("__builtin_strchr", Library, 10, String),
    ROW("__builtin_wcschr", Library, 11, String),
    ROW("__builtin_classify_type", Generic, 0, ClassifyType),
/* AArch64's spellings of integer operations: the C front end's table
       maps them to its nodes of the operation */
#define ARM_INTEGER_BUILTIN(name, operation)                                   \
    ROW(name, Signature, static_cast<uint8_t>(BuiltinIntegerOp::operation),    \
        Integer),
    ARM_INTEGER_BUILTIN("__builtin_arm_clz",
                        Clz) ARM_INTEGER_BUILTIN("__builtin_arm_clz64", Clz)
        ARM_INTEGER_BUILTIN("__builtin_arm_cls", Clrsb)
            ARM_INTEGER_BUILTIN("__builtin_arm_cls64", Clrsb)
                ARM_INTEGER_BUILTIN("__builtin_arm_rbit", Bitreverse)
                    ARM_INTEGER_BUILTIN("__builtin_arm_rbit64", Bitreverse)
#undef ARM_INTEGER_BUILTIN
                        ROW("__builtin_object_size", Signature, 0, ObjectSize),
    ROW("__builtin_dynamic_object_size", Signature, 0, ObjectSize),
    /* int __builtin_constant_p(...), and the lock-free queries */
    ROW("__builtin_constant_p", Query, 1, ConstantP),
    ROW("__atomic_always_lock_free", Query, 2, LockFree),
    ROW("__atomic_is_lock_free", Query, 3, LockFree),
    ROW("__c11_atomic_is_lock_free", Query, 4, LockFree),
    /* the va_list builtins: start, c23 start, end, copy, Microsoft's */
    ROW("__builtin_va_start", VaList, 1, None),
    ROW("__builtin_stdarg_start", VaList, 1, None),
    ROW("__builtin_c23_va_start", VaList, 2, None),
    ROW("__builtin_va_end", VaList, 3, None),
    ROW("__builtin_va_copy", VaList, 4, None),
    ROW("__builtin_ms_va_start", VaList, 5, None),
    ROW("__builtin_ms_va_end", VaList, 5, None),
    ROW("__builtin_ms_va_copy", VaList, 5, None),
    /* the overflow builtins and their typed forms */
    ROW("__builtin_add_overflow", Overflow, 1, Overflow),
    ROW("__builtin_sub_overflow", Overflow, 2, Overflow),
    ROW("__builtin_mul_overflow", Overflow, 3, Overflow),
    ROW("__builtin_sadd_overflow", Overflow, 1, Overflow),
    ROW("__builtin_saddl_overflow", Overflow, 1, Overflow),
    ROW("__builtin_saddll_overflow", Overflow, 1, Overflow),
    ROW("__builtin_uadd_overflow", Overflow, 1, Overflow),
    ROW("__builtin_uaddl_overflow", Overflow, 1, Overflow),
    ROW("__builtin_uaddll_overflow", Overflow, 1, Overflow),
    ROW("__builtin_ssub_overflow", Overflow, 2, Overflow),
    ROW("__builtin_ssubl_overflow", Overflow, 2, Overflow),
    ROW("__builtin_ssubll_overflow", Overflow, 2, Overflow),
    ROW("__builtin_usub_overflow", Overflow, 2, Overflow),
    ROW("__builtin_usubl_overflow", Overflow, 2, Overflow),
    ROW("__builtin_usubll_overflow", Overflow, 2, Overflow),
    ROW("__builtin_smul_overflow", Overflow, 3, Overflow),
    ROW("__builtin_smull_overflow", Overflow, 3, Overflow),
    ROW("__builtin_smulll_overflow", Overflow, 3, Overflow),
    ROW("__builtin_umul_overflow", Overflow, 3, Overflow),
    ROW("__builtin_umull_overflow", Overflow, 3, Overflow),
    ROW("__builtin_umulll_overflow", Overflow, 3, Overflow),
    /* the type-generic bit counts: popcountg, clzg, ctzg */
    ROW("__builtin_popcountg", BitCount, 1, BitCount),
    ROW("__builtin_clzg", BitCount, 2, BitCount),
    ROW("__builtin_ctzg", BitCount, 3, BitCount),
    /* C23's <stdbit.h> counts, as the C front end's table spells them: the
       result is the table's unsigned int, a zero value has no fallback */
    ROW("__builtin_stdc_count_ones", BitCount, 4, BitCount),
    ROW("__builtin_stdc_trailing_zeros", BitCount, 5, BitCount),
/* C23's <stdbit.h> functions and __builtin_bitreverseg, generated from
       clang's records (stdc-builtins.inc), one rule for the family: the
       rotations are the C front end's nodes, the others are lowered through
       its bit counts; the counts are the rows above */
#define STDC_NODE(name, op, id, flags, signature)                              \
    ROWL(name, StdcBits, static_cast<uint8_t>(BuiltinStdcOp::op), StdcBits,    \
         Node, "", ""),
#define STDC_BODY(name, op, flags, signature)
#define STDC_OP(name, op)                                                      \
    ROWL(name, StdcBits, static_cast<uint8_t>(BuiltinStdcOp::op), StdcBits,    \
         StdcBits, "", ""),
#include "frontend/stdc-builtins.inc"
#undef STDC_NODE
#undef STDC_BODY
#undef STDC_OP
    /* the type-generic classifications and comparisons of <math.h> (C17
       7.12.3, 7.12.14): the arguments as they are, unpromoted */
    ROW("__builtin_fpclassify", Generic, 6, Floating),
    ROW("__builtin_isfinite", Generic, 2, Floating),
    ROW("__builtin_isgreater", Generic, 7, Floating),
    ROW("__builtin_isgreaterequal", Generic, 8, Floating),
    ROW("__builtin_isinf", Generic, 1, Floating),
    ROW("__builtin_isinf_sign", Generic, 5, Floating),
    ROW("__builtin_isless", Generic, 9, Floating),
    ROW("__builtin_islessequal", Generic, 10, Floating),
    ROW("__builtin_islessgreater", Generic, 11, Floating),
    ROW("__builtin_isnan", Generic, 0, Floating),
    ROW("__builtin_isnormal", Generic, 3, Floating),
    ROW("__builtin_issignaling", Generic, 0, FloatingConstant),
    ROW("__builtin_isunordered", Generic, 12, Floating),
    ROW("__builtin_iszero", Generic, 15, Floating),
    ROW("__builtin_issubnormal", Generic, 16, Floating),
    ROW("__builtin_isfpclass", Generic, 17, Floating),
    ROW("__builtin_signbit", Generic, 4, Floating),
    /* the floating constants: infinity and quiet or signalling NaNs */
    ROW("__builtin_huge_val", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_huge_valf", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_huge_vall", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_inf", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_inff", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_infl", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_nan", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_nanf", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_nanl", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_nans", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_nansf", FloatingConstant, 0, FloatingConstant),
    ROW("__builtin_nansl", FloatingConstant, 0, FloatingConstant),
});

#undef ROW
#undef ROWL

Optional<const GnuBuiltin &> gnu_builtin_find(const char *spelling,
                                              size_t length, uint16_t &row)
{
    const size_t count = std::size(builtin_registry);
    /* (row 0 is the atomic builtins' own) */
    int written = 0, shape = 0;
    for (size_t i = 2; i < count; i++) {
        const GnuBuiltin &b = builtin_registry[i];
        if (strlen(b.name) == length && !memcmp(b.name, spelling, length)) {
            row = static_cast<uint16_t>(i + 1);
            return b;
        }
    }
    if (cc::ast_builder_atomic_shape(spelling, length, &written, &shape)) {
        row = 1;
        return builtin_registry[0];
    }
    return none_value;
}

const GnuBuiltin &gnu_builtin_at(uint16_t row)
{
    return builtin_registry[row - 1];
}

bool gnu_builtin_folds(const GnuBuiltin &b)
{
    return vfold_in_language(vfold_find(b.name, strlen(b.name)), 1);
}

bool gnu_builtin_untyped(uint16_t row)
{
    switch (gnu_builtin_at(row).form) {
    case BuiltinForm::Query:
    case BuiltinForm::VaList:
    case BuiltinForm::Overflow:
    case BuiltinForm::Atomic:
    case BuiltinForm::Complex:
    case BuiltinForm::Launder:
    case BuiltinForm::ClearPadding:
    case BuiltinForm::Bswapg:
    case BuiltinForm::Align:
    case BuiltinForm::VtablePointer:
    case BuiltinForm::WithinLifetime:
    case BuiltinForm::StdcBits:
    case BuiltinForm::Invoke:
    case BuiltinForm::Unsupported:
        return true;
    default:
        return false;
    }
}

} // namespace cplusplus
