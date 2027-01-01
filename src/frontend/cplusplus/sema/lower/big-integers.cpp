/*
 * big-integers.cpp: BigIntegerLowering's values, arithmetic and conversions.
 * The builtins are big-integer-builtins.cpp's.
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include "common/big-integer.h"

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

/* ---- a loop over words ---- */

/* (of 512 bits) */
static constexpr uint32_t unrolled_words = 8;

WordLoop::WordLoop(FunctionBuilder &b, uint32_t count, Order order)
    : b(b), count(count), order(order), unrolled(count <= unrolled_words)
{
    begin();
}

WordLoop::WordLoop(FunctionBuilder &b, const WordLoop &outer)
    : b(b), count(outer.count), first(outer.running), unrolled(outer.unrolled)
{
    if (unrolled)
        count -= outer.pass;
    begin();
}

void WordLoop::begin()
{
    if (unrolled)
        return;
    slot = b.slot(8, 8);
    Value start = b.integer(vir::Type::I64, 0);
    b.store({.address = slot, .scalar = Scalar::U64, .align = 8}, start);
    head = b.label();
    b.branch(head);
    b.place(head);
    running = b.load({.address = slot, .scalar = Scalar::U64, .align = 8});
}

bool WordLoop::next()
{
    if (unrolled) {
        if (begun)
            pass++;
        begun = true;
        return pass < count;
    }
    if (!begun) {
        begun = true;
        return true;
    }
    Value one = b.integer(vir::Type::I64, 1);
    Value following = b.binary(Binary::Add, running, one, false, false);
    b.store({.address = slot, .scalar = Scalar::U64, .align = 8}, following);
    Value end = b.integer(vir::Type::I64, count);
    if (first.id)
        end = b.binary(Binary::Sub, end, first, false, false);
    codegen::gen::Label exit = b.label();
    b.branch_if(b.compare(Compare::Lt, following, end, false), head, exit);
    b.place(exit);
    return false;
}

Value WordLoop::index()
{
    if (unrolled && order == Order::Down)
        return b.integer(vir::Type::I64, int64_t{count} - 1 - pass);
    if (unrolled)
        return b.integer(vir::Type::I64, pass);
    if (order == Order::Down)
        return b.binary(Binary::Sub,
                        b.integer(vir::Type::I64, int64_t{count} - 1), running,
                        false, false);
    return running;
}

Value WordLoop::at(Value object, int64_t further)
{
    if (unrolled) {
        int64_t i = pass;
        if (order == Order::Down)
            i = int64_t{count} - 1 - pass;
        return b.offset(object, (i + further) * 8);
    }
    Value bytes = b.binary(Binary::Shl, index(), b.integer(vir::Type::I64, 3),
                           false, false);
    return b.offset(b.offset(object, bytes), further * 8);
}

/* ---- words ---- */

Value BigIntegerLowering::load(Value at, bool is_volatile)
{
    return b.load({.address = at,
                   .scalar = Scalar::U64,
                   .align = 8,
                   .is_volatile = is_volatile});
}

void BigIntegerLowering::store(Value at, Value value, bool is_volatile)
{
    b.store({.address = at,
             .scalar = Scalar::U64,
             .align = 8,
             .is_volatile = is_volatile},
            value);
}

Value BigIntegerLowering::cell(uint64_t initial)
{
    Value at = b.slot(8, 8);
    store(at, word(initial));
    return at;
}

BigIntegerLowering::Words BigIntegerLowering::of(Value at, Type type) const
{
    uint64_t size = lowering.context.layout(type.atomic_value())->size;
    FundamentalType which = type.atomic_value().representation();
    return {.at = at,
            .count = static_cast<uint32_t>(size / 8),
            .is_signed = lowering.context.is_signed(which)};
}

BigIntegerLowering::Words BigIntegerLowering::number(Value value, Type type)
{
    if (lowering.is_wide(type))
        return of(value, type);
    Scalar scalar = *lowering.scalar_of(type);
    bool is_signed = codegen::gen::scalar_is_signed(scalar);
    Scalar whole = Scalar::U64;
    if (is_signed)
        whole = Scalar::I64;
    Value at = b.slot(8, 8);
    store(at, b.convert(value, scalar, whole));
    return {.at = at, .count = 1, .is_signed = is_signed};
}

Value BigIntegerLowering::sign_of(Words x)
{
    if (!x.is_signed)
        return word(0);
    Value top = load(b.offset(x.at, (int64_t{x.count} - 1) * 8));
    return b.binary(Binary::Shr, top, word(63), true, false);
}

