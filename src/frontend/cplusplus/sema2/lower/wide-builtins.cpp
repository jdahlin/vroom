/*
 * wide-builtins.cpp: [impl.clang] the integer builtins with an operand or a
 * result of __int128: the overflow checks in infinite precision, the bit
 * functions and the alignments.  Every integer operand is taken as its two
 * words, extended as its type's signedness says.
 */
module;

#include <array>
#include <stdint.h>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

namespace
{

struct Words {
    Value low;
    Value high;
};

/* the operations of 128 bits these builtins are made of */
class WideBits
{
  public:
    WideBits(FunctionBuilder &b, BuiltinCode &code) : b(b), code(code)
    {
    }

    Value word(uint64_t value)
    {
        return b.integer(vir::Type::I64, static_cast<int64_t>(value));
    }
    Value op(Binary o, Value x, Value y)
    {
        return b.binary(o, x, y, false, false);
    }
    /* whether x c y, an i64 0 or 1 */
    Value test(Compare c, Value x, Value y, bool is_signed = false)
    {
        return b.convert(b.compare(c, x, y, is_signed), Scalar::U32,
                         Scalar::U64);
    }
    Value nonzero(Value x)
    {
        return test(Compare::Ne, x, word(0));
    }
    /* `yes` where `condition`, an i64 0 or 1, else `no` */
    Value chosen(Value condition, Value yes, Value no)
    {
        Value mask = op(Binary::Sub, word(0), condition);
        return op(Binary::Xor, no,
                  op(Binary::And, op(Binary::Xor, yes, no), mask));
    }
    Value inverted(Value x)
    {
        return op(Binary::Xor, x, word(~uint64_t{0}));
    }
    /* one of bits()'s operations of a word, as an i64 */
    Value of_word(BuiltinId id, Value x)
    {
        return b.convert(
            code.bits(id, {.value = x, .scalar = Scalar::U64}, Scalar::I32),
            Scalar::I32, Scalar::I64);
    }
    Value of_word_swapped(Value x)
    {
        return code.bits(BuiltinId::Bswapg, {.value = x, .scalar = Scalar::U64},
                         Scalar::U64);
    }
    Value of_word_reversed(Value x)
    {
        return code.bits(BuiltinId::Bitreverseg,
                         {.value = x, .scalar = Scalar::U64}, Scalar::U64);
    }
    Value ones(Words x)
    {
        return op(Binary::Add, of_word(BuiltinId::Popcountg, x.low),
                  of_word(BuiltinId::Popcountg, x.high));
    }
    /* the zeros above the highest one, 128 of zero */
    Value leading(Words x)
    {
        Value high = of_word(BuiltinId::StdcLeadingZeros, x.high);
        Value low = of_word(BuiltinId::StdcLeadingZeros, x.low);
        return chosen(nonzero(x.high), high, op(Binary::Add, low, word(64)));
    }
    Value trailing(Words x)
    {
        Value low = of_word(BuiltinId::StdcTrailingZeros, x.low);
        Value high = of_word(BuiltinId::StdcTrailingZeros, x.high);
        return chosen(nonzero(x.low), low, op(Binary::Add, high, word(64)));
    }
    /* a count modulo `width`, below 128: a negative one turns the other
       way */
    Value residue(Words count, bool is_signed, uint32_t width)
    {
        Value negative = word(0);
        if (is_signed)
            negative = op(Binary::Shr, count.high, word(63));
        Words magnitude = negated_where(count, negative);
        /* (of two words: the high one's residue times 2^64's) */
        Value by = word(width);
        Value radix =
            word(static_cast<uint64_t>((common::UInt128{1} << 64) % width));
        Value high =
            op(Binary::Mul, op(Binary::Rem, magnitude.high, by), radix);
        Value rest =
            op(Binary::Rem,
               op(Binary::Add, high, op(Binary::Rem, magnitude.low, by)), by);
        return chosen(negative, op(Binary::Rem, op(Binary::Sub, by, rest), by),
                      rest);
    }
    /* x >> n, n below 64 */
    Words shifted_down(Words x, uint32_t n)
    {
        if (n == 0)
            return x;
        return {.low = op(Binary::Or, op(Binary::Shr, x.low, word(n)),
                          op(Binary::Shl, x.high, word(64 - n))),
                .high = op(Binary::Shr, x.high, word(n))};
    }
    /* the word with bit n of 128 set, n below 128 */
    Words bit(Value n)
    {
        Value upper = test(Compare::Ge, n, word(64));
        Value one = op(Binary::Shl, word(1), op(Binary::And, n, word(63)));
        return {.low = chosen(upper, word(0), one),
                .high = chosen(upper, one, word(0))};
    }
    Words add(Words x, Words y)
    {
        Value low = op(Binary::Add, x.low, y.low);
        Value carry = test(Compare::Lt, low, x.low);
        return {.low = low,
                .high =
                    op(Binary::Add, op(Binary::Add, x.high, y.high), carry)};
    }
    Words subtract(Words x, Words y)
    {
        Value borrow = test(Compare::Lt, x.low, y.low);
        return {.low = op(Binary::Sub, x.low, y.low),
                .high =
                    op(Binary::Sub, op(Binary::Sub, x.high, y.high), borrow)};
    }
    Words negated_where(Words x, Value condition)
    {
        Words made = subtract({.low = word(0), .high = word(0)}, x);
        return {.low = chosen(condition, made.low, x.low),
                .high = chosen(condition, made.high, x.high)};
    }
    /* whether x < y, unsigned */
    Value below(Words x, Words y)
    {
        return op(Binary::Or, test(Compare::Lt, x.high, y.high),
                  op(Binary::And, test(Compare::Eq, x.high, y.high),
                     test(Compare::Lt, x.low, y.low)));
    }

