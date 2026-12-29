/*
 * big-integer-builtins.cpp: [impl.clang] the integer builtins with an
 * operand or a result that is a _BitInt wider than 128 bits: the overflow
 * checks in infinite precision, the bit functions, the rotations and the
 * alignments (wide-builtins.cpp has those of two words).
 */
#include "big-integers.h"
#include "builtin-code.h"

#include <array>

namespace cplusplus::sema2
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

Value BigIntegerLowering::population(Value x, uint32_t count)
{
    BuiltinCode code(b, lowering.back_end.target(),
                     lowering.popcount_instruction);
    Value total = cell(0);
    for (WordLoop i(b, count); i.next();) {
        Value ones = code.bits(BuiltinId::Popcountg,
                               {.value = load(i.at(x)), .scalar = Scalar::U64},
                               Scalar::I32);
        store(total, apply(Binary::Add, load(total),
                           b.convert(ones, Scalar::I32, Scalar::I64)));
    }
    return load(total);
}

Value BigIntegerLowering::leading_zeros(Value x, uint32_t count)
{
    BuiltinCode code(b, lowering.back_end.target(),
                     lowering.popcount_instruction);
    Value zeros = cell(0);
    for (WordLoop i(b, count); i.next();) {
        Value held = load(i.at(x));
        Value own =
            code.bits(BuiltinId::StdcLeadingZeros,
                      {.value = held, .scalar = Scalar::U64}, Scalar::I32);
        /* (of a word of zeros, those below it too) */
        Value below = apply(Binary::Add, load(zeros), word(64));
        store(zeros, b.select(b.compare(Compare::Ne, held, word(0), false),
                              b.convert(own, Scalar::I32, Scalar::I64), below));
    }
    return load(zeros);
}

Value BigIntegerLowering::trailing_zeros(Value x, uint32_t count)
{
    BuiltinCode code(b, lowering.back_end.target(),
                     lowering.popcount_instruction);
    Value zeros = cell(0);
    for (WordLoop i(b, count, WordLoop::Order::Down); i.next();) {
        Value held = load(i.at(x));
        Value own =
            code.bits(BuiltinId::StdcTrailingZeros,
                      {.value = held, .scalar = Scalar::U64}, Scalar::I32);
        Value above = apply(Binary::Add, load(zeros), word(64));
        store(zeros, b.select(b.compare(Compare::Ne, held, word(0), false),
                              b.convert(own, Scalar::I32, Scalar::I64), above));
    }
    return load(zeros);
}

void BigIntegerLowering::one_bit(Value out, Value n, Value present,
                                 uint32_t count)
{
    Value which = apply(Binary::Shr, n, word(6));
    Value bit = apply(Binary::Shl, present, apply(Binary::And, n, word(63)));
    for (WordLoop i(b, count); i.next();)
        store(i.at(out),
              b.select(b.compare(Compare::Eq, i.index(), which, false), bit,
                       word(0)));
}

/* the words in the opposite order, each one's bytes or bits too, then down
   to the width */
void BigIntegerLowering::reversed(Value out, Value x, uint32_t count,
                                  uint32_t width, bool bits)
{
    BuiltinCode code(b, lowering.back_end.target(),
                     lowering.popcount_instruction);
    BuiltinId id = BuiltinId::Bswapg;
    if (bits)
        id = BuiltinId::Bitreverseg;
    Value made = words(count);
    Value end = b.offset(made, (int64_t{count} - 1) * 8);
    for (WordLoop i(b, count); i.next();) {
        Value turned = code.bits(
            id, {.value = load(i.at(x)), .scalar = Scalar::U64}, Scalar::U64);
        Value back =
            apply(Binary::Sub, word(0), apply(Binary::Shl, i.index(), word(3)));
        store(b.offset(end, back), turned);
    }
    shift(out, {.at = made, .count = count, .is_signed = false},
          word(uint64_t{count} * 64 - width), false);
}

/* x modulo `modulus`, no more than 2**32: from the top word on, the rest
   times 2**64 and the next word */
Value BigIntegerLowering::residue(Words x, uint32_t modulus)
{
    Value by = word(modulus);
    Value radix =
        word(static_cast<uint64_t>((common::UInt128{1} << 64) % modulus));
    /* (a negative number is its words' less 2**(64 * count)) */
    Value rest = cell(0);
    store(rest, apply(Binary::And, sign_of(x), word(modulus - 1)));
    for (WordLoop i(b, x.count, WordLoop::Order::Down); i.next();) {
        Value above =
            apply(Binary::Rem, apply(Binary::Mul, load(rest), radix), by);
        Value own = apply(Binary::Rem, load(i.at(x.at)), by);
        store(rest, apply(Binary::Rem, apply(Binary::Add, above, own), by));
    }
    return load(rest);
}

