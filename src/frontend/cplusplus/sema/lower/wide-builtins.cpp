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

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::BitOperation;
using codegen::gen::BuiltinCode;
using codegen::gen::BuiltinOperand;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::is_int128;
using codegen::gen::Scalar;
using codegen::gen::TwoWords;
using codegen::gen::Value;
using codegen::gen::WordPair;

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
                   id == BuiltinId::StdcRotateRight;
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
          code(b, lowering.back_end.target()),
          bits(b, lowering.back_end.target()),
          types{e.type(), e.type(), e.type()}
    {
    }
    Value value();

  private:
    bool read_operands();
    /* the two words as a value of the call's type, and `low` alone */
    Value made(WordPair of);
    Value number(Value low)
    {
        return made({.low = low, .high = bits.word(0)});
    }
    Value overflows();
    /* the bits of `of` in the first operand's width */
    WordPair within(WordPair of);
    Value leading(WordPair of);
    Value trailing(WordPair of);
    Value zeros();
    Value aligned();
    Value rotated();

    Lowering &lowering;
    Expression e;
    FunctionBuilder &b;
    Optional<Value> into;
    BuiltinId id;
    BuiltinCode code;
    TwoWords bits;
    /* each operand's words, its value where it is a scalar, its type */
    std::array<WordPair, 3> operands{};
    std::array<Value, 3> values{};
    std::array<Type, 3> types;
    uint32_t count = 0;
    /* the first operand, and [ext:clang_bit_int] its own width: what is
       above it is neither counted nor kept */
    WordPair x{};
    uint32_t width = 128;
};

bool TwoWordBuiltin::read_operands()
{
    for (Expression argument : e.arguments()) {
        Type type = argument.type();
        types[count] = type;
        if (lowering.is_wide(type) && is_int128(lowering.wide_kind(type))) {
            Value at = lowering.wide_address(argument, b);
            operands[count] = {.low = lowering.wide(b).word(at, 0, false),
                               .high = lowering.wide(b).word(at, 1, false)};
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

Value TwoWordBuiltin::made(WordPair of)
{
    if (lowering.is_wide(e.type())) {
        Value out = into.value_or(Value{});
        if (!into)
            out = lowering.temporary(e.type(), b);
        lowering.wide(b).store(out, of.low, of.high, false);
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
    Type result = types[2].as_pointer()->pointee();
    Binary operation = Binary::Add;
    if (id == BuiltinId::SubOverflow)
        operation = Binary::Sub;
    else if (id == BuiltinId::MulOverflow)
        operation = Binary::Mul;
    WordPair stored;
    Value over = bits.overflow(
        operation,
        {.words = operands[0],
         .is_signed = lowering.context.is_signed(types[0].representation())},
        {.words = operands[1],
         .is_signed = lowering.context.is_signed(types[1].representation())},
        lowering.context.width(result.representation()),
        lowering.context.is_signed(result.representation()), stored);
    Value at = values[2];
    if (lowering.is_wide(result)) {
        lowering.wide(b).store(at, stored.low, stored.high, false);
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

WordPair TwoWordBuiltin::within(WordPair of)
{
    if (!lowering.is_wide(types[0]) || width == 128)
        return of;
    return WordPair{.low = of.low,
                    .high = bits.op(Binary::And, of.high,
                                    bits.word(~uint64_t{0} >> (128 - width)))};
}

Value TwoWordBuiltin::leading(WordPair of)
{
    return bits.op(Binary::Sub, bits.leading(of), bits.word(128 - width));
}

Value TwoWordBuiltin::trailing(WordPair of)
{
    return bits.chosen(bits.nonzero(bits.op(Binary::Or, of.low, of.high)),
                       bits.trailing(of), bits.word(width));
}

Value TwoWordBuiltin::zeros()
{
    Value counted = leading(x);
    if (id == BuiltinId::Ctzg)
        counted = trailing(x);
    if (count == 2 && !lowering.counts_zero_itself(e)) {
        Value zero = bits.test(Compare::Eq, bits.op(Binary::Or, x.low, x.high),
                               bits.word(0));
        counted = bits.chosen(zero, operands[1].low, counted);
    }
    return number(counted);
}

Value TwoWordBuiltin::aligned()
{
    WordPair mask =
        bits.subtract(operands[1], {.low = bits.word(1), .high = bits.word(0)});
    if (id == BuiltinId::IsAligned) {
        Value rest = bits.op(Binary::Or, bits.op(Binary::And, x.low, mask.low),
                             bits.op(Binary::And, x.high, mask.high));
        return number(bits.test(Compare::Eq, rest, bits.word(0)));
    }
    WordPair from = x;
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
    lowering.wide(b).store(source, x.low, x.high, false);
    Value one = lowering.temporary(types[0], b);
    Value other = lowering.temporary(types[0], b);
    lowering.wide(b).shift(one, left, false, source, by);
    lowering.wide(b).shift(other, !left, false, source, back);
    return made(
        {.low = bits.op(Binary::Or, lowering.wide(b).word(one, 0, false),
                        lowering.wide(b).word(other, 0, false)),
         .high = bits.op(Binary::Or, lowering.wide(b).word(one, 1, false),
                         lowering.wide(b).word(other, 1, false))});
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
    switch (id) {
    case BuiltinId::Popcountg:
        return number(bits.ones(x));
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
        return zeros();
    /* (of the 128-bit holder, then down to the operand's own bits) */
    case BuiltinId::Bswapg:
        return made(bits.shifted_down(
            {.low = bits.of_word(BitOperation::Bswap, x.high),
             .high = bits.of_word(BitOperation::Bswap, x.low)},
            128 - width));
    case BuiltinId::Bitreverseg:
        return made(bits.shifted_down(
            {.low = bits.of_word(BitOperation::Bitreverse, x.high),
             .high = bits.of_word(BitOperation::Bitreverse, x.low)},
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

} // namespace cplusplus::sema

} // extern "C++"