void BigIntegerLowering::extend(Type type, Value at)
{
    uint32_t width =
        lowering.context.width(type.atomic_value().representation());
    if (width % 64 == 0)
        return;
    Words x = of(at, type);
    Value above = word(64 - width % 64);
    Value top = b.offset(at, (int64_t{x.count} - 1) * 8);
    Value value = apply(Binary::Shl, load(top), above);
    store(top, b.binary(Binary::Shr, value, above, x.is_signed, false));
}

void BigIntegerLowering::copy(Type type, Value to, Value from, bool to_volatile,
                              bool from_volatile)
{
    Words x = of(from, type);
    if (!to_volatile && !from_volatile) {
        b.copy(to, 8, from, 8, uint64_t{x.count} * 8);
        return;
    }
    for (WordLoop i(b, x.count); i.next();)
        store(i.at(to), load(i.at(from), from_volatile), to_volatile);
}

/* (what most words are, 0 or all ones, once; then the others) */
void BigIntegerLowering::store_constant(Value at, ConstantValue value,
                                        Type type)
{
    common::BigInteger number =
        lowering.context.big_integer_of(value, type.representation());
    uint32_t count = of(at, type).count;
    uint32_t zeros = 0, ones = 0;
    for (uint32_t i = 0; i < count; i++) {
        zeros += static_cast<uint32_t>(number.word(i) == 0);
        ones += static_cast<uint32_t>(number.word(i) == ~uint64_t{0});
    }
    uint64_t most = 0;
    uint8_t byte = 0;
    if (ones > zeros) {
        most = ~uint64_t{0};
        byte = 0xff;
    }
    if (std::max(zeros, ones) > 1)
        b.fill(at, 8, byte, uint64_t{count} * 8);
    for (uint32_t i = 0; i < count; i++)
        if (number.word(i) != most || std::max(zeros, ones) <= 1)
            store(b.offset(at, int64_t{i} * 8), word(number.word(i)));
}

/* [conv.integral]/3 */
void BigIntegerLowering::widen(Value out, uint32_t count, Words x)
{
    uint32_t held = std::min(count, x.count);
    Value sign = sign_of(x);
    b.copy(out, 8, x.at, 8, uint64_t{held} * 8);
    if (count == held)
        return;
    for (WordLoop i(b, count - held); i.next();)
        store(i.at(out, held), sign);
}

/* ---- arithmetic ---- */

Value BigIntegerLowering::sum(Value out, Value x, Value y, uint32_t count,
                              bool subtracts)
{
    Value carry = cell(0);
    for (WordLoop i(b, count); i.next();) {
        Value left = load(i.at(x));
        Value right = load(i.at(y));
        Value in = load(carry);
        Value whole, first, second;
        if (subtracts) {
            Value apart = apply(Binary::Sub, left, right);
            whole = apply(Binary::Sub, apart, in);
            first = test(Compare::Lt, left, right);
            second = test(Compare::Lt, apart, in);
        } else {
            Value both = apply(Binary::Add, left, right);
            whole = apply(Binary::Add, both, in);
            first = test(Compare::Lt, both, left);
            second = test(Compare::Lt, whole, in);
        }
        store(i.at(out), whole);
        store(carry, apply(Binary::Or, first, second));
    }
    return load(carry);
}

void BigIntegerLowering::negate_where(Value out, Value x, Value mask,
                                      uint32_t count)
{
    /* (x ^ mask) - mask */
    Value carry = cell(0);
    store(carry, apply(Binary::And, mask, word(1)));
    for (WordLoop i(b, count); i.next();) {
        Value in = load(carry);
        Value whole =
            apply(Binary::Add, apply(Binary::Xor, load(i.at(x)), mask), in);
        store(i.at(out), whole);
        store(carry, test(Compare::Lt, whole, in));
    }
}

void BigIntegerLowering::bitwise(Binary op, Value out, Value x, Value y,
                                 uint32_t count)
{
    for (WordLoop i(b, count); i.next();)
        store(i.at(out), apply(op, load(i.at(x)), load(i.at(y))));
}

void BigIntegerLowering::complement(Value out, Value x, uint32_t count)
{
    for (WordLoop i(b, count); i.next();)
        store(i.at(out), apply(Binary::Xor, load(i.at(x)), word(~uint64_t{0})));
}