void BigIntegerLowering::rotated(Value out, Words x, uint32_t width, Words by,
                                 bool left)
{
    Value turn = residue(by, width);
    Value back = apply(Binary::Sub, word(width), turn);
    Value one = words(x.count);
    Value other = words(x.count);
    shift(one, x, turn, left);
    shift(other, x, back, !left);
    bitwise(Binary::Or, out, one, other, x.count);
}

/* [impl.clang]: whether the exact result, in as many words as it needs, is
   not what the object pointed to holds of it */
Value BigIntegerLowering::overflows(BuiltinId id, Words x, Words y, Type result,
                                    Value at)
{
    bool held = lowering.is_wide(result);
    uint32_t kept = 1;
    if (held)
        kept = of(at, result).count;
    uint32_t count = std::max(x.count, y.count);
    if (id == BuiltinId::MulOverflow)
        count = x.count + y.count;
    /* (and a word for the sign) */
    count = std::max(count, kept) + 1;
    Value left = words(count);
    Value right = words(count);
    Value exact = words(count);
    widen(left, count, x);
    widen(right, count, y);
    if (id == BuiltinId::MulOverflow)
        multiply(exact, left, right, count);
    else
        (void)sum(exact, left, right, count, id == BuiltinId::SubOverflow);
    Words stored{.at = at,
                 .count = kept,
                 .is_signed =
                     lowering.context.is_signed(result.representation())};
    if (held) {
        b.copy(at, 8, exact, 8, uint64_t{kept} * 8);
        if (lowering.padded_width(result))
            lowering.extend_object(result, at, b);
    } else {
        Scalar to = *lowering.scalar_of(result);
        Value low = b.convert(load(exact), Scalar::U64, to);
        if (lowering.padded_width(result))
            low = lowering.extended(result, low, b);
        b.store({.address = at,
                 .scalar = to,
                 .align = codegen::gen::scalar_size(to)},
                low);
        stored = number(low, result);
    }
    widen(left, count, stored);
    return b.convert(nonzero(differs(exact, left, count)), Scalar::U64,
                     Scalar::Bool);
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
        negate_where(at, x.at, sign_of(x), count);
        return true;
    case VectorOperator::Minimum:
    case VectorOperator::Maximum: {
        Value first = below(x, y);
        if (e.vector_operator() == VectorOperator::Maximum)
            first = below(y, x);
        first = b.compare(Compare::Ne, first, word(0), false);
        for (WordLoop i(b, count); i.next();)
            store(i.at(at),
                  b.select(first, load(i.at(x.at)), load(i.at(y.at))));
        return true;
    }
    case VectorOperator::AddSaturated:
    case VectorOperator::SubtractSaturated:
        break;
    default:
        return false;
    }
    bool adds = e.vector_operator() == VectorOperator::AddSaturated;
    BuiltinId id = BuiltinId::SubOverflow;
    if (adds)
        id = BuiltinId::AddOverflow;
    /* (it passes the end the second operand moves towards) */
    Value upwards = word(0);
    if (adds)
        upwards = word(~uint64_t{0});
    if (x.is_signed)
        upwards = apply(Binary::Xor, upwards, sign_of(y));
    Value passes = overflows(id, x, y, e.type(), at);
    /* (the highest value, or its complement, is all ones up to the sign) */
    uint32_t width = lowering.context.width(e.type().representation());
    uint64_t top = ~uint64_t{0} >> (count * 64 - width);
    if (x.is_signed)
        top >>= 1;
    Value flipped = word(0);
    if (x.is_signed)
        flipped = apply(Binary::Xor, upwards, word(~uint64_t{0}));
    for (WordLoop i(b, count - 1); i.next();)
        store(i.at(at), b.select(passes, upwards, load(i.at(at))));
    Value last = b.offset(at, (int64_t{count} - 1) * 8);
    Value end = apply(Binary::And, upwards, word(top));
    if (x.is_signed)
        end = apply(Binary::Xor, flipped, word(top));
    store(last, b.select(passes, end, load(last)));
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
    if (id == BuiltinId::AddOverflow || id == BuiltinId::SubOverflow ||
        id == BuiltinId::MulOverflow)
        return overflows(id, x, number(values[1], types[1]),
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
    /* ~x, of what the ones are asked: with the width's bits alone */
    Value inverse = words(count);
    bool of_zeros = id == BuiltinId::StdcLeadingOnes ||
                    id == BuiltinId::StdcTrailingOnes ||
                    id == BuiltinId::StdcFirstLeadingZero ||
                    id == BuiltinId::StdcFirstTrailingZero ||
                    id == BuiltinId::StdcCountZeros;
    if (of_zeros) {
        complement(inverse, x.at, count);
        extend(types[0], inverse);
        x.at = inverse;
    }
    Value padding = word(uint64_t{count} * 64 - width);
    Value number_made;
    switch (id) {
    case BuiltinId::Popcountg:
    case BuiltinId::StdcCountOnes:
    case BuiltinId::StdcCountZeros:
        number_made = population(x.at, count);
        break;
    case BuiltinId::StdcHasSingleBit:
        number_made = test(Compare::Eq, population(x.at, count), word(1));
        break;
    case BuiltinId::Clzg:
    case BuiltinId::StdcLeadingZeros:
    case BuiltinId::StdcLeadingOnes:
    case BuiltinId::StdcFirstLeadingZero:
    case BuiltinId::StdcFirstLeadingOne:
    case BuiltinId::StdcBitWidth:
        number_made = apply(Binary::Sub, leading_zeros(x.at, count), padding);
        break;
    case BuiltinId::Ctzg:
    case BuiltinId::StdcTrailingZeros:
    case BuiltinId::StdcTrailingOnes:
    case BuiltinId::StdcFirstTrailingZero:
    case BuiltinId::StdcFirstTrailingOne: {
        Value zeros = trailing_zeros(x.at, count);
        number_made =
            b.select(b.compare(Compare::Gt, zeros, word(width), false),
                     word(width), zeros);
        break;
    }
    case BuiltinId::StdcBitFloor: {
        Value length = apply(Binary::Sub, word(uint64_t{count} * 64),
                             leading_zeros(x.at, count));
        one_bit(out, apply(Binary::Sub, length, word(1)), nonzero(length),
                count);
        return out;
    }
    /* 2**(the length of x - 1), of 0 as of 1; past the width, 0 */
    case BuiltinId::StdcBitCeil: {
        Value less = words(count);
        Value one = words(count);
        widen(one, count, {.at = cell(1), .count = 1, .is_signed = false});
        Value borrow = sum(less, x.at, one, count, true);
        Value length = apply(Binary::Sub, word(uint64_t{count} * 64),
                             leading_zeros(less, count));
        length = b.select(b.convert(borrow, Scalar::U64, Scalar::U32), word(0),
                          length);
        one_bit(out, length, test(Compare::Lt, length, word(width)), count);
        return out;
    }
    case BuiltinId::Bswapg:
    case BuiltinId::Bitreverseg:
        reversed(out, x.at, count, width, id == BuiltinId::Bitreverseg);
        return out;
    case BuiltinId::RotateLeft:
    case BuiltinId::RotateRight:
    case BuiltinId::StdcRotateLeft:
    case BuiltinId::StdcRotateRight: {
        Words by = number(values[1], types[1]);
        bool left =
            id == BuiltinId::RotateLeft || id == BuiltinId::StdcRotateLeft;
        if (object && is_big(types[0])) {
            rotated(out, x, width, by, left);
            extend(call.type(), out);
            return out;
        }
        /* (the count alone is of so many bits: its residue) */
        Value held = words(3);
        widen(held, 3, x);
        Value turned = words(3);
        rotated(turned, {.at = held, .count = 3, .is_signed = false}, width, by,
                left);
        if (!object) {
            Value low = b.convert(load(turned), Scalar::U64,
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
        Value mask = words(count);
        Value one = words(count);
        Value made = words(count);
        widen(mask, count, number(values[1], types[1]));
        widen(one, count, {.at = cell(1), .count = 1, .is_signed = false});
        (void)sum(mask, mask, one, count, true);
        if (id == BuiltinId::IsAligned) {
            bitwise(Binary::And, made, x.at, mask, count);
            number_made = apply(Binary::Xor, any(made, count), word(1));
            break;
        }
        b.copy(made, 8, x.at, 8, uint64_t{count} * 8);
        if (id == BuiltinId::AlignUp)
            (void)sum(made, made, mask, count, false);
        complement(mask, mask, count);
        bitwise(Binary::And, out, made, mask, count);
        extend(call.type(), out);
        return out;
    }
    default:
        lowering.refuse(call.where(), "expr.call",
                        "lowering this builtin of a _BitInt this wide");
        return b.integer(vir::Type::I32, 0);
    }
    /* the counts' own ends */
    Value end = b.compare(Compare::Eq, number_made, word(width), false);
    switch (id) {
    case BuiltinId::Clzg:
    case BuiltinId::Ctzg:
        if (given == 2)
            number_made = b.select(end, load(number(values[1], types[1]).at),
                                   number_made);
        break;
    case BuiltinId::StdcBitWidth:
        number_made = apply(Binary::Sub, word(width), number_made);
        break;
    case BuiltinId::StdcFirstLeadingZero:
    case BuiltinId::StdcFirstLeadingOne:
    case BuiltinId::StdcFirstTrailingZero:
    case BuiltinId::StdcFirstTrailingOne:
        number_made =
            b.select(end, word(0), apply(Binary::Add, number_made, word(1)));
        break;
    default:
        break;
    }
    return b.convert(number_made, Scalar::U64,
                     *lowering.scalar_of(call.type()));
}

} // namespace cplusplus::sema2
