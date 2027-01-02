/*
 * big-integer-builtins.cpp: [impl.clang] the integer builtins with an
 * operand or a result that is a _BitInt wider than 128 bits: the overflow
 * checks in infinite precision, the bit functions, the rotations and the
 * alignments (wide-builtins.cpp has those of two words).
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

module cplusplus;

import :internal;
import :lower;
import :context;

extern "C++" {

namespace cplusplus::sema
{

using codegen::gen::Binary;
using codegen::gen::Compare;
using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

static bool is_big(Type type)
{
    return is_big_integer(type.atomic_value().representation());
}

bool BigIntegerLowering::is_builtin(const Lowering &lowering, Expression call)
{
    BuiltinId id = call.called().builtin();
    if (call.called().builtin_descriptor()->atomic || id == BuiltinId::X86 ||
        id == BuiltinId::VaArg)
        return false;
    bool overflow = id == BuiltinId::AddOverflow ||
                    id == BuiltinId::SubOverflow ||
                    id == BuiltinId::MulOverflow;
    for (Expression argument : call.arguments()) {
        Type type = argument.type();
        if (auto pointer = type.as_pointer(); overflow && pointer)
            type = pointer->pointee();
        if (type.is_integral() && is_big(type) && lowering.is_wide(type))
            return true;
    }
    return false;
}

Value BigIntegerLowering::overflows(Binary op, Words x, Words y, Type result,
                                    Value at)
{
    bool held = lowering.is_wide(result);
    uint32_t kept = 1;
    if (held)
        kept = of(at, result).count;
    const auto exact = integers.exact(op, x, y, kept);
    Words stored{.at = at,
                 .count = kept,
                 .is_signed =
                     lowering.context.is_signed(result.representation())};
    if (held) {
        b.copy(at, 8, exact.at, 8, uint64_t{kept} * 8);
        if (lowering.padded_width(result))
            lowering.extend_object(result, at, b);
    } else {
        Scalar to = *lowering.scalar_of(result);
        Value bits = integers.load(exact.at);
        /* (a bool's is the lowest) */
        if (to == Scalar::Bool)
            bits = b.binary(Binary::And, bits, b.integer(vir::Type::I64, 1),
                            false, false);
        Value low = b.convert(bits, Scalar::U64, to);
        if (lowering.padded_width(result))
            low = lowering.extended(result, low, b);
        b.store({.address = at,
                 .scalar = to,
                 .align = codegen::gen::scalar_size(to)},
                low);
        stored = number(low, result);
    }
    return integers.exceeds(exact, stored);
}

bool BigIntegerLowering::elementwise(Expression e, Value at)
{
    std::array<Words, 3> given{};
    uint32_t operands = 0;
    for (Expression argument : e.arguments())
        given[operands++] =
            of(lowering.wide_address(argument, b), argument.type());
    Words x = given[0], y = given[1];
    uint32_t count = x.count;
    switch (e.vector_operator()) {
    case VectorOperator::Absolute:
        integers.negate_where(at, x.at, integers.sign_of(x), count);
        return true;
    case VectorOperator::Minimum:
    case VectorOperator::Maximum: {
        Value first = integers.below(x, y);
        if (e.vector_operator() == VectorOperator::Maximum)
            first = integers.below(y, x);
        first = b.compare(Compare::Ne, first, integers.word(0), false);
        for (codegen::gen::WordLoop i(b, count); i.next();)
            integers.store(i.at(at), b.select(first, integers.load(i.at(x.at)),
                                              integers.load(i.at(y.at))));
        return true;
    }
    case VectorOperator::AddSaturated:
    case VectorOperator::SubtractSaturated:
        break;
    default:
        return false;
    }
    bool adds = e.vector_operator() == VectorOperator::AddSaturated;
    Binary op = Binary::Sub;
    if (adds)
        op = Binary::Add;
    /* (it passes the end the second operand moves towards) */
    Value upwards = integers.word(0);
    if (adds)
        upwards = integers.word(~uint64_t{0});
    if (x.is_signed)
        upwards = integers.apply(Binary::Xor, upwards, integers.sign_of(y));
    Value passes = overflows(op, x, y, e.type(), at);
    /* (the highest value, or its complement, is all ones up to the sign) */
    uint32_t width = lowering.context.width(e.type().representation());
    uint64_t top = ~uint64_t{0} >> (count * 64 - width);
    if (x.is_signed)
        top >>= 1;
    Value flipped = integers.word(0);
    if (x.is_signed)
        flipped =
            integers.apply(Binary::Xor, upwards, integers.word(~uint64_t{0}));
    for (codegen::gen::WordLoop i(b, count - 1); i.next();)
        integers.store(i.at(at),
                       b.select(passes, upwards, integers.load(i.at(at))));
    Value last = b.offset(at, (int64_t{count} - 1) * 8);
    Value end = integers.apply(Binary::And, upwards, integers.word(top));
    if (x.is_signed)
        end = integers.apply(Binary::Xor, flipped, integers.word(top));
    integers.store(last, b.select(passes, end, integers.load(last)));
    return true;
}