/* the low words of the product, each word of x times what of y it reaches */
void BigIntegerLowering::multiply(Value out, Value x, Value y, uint32_t count)
{
    Value made = words(count);
    b.fill(made, 8, 0, uint64_t{count} * 8);
    for (WordLoop i(b, count); i.next();) {
        Value factor = load(i.at(x));
        Value row = i.at(made);
        Value carry = cell(0);
        for (WordLoop j(b, i); j.next();) {
            Value other = load(j.at(y));
            Value low = apply(Binary::Mul, factor, other);
            Value first = apply(Binary::Add, load(j.at(row)), low);
            Value in = load(carry);
            Value second = apply(Binary::Add, first, in);
            store(j.at(row), second);
            Value over = apply(Binary::Add, test(Compare::Lt, first, low),
                               test(Compare::Lt, second, in));
            store(carry, apply(Binary::Add,
                               b.multiply_high(factor, other, false), over));
        }
    }
    b.copy(out, 8, made, 8, uint64_t{count} * 8);
}

/* [expr.mul]/4: the magnitudes a bit at a time, then the sign */
void BigIntegerLowering::divide(Value out, Words x, Words y, bool remainder)
{
    uint32_t count = x.count;
    Value sign = sign_of(x);
    Value divisor_sign = sign_of(y);
    /* the dividend, whose place the quotient takes bit by bit */
    Value quotient = words(count);
    Value divisor = words(count);
    Value rest = words(count);
    Value less = words(count);
    negate_where(quotient, x.at, sign, count);
    negate_where(divisor, y.at, divisor_sign, count);
    b.fill(rest, 8, 0, uint64_t{count} * 8);
    Value left = cell(uint64_t{count} * 64);
    codegen::gen::Label head = b.label();
    codegen::gen::Label exit = b.label();
    b.branch(head);
    b.place(head);
    Value shifted = cell(0);
    for (Value half : {quotient, rest})
        for (WordLoop i(b, count); i.next();) {
            Value held = load(i.at(half));
            store(i.at(half),
                  apply(Binary::Or, apply(Binary::Shl, held, word(1)),
                        load(shifted)));
            store(shifted, apply(Binary::Shr, held, word(63)));
        }
    Value borrow = sum(less, rest, divisor, count, true);
    Value keeps = apply(Binary::Sub, word(0), borrow);
    for (WordLoop i(b, count); i.next();) {
        Value now = load(i.at(less));
        Value before = load(i.at(rest));
        store(i.at(rest), apply(Binary::Xor, now,
                                apply(Binary::And,
                                      apply(Binary::Xor, now, before), keeps)));
    }
    store(quotient, apply(Binary::Or, load(quotient),
                          apply(Binary::Xor, borrow, word(1))));
    Value next = apply(Binary::Sub, load(left), word(1));
    store(left, next);
    b.branch_if(b.compare(Compare::Ne, next, word(0), false), head, exit);
    b.place(exit);
    if (remainder)
        negate_where(out, rest, sign, count);
    else
        negate_where(out, quotient, apply(Binary::Xor, sign, divisor_sign),
                     count);
}

/* [expr.shift]: each word from the two it comes of, read from a copy with
   as many words of zeros or of the sign beside it */
void BigIntegerLowering::shift(Value out, Words x, Value by, bool left)
{
    uint32_t count = x.count;
    Value padded = words(2 * count + 1);
    uint32_t held = 0, beside = count;
    Value fill = word(0);
    if (left) {
        held = count + 1;
        beside = 0;
    } else {
        fill = sign_of(x);
    }
    b.copy(b.offset(padded, int64_t{held} * 8), 8, x.at, 8,
           uint64_t{count} * 8);
    for (WordLoop i(b, count + 1); i.next();)
        store(i.at(padded, beside), fill);
    Value whole = apply(Binary::Shr, by, word(6));
    whole = b.select(b.compare(Compare::Gt, whole, word(count), false),
                     word(count), whole);
    Value bytes = apply(Binary::Shl, whole, word(3));
    if (left)
        bytes = apply(Binary::Sub, word(0), bytes);
    Value source = b.offset(b.offset(padded, bytes), int64_t{held} * 8);
    /* (a word is shifted by one, then by the 0 to 63 left of 64) */
    Value bits = apply(Binary::And, by, word(63));
    Value rest = apply(Binary::Xor, bits, word(63));
    Binary shift_here = Binary::Shr;
    Binary shift_there = Binary::Shl;
    int64_t neighbour = 1;
    if (left) {
        shift_here = Binary::Shl;
        shift_there = Binary::Shr;
        neighbour = -1;
    }
    for (WordLoop i(b, count); i.next();) {
        Value here = apply(shift_here, load(i.at(source)), bits);
        Value there =
            apply(shift_there, load(i.at(source, neighbour)), word(1));
        store(i.at(out),
              apply(Binary::Or, here, apply(shift_there, there, rest)));
    }
}