  private:
    FunctionBuilder &b;
    BuiltinCode &code;
};

} // namespace

/* whether `e`, a call of an integer builtin, computes with __int128 */
bool Lowering::computes_in_two_words(Expression e)
{
    BuiltinId id = e.called().builtin();
    if (id == BuiltinId::AddOverflow || id == BuiltinId::SubOverflow ||
        id == BuiltinId::MulOverflow) {
        uint32_t i = 0;
        for (Expression argument : e.arguments()) {
            Type type = argument.type();
            if (i++ == 2)
                type = type.as_pointer()->pointee();
            /* (and of a _BitInt whose width its holder's is not) */
            if ((is_wide(type) && is_int128(wide_kind(type))) ||
                padded_width(type))
                return true;
        }
        return false;
    }
    if (e.called().builtin_descriptor()->atomic || id == BuiltinId::X86 ||
        id == BuiltinId::VaArg)
        return false;
    for (Expression argument : e.arguments())
        if (is_wide(argument.type()) && is_int128(wide_kind(argument.type())))
            return id == BuiltinId::Clzg || id == BuiltinId::Ctzg ||
                   id == BuiltinId::Popcountg || id == BuiltinId::Bswapg ||
                   id == BuiltinId::Bitreverseg || id == BuiltinId::AlignUp ||
                   id == BuiltinId::AlignDown || id == BuiltinId::IsAligned ||
                   id == BuiltinId::StdcRotateLeft ||
                   id == BuiltinId::StdcRotateRight ||
                   id == BuiltinId::StdcLeadingZeros ||
                   id == BuiltinId::StdcLeadingOnes ||
                   id == BuiltinId::StdcTrailingZeros ||
                   id == BuiltinId::StdcTrailingOnes ||
                   id == BuiltinId::StdcFirstLeadingZero ||
                   id == BuiltinId::StdcFirstLeadingOne ||
                   id == BuiltinId::StdcFirstTrailingZero ||
                   id == BuiltinId::StdcFirstTrailingOne ||
                   id == BuiltinId::StdcCountZeros ||
                   id == BuiltinId::StdcCountOnes ||
                   id == BuiltinId::StdcHasSingleBit ||
                   id == BuiltinId::StdcBitWidth ||
                   id == BuiltinId::StdcBitFloor ||
                   id == BuiltinId::StdcBitCeil;
    return false;
}

/* one call of a builtin that computes in two words: its operands read, then
   its value */
class TwoWordBuiltin
{
  public:
    TwoWordBuiltin(Lowering &lowering, Expression e, FunctionBuilder &b,
                   Optional<Value> into)
        : lowering(lowering), e(e), b(b), into(into), id(e.called().builtin()),
          code(b, lowering.back_end.target()), bits(b, code),
          types{e.type(), e.type(), e.type()}
    {
    }
    Value value();

