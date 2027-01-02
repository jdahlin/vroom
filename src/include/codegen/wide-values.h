/*
 * wide-values.h: the values VIR has no scalar of, which the front ends hold as objects: __int128 and a
 * _BitInt of its size (two words), x87's 80 bits, binary128 (SPEC-vir.md 7.6), _Float16 and __bf16.  An
 * operand is the address of an object, a result made in the one at `out`.  VIR's x87 instructions compute
 * x87's; compiler-rt's (libgcc's) functions binary128's, an __int128's division and the conversions; a half
 * is computed with in float and rounded once (gen/wide-values.cpp).
 */
#ifndef VCC_CODEGEN_WIDE_VALUES_H
#define VCC_CODEGEN_WIDE_VALUES_H

/* (read before gen.h imports vir, which has it too) */
#include "common/span.h"

#include "codegen/builtin-code.h"
#include "codegen/gen.h"

namespace codegen::gen
{

enum class WideKind : uint8_t {
    None,
    Signed128,
    Unsigned128,
    X87,
    Binary128,
    Half,
    Bfloat,
    /* [ext:clang_bit_int]: a _BitInt of 65 to 128 bits */
    SignedBits,
    UnsignedBits,
    /* ... of more, as many words as its type has: the front end's own */
    Big,
};
constexpr bool is_int128(WideKind kind)
{
    return kind == WideKind::Signed128 || kind == WideKind::Unsigned128 ||
           kind == WideKind::SignedBits || kind == WideKind::UnsignedBits;
}
constexpr bool is_signed_wide(WideKind kind)
{
    return kind == WideKind::Signed128 || kind == WideKind::SignedBits;
}
constexpr bool is_big(WideKind kind)
{
    return kind == WideKind::Big;
}
/* x87's or binary128 */
constexpr bool is_extended(WideKind kind)
{
    return kind == WideKind::X87 || kind == WideKind::Binary128;
}
constexpr bool is_half(WideKind kind)
{
    return kind == WideKind::Half || kind == WideKind::Bfloat;
}
/* the size, and the alignment, of the object (none of a Big one) */
constexpr uint32_t wide_bytes(WideKind kind)
{
    if (is_half(kind))
        return 2;
    return 16;
}

/* an argument or a result of the kind */
Passing wide_passing(const PassingRules &rules, WideKind kind, bool result);

/* an argument of a run-time helper: the object of `kind` at `value`, or the
   scalar */
struct WideOperand {
    WideKind kind = WideKind::None;
    Value value;
    Scalar scalar = Scalar::I64;
};
using WideOperands = common::VspanRange<const WideOperand>;

class WideValues
{
  public:
    WideValues(FunctionBuilder &builder, const PassingRules &passing_rules)
        : b(builder), rules(passing_rules)
    {
    }

    /* ---- objects ---- */
    Passing passing(WideKind kind, bool result) const
    {
        return wide_passing(rules, kind, result);
    }
    Value word(Value at, uint32_t i, bool is_volatile);
    void store(Value at, Value low, Value high, bool is_volatile);
    Value half_bits(Value at, bool is_volatile);
    void store_half_bits(Value at, Value bits, bool is_volatile);
    /* a bit-field of an integer of several words: its value in `words` of
       them at `out`, and the object at `from` stored in it */
    void load_bit_field(Value out, uint32_t words, Value at, BitSpan bits,
                        bool is_volatile);
    void store_bit_field(Value at, BitSpan bits, Value from, bool is_volatile);

    /* ---- calls ---- */
    /* `shape` has the result, which is the object of kind `result` at
       `out`, a scalar or none */
    Value helper_call(Value callee, WideOperands given, Signature &shape,
                      std::optional<Scalar> scalar,
                      std::optional<WideKind> result, std::optional<Value> out);
    Value call(Runtime helper, WideOperands given, Scalar scalar);
    void call_into(Runtime helper, WideOperands given, Value out,
                   WideKind kind);

    /* ---- conversions ---- */
    void from_scalar(Value value, Scalar from, Value at, WideKind to);
    Value to_scalar(Value from, WideKind kind, Scalar to);
    void convert(Value out, WideKind to, Value x, WideKind from);
    Value half_to_float(Value at, WideKind kind, Scalar to);
    void half_from_float(Value out, WideKind kind, Value value, Scalar from);
    void half_from_integer(Value out, WideKind kind, Value value, Scalar from);

    /* ---- operators ---- */
    /* of integers, but for the shifts */
    void operate(Binary op, bool is_signed, Value out, Value x, Value y,
                 WideKind kind);
    void shift(Value out, bool left, bool is_signed, Value x, Value count);
    void float_arithmetic(Binary op, WideKind kind, Value out, Value x,
                          Value y);
    /* of any kind but Big */
    void negate(Value out, Value x, WideKind kind);
    /* by the processor's own instruction; false: it has none for the kind */
    bool square_root(Value out, Value x, WideKind kind);
    void complement(Value out, Value x);
    /* of any kind but Big (a NaN is unordered: only != holds) */
    Value compare(Compare c, Value x, Value y, WideKind kind);
    /* the class of a number, the one bit of __builtin_isfpclass's mask */
    Value float_class(Value x, WideKind kind);
    /* as BuiltinCode's of a float, each an int */
    Value classification(NumberClass which, Value x, WideKind kind,
                         uint32_t classes = 0);
    Value classify(const std::array<Value, 5> &answers, Value x, WideKind kind);
    Value less_or_greater(Value x, Value y, WideKind kind);
    Value unordered(Value x, Value y, WideKind kind);
    void copy_sign(Value out, Value x, std::optional<Value> sign,
                   WideKind kind);

  private:
    Value x87_power_of_two(uint32_t bits);
    void float_from_scalar(Value value, Scalar from, Value at, WideKind to);
    Value float_to_scalar(Value from, WideKind kind, Scalar to);
    Value float_truth(Value x, WideKind kind);
    void float_negate(Value out, Value x, WideKind kind);
    void float_convert(Value out, WideKind to, Value x, WideKind from);
    Value float_compare(Compare c, Value x, Value y, WideKind kind);
    void half_convert(Value out, WideKind to, Value x, WideKind from);
    Value half_compare(Compare c, Value x, Value y, WideKind kind);
    Value half_truth(Value x);

    FunctionBuilder &b;
    PassingRules rules;
};

} // namespace codegen::gen

#endif