/* ---- comparisons ---- */

Value BigIntegerLowering::differs(Value x, Value y, uint32_t count)
{
    Value all = cell(0);
    for (WordLoop i(b, count); i.next();)
        store(all, apply(Binary::Or, load(all),
                         apply(Binary::Xor, load(i.at(x)), load(i.at(y)))));
    return load(all);
}

Value BigIntegerLowering::any(Value x, uint32_t count)
{
    Value all = cell(0);
    for (WordLoop i(b, count); i.next();)
        store(all, apply(Binary::Or, load(all), load(i.at(x))));
    return nonzero(load(all));
}

/* the borrow of x - y; of signed ones the top words' */
Value BigIntegerLowering::below(Words x, Words y)
{
    Value borrow = cell(0);
    for (WordLoop i(b, x.count - 1); i.next();) {
        Value left = load(i.at(x.at));
        Value right = load(i.at(y.at));
        store(borrow, apply(Binary::Or, test(Compare::Lt, left, right),
                            apply(Binary::And, test(Compare::Eq, left, right),
                                  load(borrow))));
    }
    int64_t top = (int64_t{x.count} - 1) * 8;
    Value left = load(b.offset(x.at, top));
    Value right = load(b.offset(y.at, top));
    Value less = b.convert(b.compare(Compare::Lt, left, right, x.is_signed),
                           Scalar::U32, Scalar::U64);
    return apply(
        Binary::Or, less,
        apply(Binary::And, test(Compare::Eq, left, right), load(borrow)));
}

Value BigIntegerLowering::compare(Compare c, Value x, Value y, Type operands)
{
    Words left = of(x, operands);
    Words right = of(y, operands);
    Value none = word(0);
    switch (c) {
    case Compare::Eq:
    case Compare::Ne:
        return b.compare(c, differs(x, y, left.count), none, false);
    case Compare::Lt:
        return b.compare(Compare::Ne, below(left, right), none, false);
    case Compare::Gt:
        return b.compare(Compare::Ne, below(right, left), none, false);
    case Compare::Le:
        return b.compare(Compare::Eq, below(right, left), none, false);
    default:
        return b.compare(Compare::Eq, below(left, right), none, false);
    }
}

/* ---- operators ---- */

void BigIntegerLowering::operation(BinaryOperator op, Type type, Value out,
                                   Value x, Value y)
{
    Words left = of(x, type);
    uint32_t count = left.count;
    switch (op) {
    case BinaryOperator::Add:
    case BinaryOperator::Subtract:
        (void)sum(out, x, y, count, op == BinaryOperator::Subtract);
        break;
    case BinaryOperator::Multiply:
        multiply(out, x, y, count);
        break;
    case BinaryOperator::Divide:
    case BinaryOperator::Remainder:
        divide(out, left, of(y, type), op == BinaryOperator::Remainder);
        break;
    case BinaryOperator::ShiftLeft:
    case BinaryOperator::ShiftRight:
        shift(out, left, y, op == BinaryOperator::ShiftLeft);
        break;
    case BinaryOperator::BitAnd:
        bitwise(Binary::And, out, x, y, count);
        break;
    case BinaryOperator::BitOr:
        bitwise(Binary::Or, out, x, y, count);
        break;
    default:
        bitwise(Binary::Xor, out, x, y, count);
        break;
    }
}

void BigIntegerLowering::binary(Expression e, Value at)
{
    BinaryOperator op = e.binary_operator();
    Value x = lowering.wide_address(e.left(), b);
    Value y = lowering.wide_address(e.right(), b);
    if (op == BinaryOperator::ShiftLeft || op == BinaryOperator::ShiftRight)
        y = load(number(y, e.right().type()).at);
    operation(op, e.type(), at, x, y);
}

/* ---- conversions ---- */

Value BigIntegerLowering::to_scalar(Value from, Type type, Scalar to)
{
    Words x = of(from, type);
    if (to == Scalar::Bool)
        return b.convert(any(from, x.count), Scalar::U64, Scalar::Bool);
    if (!codegen::gen::scalar_is_float(to))
        return b.convert(load(from), Scalar::U64, to);
    Leading leading = leading_bits(x);
    Value value =
        lowering.wide_to_scalar(leading.object, WideKind::Unsigned128, to, b);
    return scaled(value, to, leading.exponent, leading.sign);
}