  private:
    /* a result in infinite precision: `carried` where its magnitude is past
       bit 127 */
    struct Exact {
        Value sign;
        Value carried;
        Words magnitude;
    };
    bool read_operands();
    /* the two words as a value of the call's type, and `low` alone */
    Value made(Words of);
    Value number(Value low)
    {
        return made({.low = low, .high = bits.word(0)});
    }
    Words constant(common::UInt128 n)
    {
        return {.low = bits.word(static_cast<uint64_t>(n)),
                .high = bits.word(static_cast<uint64_t>(n >> 64))};
    }
    Value overflows();
    Exact exact_product(Words left, Words right, std::array<Value, 2> negative);
    Exact exact_sum(Words left, Words right, std::array<Value, 2> negative);
    Value exceeds_result(Exact exact);
    /* the bits of `of` in the first operand's width */
    Words within(Words of);
    Value leading(Words of);
    Value trailing(Words of);
    /* n + 1 where `of` has a one, else 0 */
    Value first(Words of, Value position);
    Value zeros();
    Value bit_floor();
    Value bit_ceil();
    Value aligned();
    Value rotated();

    Lowering &lowering;
    Expression e;
    FunctionBuilder &b;
    Optional<Value> into;
    BuiltinId id;
    BuiltinCode code;
    WideBits bits;
    /* each operand's words, its value where it is a scalar, its type */
    std::array<Words, 3> operands{};
    std::array<Value, 3> values{};
    std::array<Type, 3> types;
    uint32_t count = 0;
    /* the first operand, and [ext:clang_bit_int] its own width: what is
       above it is neither counted nor kept */
    Words x{};
    uint32_t width = 128;
};

bool TwoWordBuiltin::read_operands()
{
    for (Expression argument : e.arguments()) {
        Type type = argument.type();
        types[count] = type;
        if (lowering.is_wide(type) && is_int128(lowering.wide_kind(type))) {
            Value at = lowering.wide_address(argument, b);
            operands[count] = {.low = lowering.wide_word(at, 0, false, b),
                               .high = lowering.wide_word(at, 1, false, b)};
        } else if (auto scalar = lowering.scalar_of(type)) {
            Value v = lowering.expression(argument, b);
            values[count] = v;
            if (*scalar == Scalar::Ptr) {
                Value from = b.difference(v, b.integer(vir::Type::Ptr, 0));
                operands[count] = {.low = from, .high = bits.word(0)};
            } else {
                Value low = b.convert(v, *scalar, Scalar::I64);
                Value high = bits.word(0);
                if (lowering.context.is_signed(type.representation()))
                    high =
                        b.binary(Binary::Shr, low, bits.word(63), true, false);
                operands[count] = {.low = low, .high = high};
            }
        } else {
            lowering.refuse(e.where(), "basic.fundamental",
                            "lowering a builtin of this type");
            return false;
        }
        count++;
    }
    return true;
}

Value TwoWordBuiltin::made(Words of)
{
    if (lowering.is_wide(e.type())) {
        Value out = into.value_or(Value{});
        if (!into)
            out = lowering.temporary(e.type(), b);
        lowering.store_wide(out, of.low, of.high, false, b);
        if (lowering.padded_width(e.type()))
            lowering.extend_object(e.type(), out, b);
        return out;
    }
    Scalar to = *lowering.scalar_of(e.type());
    if (to == Scalar::Ptr)
        return b.offset(b.integer(vir::Type::Ptr, 0), of.low);
    return b.convert(of.low, Scalar::I64, to);
}

/* [impl.clang]: whether the operation's exact result does not
   fit the type pointed to, where what fits of it is stored */
Value TwoWordBuiltin::overflows()
{
    /* each as sign and magnitude */
    std::array<Value, 2> negative;
    std::array<Words, 2> magnitude = {operands[0], operands[1]};
    for (uint32_t i = 0; i < 2; i++) {
        negative[i] = bits.word(0);
        if (lowering.context.is_signed(types[i].representation()))
            negative[i] =
                bits.op(Binary::Shr, magnitude[i].high, bits.word(63));
        magnitude[i] = bits.negated_where(magnitude[i], negative[i]);
    }
    if (id == BuiltinId::MulOverflow)
        return exceeds_result(
            exact_product(magnitude[0], magnitude[1], negative));
    return exceeds_result(exact_sum(magnitude[0], magnitude[1], negative));
}