Value BigIntegerLowering::builtin(Expression call, Optional<Value> into)
{
    BuiltinId id = call.called().builtin();
    std::array<Value, 3> values{};
    std::array<Type, 3> types{call.type(), call.type(), call.type()};
    uint32_t given = 0;
    for (Expression argument : call.arguments()) {
        types[given] = argument.type();
        if (lowering.is_wide(argument.type()))
            values[given++] = lowering.wide_address(argument, b);
        else
            values[given++] = lowering.expression(argument, b);
    }
    Words x = number(values[0], types[0]);
    Optional<Binary> checked;
    if (id == BuiltinId::AddOverflow)
        checked = Binary::Add;
    else if (id == BuiltinId::SubOverflow)
        checked = Binary::Sub;
    else if (id == BuiltinId::MulOverflow)
        checked = Binary::Mul;
    if (checked)
        return overflows(*checked, x, number(values[1], types[1]),
                         types[2].as_pointer()->pointee(), values[2]);

    uint32_t count = x.count;
    uint32_t width = lowering.context.width(types[0].representation());
    Value out = into.value_or(Value{});
    bool object = lowering.is_wide(call.type());
    if (object && !into)
        out = lowering.temporary(call.type(), b);
    /* (the bits above the width are those of a number without a sign; the
       alignments' operand keeps its own) */
    bool aligns = id == BuiltinId::AlignUp || id == BuiltinId::AlignDown ||
                  id == BuiltinId::IsAligned;
    if (x.is_signed && !aligns) {
        lowering.refuse(call.where(), "expr.call",
                        "lowering this builtin of a signed _BitInt");
        return b.integer(vir::Type::I32, 0);
    }
    Value padding = integers.word(uint64_t{count} * 64 - width);
    Value number_made;
    switch (id) {
    case BuiltinId::Popcountg:
        number_made = integers.population(x.at, count);
        break;
    case BuiltinId::Clzg:
        number_made = integers.apply(
            Binary::Sub, integers.leading_zeros(x.at, count), padding);
        break;
    case BuiltinId::Ctzg: {
        Value zeros = integers.trailing_zeros(x.at, count);
        number_made =
            b.select(b.compare(Compare::Gt, zeros, integers.word(width), false),
                     integers.word(width), zeros);
        break;
    }
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
        integers.reversed(out, x.at, count, width,
                          id == BuiltinId::Bitreverseg);
        return out;
    case BuiltinId::RotateLeft:
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight: {
        Words by = number(values[1], types[1]);
        bool left =
            id == BuiltinId::RotateLeft || id == BuiltinId::StdcRotateLeft;
        if (object && is_big(types[0])) {
            integers.rotated(out, x, width, by, left);
            extend(call.type(), out);
            return out;
        }
        /* (the count alone is of so many bits: its residue) */
        Value held = integers.words(3);
        integers.widen(held, 3, x);
        Value turned = integers.words(3);
        integers.rotated(turned, {.at = held, .count = 3, .is_signed = false},
                         width, by, left);
        if (!object) {
            Value low = b.convert(integers.load(turned), Scalar::U64,
                                  *lowering.scalar_of(call.type()));
            if (lowering.padded_width(call.type()))
                low = lowering.extended(call.type(), low, b);
            return low;
        }
        b.copy(out, 8, turned, 8, 16);
        if (lowering.padded_width(call.type()))
            lowering.extend_object(call.type(), out, b);
        return out;
    }
    case BuiltinId::AlignUp:
    case BuiltinId::AlignDown:
    case BuiltinId::IsAligned: {
        Value mask = integers.words(count);
        Value one = integers.words(count);
        Value made = integers.words(count);
        integers.widen(mask, count, number(values[1], types[1]));
        integers.widen(
            one, count,
            {.at = integers.cell(1), .count = 1, .is_signed = false});
        (void)integers.sum(mask, mask, one, count, true);
        if (id == BuiltinId::IsAligned) {
            integers.bitwise(Binary::And, made, x.at, mask, count);
            number_made = integers.apply(Binary::Xor, integers.any(made, count),
                                         integers.word(1));
            break;
        }
        b.copy(made, 8, x.at, 8, uint64_t{count} * 8);
        if (id == BuiltinId::AlignUp)
            (void)integers.sum(made, made, mask, count, false);
        integers.complement(mask, mask, count);
        integers.bitwise(Binary::And, out, made, mask, count);
        extend(call.type(), out);
        return out;
    }
    default:
        lowering.refuse(call.where(), "expr.call",
                        "lowering this builtin of a _BitInt this wide");
        return b.integer(vir::Type::I32, 0);
    }
    /* (of none, what the caller asks for) */
    if ((id == BuiltinId::Clzg || id == BuiltinId::Ctzg) && given == 2 &&
        !lowering.counts_zero_itself(call))
        number_made = b.select(
            b.compare(Compare::Eq, number_made, integers.word(width), false),
            integers.load(number(values[1], types[1]).at), number_made);
    return b.convert(number_made, Scalar::U64,
                     *lowering.scalar_of(call.type()));
}

} // namespace cplusplus::sema
} // extern "C++"