void BigIntegerLowering::from_scalar(Value out, Type to, Value value,
                                     Scalar from)
{
    Words made = of(out, to);
    if (codegen::gen::scalar_is_float(from)) {
        from_double(made, b.convert(value, from, Scalar::F64));
        return;
    }
    Scalar whole = Scalar::U64;
    if (codegen::gen::scalar_is_signed(from))
        whole = Scalar::I64;
    Value low = b.slot(8, 8);
    store(low, b.convert(value, from, whole));
    widen(out, made.count,
          {.at = low, .count = 1, .is_signed = whole == Scalar::I64});
}

void BigIntegerLowering::convert(Value out, Type to, Value from, Type type)
{
    WideKind kind = lowering.wide_kind(to);
    WideKind given = lowering.wide_kind(type);
    if (type.is_integral() && to.is_integral()) {
        Words x = of(from, type);
        widen(out, of(out, to).count, x);
        return;
    }
    if (to.is_integral()) {
        Words made = of(out, to);
        if (is_half(given)) {
            from_double(made, b.convert(lowering.half_to_float(from, given,
                                                               Scalar::F32, b),
                                        Scalar::F32, Scalar::F64));
            return;
        }
        /* the 16 bytes of an x87 or a binary128 value */
        Value low = load(from);
        Value high = load(b.offset(from, 8));
        Value mantissa = words(2);
        store(mantissa, low);
        if (given == WideKind::X87) {
            store(b.offset(mantissa, 8), word(0));
            Value exponent = apply(Binary::And, high, word(0x7fff));
            from_floating(made, mantissa,
                          apply(Binary::Sub, exponent, word(16383 + 63)),
                          apply(Binary::And, apply(Binary::Shr, high, word(15)),
                                word(1)));
            return;
        }
        uint64_t point = uint64_t{1} << 48;
        store(b.offset(mantissa, 8),
              apply(Binary::Or, apply(Binary::And, high, word(point - 1)),
                    word(point)));
        Value exponent = apply(Binary::And, apply(Binary::Shr, high, word(48)),
                               word(0x7fff));
        from_floating(made, mantissa,
                      apply(Binary::Sub, exponent, word(16383 + 112)),
                      apply(Binary::Shr, high, word(63)));
        return;
    }
    Leading leading = leading_bits(of(from, type));
    lowering.wide_convert(out, kind, leading.object, WideKind::Unsigned128, b);
    scale_object(out, kind, leading.exponent, leading.sign);
}

/* [conv.fpint]: of the magnitude its 128 leading bits, the last one set
   where one after them is, so that the conversion of these rounds as the
   whole number's does */
BigIntegerLowering::Leading BigIntegerLowering::leading_bits(Words x)
{
    uint32_t count = x.count;
    Value sign = sign_of(x);
    Value magnitude = words(count);
    negate_where(magnitude, x.at, sign, count);
    Words whole{.at = magnitude, .count = count, .is_signed = false};
    Value all = word(uint64_t{count} * 64);
    Value length = apply(Binary::Sub, all, leading_zeros(magnitude, count));
    Value dropped = b.select(b.compare(Compare::Gt, length, word(128), false),
                             apply(Binary::Sub, length, word(128)), word(0));
    Value kept = words(count);
    Value lost = words(count);
    shift(kept, whole, dropped, false);
    shift(lost, whole, apply(Binary::Sub, all, dropped), true);
    Value object = b.slot(16, 16);
    store(object, apply(Binary::Or, load(kept), any(lost, count)));
    store(b.offset(object, 8), load(b.offset(kept, 8)));
    return {.object = object,
            .exponent = dropped,
            .sign = apply(Binary::And, sign, word(1))};
}

/* (the leading bits are 2**127 or more where the exponent is not 0: what no
   power of the type reaches is infinite with its greatest one too) */