TwoWordBuiltin::Exact
TwoWordBuiltin::exact_product(Words left, Words right,
                              std::array<Value, 2> negative)
{
    Exact made;
    made.sign = bits.op(Binary::Xor, negative[0], negative[1]);
    Value low = bits.op(Binary::Mul, left.low, right.low);
    Value top = b.multiply_high(left.low, right.low, false);
    Value first =
        bits.op(Binary::Add, top, bits.op(Binary::Mul, left.low, right.high));
    Value high =
        bits.op(Binary::Add, first, bits.op(Binary::Mul, left.high, right.low));
    made.magnitude = {.low = low, .high = high};
    /* (a part of the product above bit 127) */
    made.carried =
        bits.op(Binary::And, bits.nonzero(left.high), bits.nonzero(right.high));
    made.carried =
        bits.op(Binary::Or, made.carried,
                bits.nonzero(b.multiply_high(left.low, right.high, false)));
    made.carried =
        bits.op(Binary::Or, made.carried,
                bits.nonzero(b.multiply_high(left.high, right.low, false)));
    made.carried =
        bits.op(Binary::Or, made.carried, bits.test(Compare::Lt, first, top));
    made.carried =
        bits.op(Binary::Or, made.carried, bits.test(Compare::Lt, high, first));
    return made;
}

TwoWordBuiltin::Exact TwoWordBuiltin::exact_sum(Words left, Words right,
                                                std::array<Value, 2> negative)
{
    Exact made;
    Value other = negative[1];
    if (id == BuiltinId::SubOverflow)
        other = bits.op(Binary::Xor, other, bits.word(1));
    Value same = bits.test(Compare::Eq, negative[0], other);
    Words sum = bits.add(left, right);
    Value smaller = bits.below(left, right);
    Words there = bits.subtract(right, left);
    Words here = bits.subtract(left, right);
    Words apart = {.low = bits.chosen(smaller, there.low, here.low),
                   .high = bits.chosen(smaller, there.high, here.high)};
    made.magnitude = {.low = bits.chosen(same, sum.low, apart.low),
                      .high = bits.chosen(same, sum.high, apart.high)};
    made.carried = bits.op(Binary::And, same, bits.below(sum, left));
    made.sign = bits.chosen(same, negative[0],
                            bits.chosen(smaller, other, negative[0]));
    return made;
}

Value TwoWordBuiltin::exceeds_result(Exact exact)
{
    Type result = types[2].as_pointer()->pointee();
    bool result_signed = lowering.context.is_signed(result.representation());
    uint32_t result_width = lowering.context.width(result.representation());
    /* a zero is no negative one */
    Value sign =
        bits.op(Binary::And, exact.sign,
                bits.op(Binary::Or, exact.carried,
                        bits.nonzero(bits.op(Binary::Or, exact.magnitude.low,
                                             exact.magnitude.high))));
    /* the largest magnitude the result's type holds, of each sign */
    common::UInt128 most = ~common::UInt128{0} >> (128 - result_width);
    common::UInt128 least = 0;
    if (result_signed) {
        most >>= 1;
        least = most + 1;
    }
    Words positive_limit = constant(most);
    Words negative_limit = constant(least);
    Words limit = {
        .low = bits.chosen(sign, negative_limit.low, positive_limit.low),
        .high = bits.chosen(sign, negative_limit.high, positive_limit.high)};
    Value over =
        bits.op(Binary::Or, exact.carried, bits.below(limit, exact.magnitude));
    Words stored = bits.negated_where(exact.magnitude, sign);
    Value at = values[2];
    if (lowering.is_wide(result)) {
        lowering.store_wide(at, stored.low, stored.high, false, b);
        if (lowering.padded_width(result))
            lowering.extend_object(result, at, b);
    } else {
        Scalar to = *lowering.scalar_of(result);
        Value made_bits = b.convert(stored.low, Scalar::I64, to);
        if (lowering.padded_width(result))
            made_bits = lowering.extended(result, made_bits, b);
        b.store({.address = at,
                 .scalar = to,
                 .align = codegen::gen::scalar_size(to)},
                made_bits);
    }
    return b.convert(over, Scalar::U64, Scalar::Bool);
}

