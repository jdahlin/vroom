/*
 * big-integers.h: [ext:clang_bit_int] a _BitInt wider than 128 bits, for every front end: an object of 64-bit words,
 * the least significant first, the bits above its width the sign's or zeros.  Each operation goes through the words
 * where they lie: unrolled for a few of them, else as a loop (gen/big-integers.cpp).
 */
#ifndef VCC_CODEGEN_BIG_INTEGERS_H
#define VCC_CODEGEN_BIG_INTEGERS_H

#include "common/big-integer.h"
#include "codegen/builtin-code.h"
#include "codegen/wide-values.h"

namespace codegen::gen
{

/* a pass over the words of objects of `count` of them: for (WordLoop i(b, n);
   i.next();) with i.at(x) the address of x's word */
class WordLoop
{
  public:
    enum class Order : uint8_t { Up, Down };

    WordLoop(FunctionBuilder &b, uint32_t count, Order order = Order::Up);
    /* the words that are left from `outer`'s on */
    WordLoop(FunctionBuilder &b, const WordLoop &outer);
    bool next();
    Value at(Value object, int64_t further = 0);
    /* the word's number, an i64 */
    Value index();

  private:
    void begin();

    FunctionBuilder &b;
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
    Label head;
};

/* an integer in memory */
struct Words {
    Value at;
    uint32_t count = 0;
    bool is_signed = false;
};

class BigIntegers
{
  public:
    BigIntegers(FunctionBuilder &builder, const PassingRules &rules)
        : b(builder), wide(builder, rules), code(builder, rules.target)
    {
    }

    /* ---- objects ---- */
    Value load(Value at, bool is_volatile = false);
    void store(Value at, Value value, bool is_volatile = false);
    /* an object of one word, and of some */
    Value cell(uint64_t initial);
    Value words(uint32_t count)
    {
        return b.slot(uint64_t{count} * 8, 8);
    }
    Value word(uint64_t value)
    {
        return b.integer(vir::Type::I64, static_cast<int64_t>(value));
    }
    Value apply(Binary op, Value x, Value y)
    {
        return b.binary(op, x, y, false, false);
    }
    /* a scalar's integer in a word of its own */
    Words number(Value value, Scalar scalar);
    void store_constant(Value at, const common::BigInteger &number,
                        uint32_t count);
    /* the bits above the width */
    void extend(Words x, uint32_t width);
    /* either may be volatile */
    void copy(Value to, Words from, bool to_volatile, bool from_volatile);
    /* x in `count` words [conv.integral]/3 */
    void widen(Value out, uint32_t count, Words x);

    /* ---- conversions ---- */
    Value to_scalar(Words x, Scalar to);
    void from_scalar(Words made, Value value, Scalar from);
    /* of a floating-point type that VIR has no scalar of */
    void to_floating(Value out, WideKind kind, Words x);
    void from_floating(Words made, Value from, WideKind given);

    /* ---- operators ---- */
    /* of two of as many words */
    Value compare(Compare c, Words x, Words y);
    /* x op y; a shift's `y` is its count, an i64 */
    void operation(Binary op, Value out, Words x, Value y);
    /* out = x, negated where `mask` is all ones */
    void negate_where(Value out, Value x, Value mask, uint32_t count);
    void complement(Value out, Value x, uint32_t count);
    /* out = x + y or x - y; the carry or the borrow */
    Value sum(Value out, Value x, Value y, uint32_t count, bool subtracts);
    void bitwise(Binary op, Value out, Value x, Value y, uint32_t count);
    /* all ones where the number is negative */
    Value sign_of(Words x);
    /* x < y; x has a bit: an i64 0 or 1 */
    Value below(Words x, Words y);
    Value any(Value x, uint32_t count);

    /* ---- builtins ---- */
    Value population(Value x, uint32_t count);
    /* the zeros above the highest one or below the lowest; 64 * count */
    Value leading_zeros(Value x, uint32_t count);
    Value trailing_zeros(Value x, uint32_t count);
    void reversed(Value out, Value x, uint32_t count, uint32_t width,
                  bool bits);
    void rotated(Value out, Words x, uint32_t width, Words by, bool left);
    /* x + y, x - y or x * y in infinite precision, of more than `least`
       words */
    struct Exact {
        Value at;
        Value spare;
        uint32_t count = 0;
    };
    Exact exact(Binary op, Words x, Words y, uint32_t least);
    /* whether what was stored of it is another number, a Bool */
    Value exceeds(const Exact &exact, Words stored);

  private:
    /* x c y of words without a sign, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y)
    {
        return b.convert(b.compare(c, x, y, false), Scalar::U32, Scalar::U64);
    }
    Value nonzero(Value x)
    {
        return test(Compare::Ne, x, word(0));
    }
    void multiply(Value out, Value x, Value y, uint32_t count);
    void divide(Value out, Words x, Words y, bool remainder);
    /* by `by`, an i64: 64 * count or more leaves the sign alone */
    void shift(Value out, Words x, Value by, bool left);
    Value differs(Value x, Value y, uint32_t count);
    Value residue(Words x, uint32_t modulus);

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
    void scaled_mantissa(Words out, Value mantissa, Value shift, Value sign);
    void from_double(Words out, Value value);

    FunctionBuilder &b;
    WideValues wide;
    BuiltinCode code;
};

} // namespace codegen::gen

#endif