Value BigIntegerLowering::scaled(Value value, Scalar to, Value exponent,
                                 Value sign)
{
    uint32_t greatest = 1023;
    uint32_t point = 52;
    uint32_t top = 63;
    if (to == Scalar::F32) {
        greatest = 127;
        point = 23;
        top = 31;
    }
    Value power =
        b.select(b.compare(Compare::Gt, exponent, word(greatest), false),
                 word(greatest), exponent);
    Value bits =
        apply(Binary::Or,
              apply(Binary::Shl, apply(Binary::Add, power, word(greatest)),
                    word(point)),
              apply(Binary::Shl, sign, word(top)));
    Value factor;
    if (to == Scalar::F32)
        factor = b.bitcast(b.convert(bits, Scalar::U64, Scalar::U32),
                           vir::Type::F32);
    else
        factor = b.bitcast(bits, vir::Type::F64);
    return b.binary(Binary::Mul, value, factor, true, false);
}

void BigIntegerLowering::scale_object(Value at, WideKind kind, Value exponent,
                                      Value sign)
{
    if (is_half(kind)) {
        Value value = lowering.half_to_float(at, kind, Scalar::F32, b);
        lowering.half_from_float(at, kind,
                                 scaled(value, Scalar::F32, exponent, sign),
                                 Scalar::F32, b);
        return;
    }
    uint32_t greatest = 16383;
    Value power =
        b.select(b.compare(Compare::Gt, exponent, word(greatest), false),
                 word(greatest), exponent);
    power = apply(Binary::Add, power, word(greatest));
    Value factor = b.slot(16, 16);
    Value high;
    if (kind == WideKind::X87) {
        store(factor, word(uint64_t{1} << 63));
        high = apply(Binary::Or, power, apply(Binary::Shl, sign, word(15)));
    } else {
        store(factor, word(0));
        high = apply(Binary::Or, apply(Binary::Shl, power, word(48)),
                     apply(Binary::Shl, sign, word(63)));
    }
    store(b.offset(factor, 8), high);
    lowering.float_arithmetic(BinaryOperator::Multiply, kind, at, at, factor,
                              b);
}

/* [conv.fpint]/1: a mantissa of two words times 2**shift, truncated */
void BigIntegerLowering::from_floating(Words out, Value mantissa, Value shift_,
                                       Value sign)
{
    Value whole = words(out.count);
    widen(whole, out.count, {.at = mantissa, .count = 2, .is_signed = false});
    Words made{.at = whole, .count = out.count, .is_signed = false};
    Value zero = word(0);
    Value negative = b.compare(Compare::Lt, shift_, zero, true);
    Value down = b.select(negative, apply(Binary::Sub, zero, shift_), zero);
    Value up = b.select(negative, zero, shift_);
    shift(whole, made, down, false);
    shift(whole, made, up, true);
    negate_where(out.at, whole, apply(Binary::Sub, zero, sign), out.count);
}

void BigIntegerLowering::from_double(Words out, Value value)
{
    Value bits = b.bitcast(value, vir::Type::I64);
    uint64_t point = uint64_t{1} << 52;
    Value mantissa = words(2);
    store(mantissa, apply(Binary::Or, apply(Binary::And, bits, word(point - 1)),
                          word(point)));
    store(b.offset(mantissa, 8), word(0));
    Value exponent =
        apply(Binary::And, apply(Binary::Shr, bits, word(52)), word(0x7ff));
    from_floating(out, mantissa, apply(Binary::Sub, exponent, word(1023 + 52)),
                  apply(Binary::Shr, bits, word(63)));
}

/* ---- expressions ---- */

bool BigIntegerLowering::conversion(Expression e, Value at)
{
    Expression operand = e.operand();
    Type from = operand.type();
    if (lowering.is_wide(from)) {
        convert(at, e.type(), lowering.wide_address(operand, b), from);
        return true;
    }
    auto scalar = lowering.scalar_of(from);
    if (!scalar)
        return false;
    from_scalar(at, e.type(), lowering.expression(operand, b), *scalar);
    return true;
}

/* (literals, identities, copies and assignments are wide_value's) */
bool BigIntegerLowering::initialize(Expression e, Value at)
{
    uint32_t count = of(at, e.type()).count;
    switch (e.kind()) {
    case ExpressionKind::Conversion:
        return conversion(e, at);
    case ExpressionKind::Binary:
        binary(e, at);
        return true;
    case ExpressionKind::Unary: {
        Value x = lowering.wide_address(e.operand(), b);
        if (e.unary_operator() == UnaryOperator::Minus)
            negate_where(at, x, word(~uint64_t{0}), count);
        else if (e.unary_operator() == UnaryOperator::Complement)
            complement(at, x, count);
        else
            b.copy(at, 8, x, 8, uint64_t{count} * 8);
        return true;
    }
    default:
        return false;
    }
}

} // namespace cplusplus::sema
} // extern "C++"