Words TwoWordBuiltin::within(Words of)
{
    if (!lowering.is_wide(types[0]) || width == 128)
        return of;
    return Words{.low = of.low,
                 .high = bits.op(Binary::And, of.high,
                                 bits.word(~uint64_t{0} >> (128 - width)))};
}

Value TwoWordBuiltin::leading(Words of)
{
    return bits.op(Binary::Sub, bits.leading(of), bits.word(128 - width));
}

Value TwoWordBuiltin::trailing(Words of)
{
    return bits.chosen(bits.nonzero(bits.op(Binary::Or, of.low, of.high)),
                       bits.trailing(of), bits.word(width));
}

Value TwoWordBuiltin::first(Words of, Value position)
{
    Value any = bits.nonzero(bits.op(Binary::Or, of.low, of.high));
    return bits.chosen(any, bits.op(Binary::Add, position, bits.word(1)),
                       bits.word(0));
}

Value TwoWordBuiltin::zeros()
{
    Value counted = leading(x);
    if (id == BuiltinId::Ctzg)
        counted = trailing(x);
    if (count == 2) {
        Value zero = bits.test(Compare::Eq, bits.op(Binary::Or, x.low, x.high),
                               bits.word(0));
        counted = bits.chosen(zero, operands[1].low, counted);
    }
    return number(counted);
}

Value TwoWordBuiltin::bit_floor()
{
    Words highest =
        bits.bit(bits.op(Binary::Sub, bits.word(127), bits.leading(x)));
    Value any = bits.nonzero(bits.op(Binary::Or, x.low, x.high));
    return made({.low = bits.chosen(any, highest.low, bits.word(0)),
                 .high = bits.chosen(any, highest.high, bits.word(0))});
}

Value TwoWordBuiltin::bit_ceil()
{
    Words one = {.low = bits.word(1), .high = bits.word(0)};
    Value small =
        bits.op(Binary::Or, bits.below(x, one),
                bits.below(x, {.low = bits.word(2), .high = bits.word(0)}));
    /* the power above x - 1's highest bit; past the width, 0 */
    Value above = bits.op(Binary::Sub, bits.word(128),
                          bits.leading(bits.subtract(x, one)));
    Words next = bits.bit(above);
    Value past = bits.test(Compare::Ge, above, bits.word(width));
    Value low = bits.chosen(past, bits.word(0), next.low);
    Value high = bits.chosen(past, bits.word(0), next.high);
    return made({.low = bits.chosen(small, bits.word(1), low),
                 .high = bits.chosen(small, bits.word(0), high)});
}

Value TwoWordBuiltin::aligned()
{
    Words mask =
        bits.subtract(operands[1], {.low = bits.word(1), .high = bits.word(0)});
    if (id == BuiltinId::IsAligned) {
        Value rest = bits.op(Binary::Or, bits.op(Binary::And, x.low, mask.low),
                             bits.op(Binary::And, x.high, mask.high));
        return number(bits.test(Compare::Eq, rest, bits.word(0)));
    }
    Words from = x;
    if (id == BuiltinId::AlignUp)
        from = bits.add(x, mask);
    return made(
        {.low = bits.op(Binary::And, from.low, bits.inverted(mask.low)),
         .high = bits.op(Binary::And, from.high, bits.inverted(mask.high))});
}

