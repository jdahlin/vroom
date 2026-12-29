/*
 * big-integers.h: [ext:clang_bit_int] a _BitInt wider than 128 bits to VIR:
 * an object of 64-bit words, the least significant first, the bits above
 * its width the sign's or zeros.  An expression's value is the object's
 * address, as an __int128's is (wide.cpp).  Each operation goes through the
 * words where they lie: unrolled for a few of them, else as a loop.
 */
#pragma once

#include "lowering.h"

namespace cplusplus::sema2
{

/* a pass over the words of objects of `count` of them: for (WordLoop i(b, n);
   i.next();) with i.at(x) the address of x's word */
class WordLoop
{
  public:
    using Value = codegen::gen::Value;

    enum class Order : uint8_t { Up, Down };

    WordLoop(codegen::gen::FunctionBuilder &b, uint32_t count,
             Order order = Order::Up);
    /* the words that are left from `outer`'s on */
    WordLoop(codegen::gen::FunctionBuilder &b, const WordLoop &outer);
    bool next();
    Value at(Value object, int64_t further = 0);
    /* the word's number, an i64 */
    Value index();

  private:
    void begin();

    codegen::gen::FunctionBuilder &b;
    uint32_t count = 0;
    Order order = Order::Up;
    /* the outer loop's word, which many less are gone through */
    Value first;
    /* the pass where the loop is unrolled, else its number's slot */
    bool unrolled = false;
    bool begun = false;
    uint32_t pass = 0;
    Value slot;
    Value running;
    codegen::gen::Label head;
};

class BigIntegerLowering
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;
    using FunctionBuilder = codegen::gen::FunctionBuilder;

    BigIntegerLowering(Lowering &lowering, FunctionBuilder &b)
        : lowering(lowering), b(b)
    {
    }
    /* the prvalue `e` of a wide type made at `at`; false: one any object is
       made by */
    bool initialize(Expression e, Value at);
    void store_constant(Value at, ConstantValue value, Type type);
    /* the bits above the width of the object at `at` */
    void extend(Type type, Value at);
    /* the value of `type` at `from` as a scalar, or as the object of the
       type `to`; one of the two is wide */
    Value to_scalar(Value from, Type type, Scalar to);
    void convert(Value out, Type to, Value from, Type type);
    void from_scalar(Value out, Type to, Value value, Scalar from);
    Value compare(codegen::gen::Compare c, Value x, Value y, Type operands);
    /* x op y; a shift's `y` is its count, an i64 */
    void operation(BinaryOperator op, Type type, Value out, Value x, Value y);
    /* the object's words, of which either may be volatile */
    void copy(Type type, Value to, Value from, bool to_volatile,
              bool from_volatile);
    /* a call of a builtin with an operand, or a result, of a wide type */
    static bool is_builtin(const Lowering &lowering, Expression call);
    Value builtin(Expression call, Optional<Value> into);
    /* an elementwise builtin's value, made at `at`; false: it is not
       lowered */
    bool elementwise(Expression e, Value at);

  private:
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;
    /* an integer in memory */
    struct Words {
        Value at;
        uint32_t count = 0;
        bool is_signed = false;
    };

    Value word(uint64_t value)
    {
        return b.integer(vir::Type::I64, static_cast<int64_t>(value));
    }
    Value apply(Binary op, Value x, Value y)
    {
        return b.binary(op, x, y, false, false);
    }
    /* x c y of words without a sign, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y)
    {
        return b.convert(b.compare(c, x, y, false), Scalar::U32, Scalar::U64);
    }
    Value nonzero(Value x)
    {
        return test(Compare::Ne, x, word(0));
    }
    Value load(Value at, bool is_volatile = false);
    void store(Value at, Value value, bool is_volatile = false);
    Value cell(uint64_t initial);
    Value words(uint32_t count)
    {
        return b.slot(uint64_t{count} * 8, 8);
    }
    /* all ones where the number is negative */
    Value sign_of(Words x);
    Words of(Value at, Type type) const;
    /* the integer a value of `type` is, in words of its own */
    Words number(Value value, Type type);

    void widen(Value out, uint32_t count, Words x);
    /* out = x + y or x - y; the carry or the borrow */
    Value sum(Value out, Value x, Value y, uint32_t count, bool subtracts);
    /* out = x, negated where `mask` is all ones */
    void negate_where(Value out, Value x, Value mask, uint32_t count);
    void bitwise(Binary op, Value out, Value x, Value y, uint32_t count);
    void complement(Value out, Value x, uint32_t count);
    void multiply(Value out, Value x, Value y, uint32_t count);
    void divide(Value out, Words x, Words y, bool remainder);
    /* by `by`, an i64: 64 * count or more leaves the sign alone */
    void shift(Value out, Words x, Value by, bool left);
    Value differs(Value x, Value y, uint32_t count);
    Value below(Words x, Words y);
    Value any(Value x, uint32_t count);

    /* ---- floating-point values ---- */
    /* 2**exponent, negative where `sign` is 1, as a value of `kind` or of
       the scalar `to`; no more than the type's greatest power */
    Value scaled(Value value, Scalar to, Value exponent, Value sign);
    void scale_object(Value at, WideKind kind, Value exponent, Value sign);
    /* the 128 bits, rounded to odd, from the first one of x's magnitude on;
       its exponent and sign */
    struct Leading {
        Value object;
        Value exponent;
        Value sign;
    };
    Leading leading_bits(Words x);
    void from_floating(Words out, Value mantissa, Value shift, Value sign);
    void from_double(Words out, Value value);

    /* ---- builtins ---- */
    Value population(Value x, uint32_t count);
    /* the zeros above the highest one or below the lowest; 64 * count */
    Value leading_zeros(Value x, uint32_t count);
    Value trailing_zeros(Value x, uint32_t count);
    /* the word of one bit `n`, below 64 * count, where `present` is 1 */
    void one_bit(Value out, Value n, Value present, uint32_t count);
    void reversed(Value out, Value x, uint32_t count, uint32_t width,
                  bool bits);
    void rotated(Value out, Words x, uint32_t width, Words by, bool left);
    Value residue(Words x, uint32_t modulus);
    Value overflows(BuiltinId id, Words x, Words y, Type result, Value at);
    void binary(Expression e, Value at);
    bool conversion(Expression e, Value at);

    Lowering &lowering;
    FunctionBuilder &b;
};

} // namespace cplusplus::sema2
