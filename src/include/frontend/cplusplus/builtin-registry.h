#ifndef VCC_FRONTEND_CPLUSPLUS_BUILTIN_REGISTRY_H
#define VCC_FRONTEND_CPLUSPLUS_BUILTIN_REGISTRY_H
/*
 * builtin-registry.h: [ext:gnu_library_builtins] the registry of the
 * compiler builtins (frontend/cplusplus/parser/ext/gnu/builtin-registry.cpp).
 */
#include <stddef.h>
#include <stdint.h>

#include "frontend/cplusplus/c-builtin-fold.h"

namespace cplusplus
{

/* how a call of a builtin is checked and typed */
enum class BuiltinForm : uint8_t {
    /* the prototype the C front end's builtin table gives: one function type,
       the standard conversions ([expr.call]) */
    Signature,
    /* type-generic (<math.h>'s classifications): the arguments as they
       are, unpromoted; the result by the table's signature */
    Generic,
    FloatingConstant,
    /* __builtin_constant_p and the lock-free queries */
    Query,
    VaList,
    Overflow,
    Atomic,
    BitCount,
    /* a builtin the C front end has its own node for that is a call of the
       C library function here, as clang's: __builtin_strlen */
    Library,
    /* a function of the prototype in `proto` that is a call of the C
       library function `symbol`: __builtin_char_memchr */
    LibraryAlias,
    /* T *__builtin_launder(T *) */
    Launder,
    /* void __builtin_clear_padding(T *) */
    ClearPadding,
    /* T __builtin_bswapg(T), T an integer type of a multiple of 8 bits */
    Bswapg,
    /* T __builtin_align_up(T, alignment) and __builtin_align_down (which 0,
       1), bool __builtin_is_aligned(T, alignment) (2), T an integer or
       pointer type */
    align,
    /* const void *__builtin_get_vtable_pointer(T *), T a polymorphic class */
    vtable_pointer,
    /* bool __builtin_is_within_lifetime(T *), a constant evaluation only:
       unsupported (a pointer value does not say which subobject it designates) */
    within_lifetime,
    /* C23's <stdbit.h> functions and __builtin_bitreverseg, type-generic over
       the integer types (builtin_stdc_op): the result by the operation */
    StdcBits,
    /* __builtin_addc (x, y, carry_in, &carry_out) and the subtraction and the
       typed forms: the C table's signature with the carry out a pointer to
       the type */
    Carry,
    /* _Complex T __builtin_complex (T, T) */
    Complex,
    /* __builtin_creal, __builtin_cimag: the real or imaginary part of a
       complex number; __builtin_conj: its conjugate */
    complex_part,
    ComplexConjugate,
    /* __builtin_invoke (f, args...): analysed as the call it stands for */
    invoke,
    /* a builtin of the C front end whose signature has parameters this
       front end has no types for yet: declared, a call is refused naming it */
    unsupported,
};

/* how a constant expression evaluates a call, where it may (the row's
   `which` says which operation of the group) */
enum class BuiltinFold : uint8_t {
    none,
    ConstantP,
    LockFree,
    Overflow,
    /* __builtin_addc and __builtin_subc (which 1 and 2) of each width */
    Carry,
    BitCount,
    /* the integer builtins (builtin_integer_op) */
    Integer,
    /* the classifications, comparisons and sign operations of floating
       values (builtin_float_op) */
    Floating,
    /* the string and memory functions on arrays of constants
       (builtin_string_op) */
    String,
    /* __builtin_object_size and __builtin_dynamic_object_size of a pointer
       into an array of constants */
    ObjectSize,
    /* __builtin_classify_type: the class number of the argument's type,
       which is not evaluated */
    ClassifyType,
    FloatingConstant,
    /* the first argument's value */
    Identity,
    Bswap,
    /* the stdc_bits family (builtin_stdc_op) */
    StdcBits,
    /* __builtin_align_up, _down, is_aligned of an integer (which as the
       align form) */
    align,
    /* __builtin_assume: a void constant expression */
    Assume,
};

/* the operations of the stdc_bits form, [stdbit.h.syn] (C23 7.18): the
   shared fold's (frontend/builtin-fold.h, vfold_stdc) */
enum class BuiltinStdcOp : uint8_t {
    leading_zeros = VfoldStdcLeadingZeros,
    leading_ones = VfoldStdcLeadingOnes,
    trailing_ones = VfoldStdcTrailingOnes,
    first_leading_zero = VfoldStdcFirstLeadingZero,
    first_leading_one = VfoldStdcFirstLeadingOne,
    first_trailing_zero = VfoldStdcFirstTrailingZero,
    first_trailing_one = VfoldStdcFirstTrailingOne,
    count_zeros = VfoldStdcCountZeros,
    bit_width = VfoldStdcBitWidth,
    has_single_bit = VfoldStdcHasSingleBit,
    bit_ceil = VfoldStdcBitCeil,
    bit_floor = VfoldStdcBitFloor,
    rotate_left = VfoldStdcRotateLeftBy,
    rotate_right = VfoldStdcRotateRightBy,
    bitreverse = VfoldStdcBitreverse,
};

enum class BuiltinIntegerOp : uint8_t {
    clz,
    ctz,
    popcount,
    Ffs,
    parity,
    clrsb,
    bswap,
    bitreverse,
    rotate_left,
    rotate_right,
    Absolute,
    Expect,
};

enum class BuiltinFloatOp : uint8_t {
    isnan,
    isinf,
    isfinite,
    isnormal,
    signbit,
    IsinfSign,
    fpclassify,
    isgreater,
    isgreaterequal,
    isless,
    islessequal,
    islessgreater,
    isunordered,
    Fabs,
    Copysign,
    iszero,
    issubnormal,
    Isfpclass,
};

enum class BuiltinStringOp : uint8_t {
    strlen,
    Strcmp,
    Strncmp,
    Memcmp,
    memchr,
    Wcslen,
    Wmemcmp,
    wmemchr,
};

/* what lowering makes of a call, where it is not the C front end's builtin
   node of the same name */
enum class BuiltinLowering : uint8_t {
    node,
    /* the call is its argument */
    Identity,
    /* the arguments evaluated for their effects, no value */
    Discard,
    /* __builtin_trap's node */
    Trap,
    /* the C front end's byte swap of the argument's width */
    Bswap,
    /* zero the padding bytes of the pointee object */
    ClearPadding,
    /* a call that analysis and constant evaluation know and lowering does
       not: refused with the reason */
    refuse,
    /* C23's <stdbit.h> counts and bit_floor/bit_ceil, bitreverseg: through
       the C front end's clzg, ctzg, popcountg and bitreverseN */
    StdcBits,
    /* __builtin_align_up, _down, is_aligned of an integer by a constant
       alignment, as arithmetic */
    align,
    /* the object's virtual table pointer: the pointer stored at its start */
    vtable_pointer,
};

struct GnuBuiltin {
    const char *name;
    BuiltinForm form;
    /* the form's own number (the query, the va_list builtin, the bit count) */
    uint8_t which;
    BuiltinFold fold;
    BuiltinLowering lower;
    /* the prototype in the letters of the C front end's builtin table where
       it is not the table's, and the library function a library_alias calls */
    const char *proto;
    const char *symbol;
};

/* the row of the builtins of form `unsupported` (they share it) */
constexpr uint16_t gnu_builtin_unsupported_row = 2;

/* the row of the builtin spelled so (rows count from 1, in row), or null */
const GnuBuiltin *gnu_builtin_find(const char *spelling, size_t length,
                                   uint16_t *row);
const GnuBuiltin &gnu_builtin_at(uint16_t row);
/* whether a constant expression evaluates the builtin: the fold table's
   row (frontend/builtin-fold.h) for the C++ language says so; a registry row
   names how, the table says whether, and the same table answers
   __has_constexpr_builtin */
bool gnu_builtin_folds(const GnuBuiltin &b);
/* whether a call of the builtin of the row is typed by its arguments, not
   by one function type (the form is not `signature`, `generic` or
   `floating_constant`) */
bool gnu_builtin_untyped(uint16_t row);

} // namespace cplusplus

#endif