Value TwoWordBuiltin::rotated()
{
    bool left = id == BuiltinId::StdcRotateLeft;
    /* (a narrower value, rotated within its own width: the count alone
       is of two words) */
    bool negative = lowering.context.is_signed(types[1].representation());
    if (!lowering.is_wide(types[0])) {
        Scalar narrow = *lowering.scalar_of(types[0]);
        auto own = lowering.padded_width(types[0]);
        BuiltinOperand times = {.value = operands[1].low,
                                .scalar = Scalar::U64};
        if (own)
            times.value = bits.residue(operands[1], negative, *own);
        return code.rotate({.value = b.convert(x.low, Scalar::I64, narrow),
                            .scalar = narrow,
                            .width = own.value_or(0)},
                           times, !left);
    }
    /* the count modulo the width (of 128, its low bits are enough) */
    Value turn = bits.op(Binary::And, operands[1].low, bits.word(127));
    Value rest = bits.op(Binary::And, bits.op(Binary::Sub, bits.word(0), turn),
                         bits.word(127));
    if (width < 128) {
        turn = bits.residue(operands[1], negative, width);
        rest = bits.op(Binary::Sub, bits.word(width), turn);
    }
    Value by = b.convert(turn, Scalar::I64, Scalar::I32);
    Value back = b.convert(rest, Scalar::I64, Scalar::I32);
    Value source = lowering.temporary(types[0], b);
    lowering.store_wide(source, x.low, x.high, false, b);
    Value one = lowering.temporary(types[0], b);
    Value other = lowering.temporary(types[0], b);
    lowering.wide_shift(one, left, false, source, by, b);
    lowering.wide_shift(other, !left, false, source, back, b);
    return made(
        {.low = bits.op(Binary::Or, lowering.wide_word(one, 0, false, b),
                        lowering.wide_word(other, 0, false, b)),
         .high = bits.op(Binary::Or, lowering.wide_word(one, 1, false, b),
                         lowering.wide_word(other, 1, false, b))});
}

Value TwoWordBuiltin::value()
{
    if (!read_operands())
        return b.integer(vir::Type::I32, 0);
    if (id == BuiltinId::AddOverflow || id == BuiltinId::SubOverflow ||
        id == BuiltinId::MulOverflow)
        return overflows();
    x = operands[0];
    if (auto narrower = lowering.padded_width(types[0]))
        width = *narrower;
    /* (of an unsigned one: the alignments keep a signed one's) */
    if (!lowering.context.is_signed(types[0].representation()))
        x = within(x);
    Words flipped =
        within({.low = bits.inverted(x.low), .high = bits.inverted(x.high)});
    switch (id) {
    case BuiltinId::Popcountg:
    case BuiltinId::StdcCountOnes:
        return number(bits.ones(x));
    case BuiltinId::StdcCountZeros:
        return number(bits.ones(flipped));
    case BuiltinId::StdcHasSingleBit:
        return number(bits.test(Compare::Eq, bits.ones(x), bits.word(1)));
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
        return zeros();
    case BuiltinId::StdcLeadingZeros:
        return number(leading(x));
    case BuiltinId::StdcLeadingOnes:
        return number(leading(flipped));
    case BuiltinId::StdcTrailingZeros:
        return number(trailing(x));
    case BuiltinId::StdcTrailingOnes:
        return number(trailing(flipped));
    case BuiltinId::StdcFirstLeadingOne:
        return number(first(x, leading(x)));
    case BuiltinId::StdcFirstLeadingZero:
        return number(first(flipped, leading(flipped)));
    case BuiltinId::StdcFirstTrailingOne:
        return number(first(x, trailing(x)));
    case BuiltinId::StdcFirstTrailingZero:
        return number(first(flipped, trailing(flipped)));
    case BuiltinId::StdcBitWidth:
        return number(bits.op(Binary::Sub, bits.word(width), leading(x)));
    case BuiltinId::StdcBitFloor:
        return bit_floor();
    case BuiltinId::StdcBitCeil:
        return bit_ceil();
    /* (of the 128-bit holder, then down to the operand's own bits) */
    case BuiltinId::Bswapg:
        return made(bits.shifted_down({.low = bits.of_word_swapped(x.high),
                                       .high = bits.of_word_swapped(x.low)},
                                      128 - width));
    case BuiltinId::Bitreverseg:
        return made(bits.shifted_down({.low = bits.of_word_reversed(x.high),
                                       .high = bits.of_word_reversed(x.low)},
                                      128 - width));
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned:
        return aligned();
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight:
        return rotated();
    default:
        lowering.refuse(e.where(), "expr.call",
                        "lowering this builtin of an __int128");
        return b.integer(vir::Type::I32, 0);
    }
}

Value Lowering::two_word_builtin(Expression e, FunctionBuilder &b,
                                 Optional<Value> into)
{
    return TwoWordBuiltin(*this, e, b, into).value();
}

} // namespace cplusplus::sema2

} // extern "C++"
