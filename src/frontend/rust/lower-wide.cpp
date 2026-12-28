/*
 * lower-wide.cpp: i128 and u128: two words in memory, the low one first, as
 * VIR has no integer this wide.  A value is the address of memory nothing
 * else writes; what an operation makes is in memory of its own.
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

using codegen::gen::Runtime;
using Words = FunctionBuilder::Words;

Value FunctionLowering::wide_word(Value x, uint32_t i)
{
    constexpr int64_t word = 8;
    return load_scalar(Scalar::U64, b.offset(x, word * i));
}

Words FunctionLowering::open_wide(Value x)
{
    return {.low = wide_word(x, 0), .high = wide_word(x, 1)};
}

Value FunctionLowering::make_wide(Words words)
{
    constexpr uint32_t word = 8;
    Value made = make_slot(2 * word, 2 * word);
    store_scalar(Scalar::U64, made, words.low);
    store_scalar(Scalar::U64, b.offset(made, int64_t{word}), words.high);
    return made;
}

Value FunctionLowering::wide_number(Bits bits)
{
    return make_wide(
        {.low = size_constant(static_cast<uint64_t>(bits)),
         .high = size_constant(static_cast<uint64_t>(bits >> 64))});
}

Value FunctionLowering::wide_compare(Compare how, Type *t, Value x, Value y)
{
    auto [xl, xh] = open_wide(x);
    auto [yl, yh] = open_wide(y);
    if (how == Compare::Eq || how == Compare::Ne) {
        Value differs = combine(Binary::Or, combine(Binary::Xor, xl, yl),
                                combine(Binary::Xor, xh, yh));
        return b.compare(how, differs, size_constant(0), false);
    }
    Compare strict = Compare::Gt;
    if (how == Compare::Lt || how == Compare::Le)
        strict = Compare::Lt;
    Value level = combine(Binary::And, b.compare(Compare::Eq, xh, yh, false),
                          b.compare(how, xl, yl, false));
    return combine(Binary::Or, b.compare(strict, xh, yh, t->is_signed), level);
}

Value FunctionLowering::call_runtime(Runtime helper, List<Type *> parameters,
                                     Type *returned, const Value *arguments)
{
    return call(b.symbol_address(codegen::gen::runtime_reference(helper)),
                parameters, returned, arguments, {}, nullptr);
}

/* (the divisor is not 0) */
Value FunctionLowering::wide_divide(Binary op, Type *t, Value x, Value y)
{
    Runtime helper = Runtime::Udivti3;
    if (op == Binary::Div && t->is_signed)
        helper = Runtime::Divti3;
    else if (op == Binary::Rem && t->is_signed)
        helper = Runtime::Modti3;
    else if (op == Binary::Rem)
        helper = Runtime::Umodti3;
    std::array<Type *, 2> parameters = {t, t};
    std::array<Value, 2> arguments = {x, y};
    return call_runtime(helper, {.items = parameters.data(), .count = 2}, t,
                        arguments.data());
}

/* whether left's and right's sign bits are both set */
Value FunctionLowering::have_signs(Value left, Value right)
{
    return b.compare(Compare::Lt, combine(Binary::And, left, right),
                     size_constant(0), true);
}

/* x op y, wrapped; overflows, if asked for, of +, - and *: whether it did not
   fit */
Value FunctionLowering::wide_arithmetic(Binary op, Type *t, Value x, Value y,
                                        Value *overflows)
{
    if (op == Binary::Div || op == Binary::Rem)
        return wide_divide(op, t, x, y);
    if (op == Binary::Mul)
        return wide_multiply(t, x, y, overflows);
    auto [xl, xh] = open_wide(x);
    auto [yl, yh] = open_wide(y);
    Value low = combine(op, xl, yl), high = combine(op, xh, yh);
    if (op != Binary::Add && op != Binary::Sub)
        return make_wide({.low = low, .high = high});
    /* (a sum less than a part of it was carried from) */
    Value carry = b.compare(Compare::Lt, xl, yl, false);
    if (op == Binary::Add)
        carry = b.compare(Compare::Lt, low, xl, false);
    high = combine(op, high, b.convert(carry, Scalar::U32, Scalar::U64));
    Value made = make_wide({.low = low, .high = high});
    if (!overflows)
        return made;
    if (t->is_signed && op == Binary::Add)
        *overflows = have_signs(combine(Binary::Xor, xh, high),
                                combine(Binary::Xor, yh, high));
    else if (t->is_signed)
        *overflows = have_signs(combine(Binary::Xor, xh, high),
                                combine(Binary::Xor, xh, yh));
    else if (op == Binary::Add)
        *overflows = wide_compare(Compare::Lt, t, made, x);
    else
        *overflows = wide_compare(Compare::Lt, t, x, y);
    return made;
}

/* v without its sign, which is a word of its sign's bits */
Value FunctionLowering::wide_magnitude(Value v, Value sign)
{
    Type *t = types.integer(Type::wide_bits, false);
    Value signs = make_wide({.low = sign, .high = sign});
    Value flipped = wide_arithmetic(Binary::Xor, t, v, signs, nullptr);
    return wide_arithmetic(Binary::Sub, t, flipped, signs, nullptr);
}

Value FunctionLowering::wide_multiply(Type *t, Value x, Value y,
                                      Value *overflows)
{
    auto [xl, xh] = open_wide(x);
    auto [yl, yh] = open_wide(y);
    const Value zero = size_constant(0);
    Value cross = combine(Binary::Add, combine(Binary::Mul, xl, yh),
                          combine(Binary::Mul, xh, yl));
    Value high = combine(Binary::Add, b.multiply_high(xl, yl, false), cross);
    Value made = make_wide({.low = combine(Binary::Mul, xl, yl), .high = high});
    if (!overflows)
        return made;
    if (!t->is_signed) {
        /* it fits if one of the high words is 0, the products with the other
           are one word, and so is the sum */
        Value past = combine(Binary::Or, b.multiply_high(xl, yh, false),
                             b.multiply_high(xh, yl, false));
        Value both =
            combine(Binary::And, b.compare(Compare::Ne, xh, zero, false),
                    b.compare(Compare::Ne, yh, zero, false));
        Value either = combine(Binary::Or, both,
                               b.compare(Compare::Ne, past, zero, false));
        *overflows = combine(Binary::Or, either,
                             b.compare(Compare::Lt, high, cross, false));
        return made;
    }
    /* the numbers without their signs: their product has to fit, and leave
       the bit of the sign as it is meant */
    const Value top = size_constant(63);
    Value x_sign = b.binary(Binary::Shr, xh, top, true, false);
    Value y_sign = b.binary(Binary::Shr, yh, top, true, false);
    Value is_too_large;
    wide_multiply(types.integer(Type::wide_bits, false),
                  wide_magnitude(x, x_sign), wide_magnitude(y, y_sign),
                  &is_too_large);
    Value is_wrong =
        b.compare(Compare::Ne, b.binary(Binary::Shr, high, top, true, false),
                  combine(Binary::Xor, x_sign, y_sign), false);
    is_wrong = combine(Binary::And, is_wrong,
                       wide_compare(Compare::Ne, t, made, number(t, 0)));
    *overflows = combine(Binary::Or, is_too_large, is_wrong);
    return made;
}

/* (a float's value fits: float_to_integer) */
Value FunctionLowering::wide_convert(Value v, Type *from, Type *to)
{
    if (from->is_wide() && to->is_wide())
        return v;
    if (from->is(Type::Kind::Float)) {
        const bool is_single = from->bits == 32;
        Runtime helper = Runtime::Fixunsdfti;
        if (to->is_signed && is_single)
            helper = Runtime::Fixsfti;
        else if (to->is_signed)
            helper = Runtime::Fixdfti;
        else if (is_single)
            helper = Runtime::Fixunssfti;
        return call_runtime(helper, {.items = &from, .count = 1}, to, &v);
    }
    if (to->is(Type::Kind::Float)) {
        const bool is_single = to->bits == 32;
        Runtime helper = Runtime::Floatuntidf;
        if (from->is_signed && is_single)
            helper = Runtime::Floattisf;
        else if (from->is_signed)
            helper = Runtime::Floattidf;
        else if (is_single)
            helper = Runtime::Floatuntisf;
        return call_runtime(helper, {.items = &from, .count = 1}, to, &v);
    }
    if (from->is_wide())
        return b.convert(wide_word(v, 0), Scalar::U64, scalar_of(*to));
    Scalar source = scalar_of(*from);
    if (!codegen::gen::scalar_is_signed(source))
        return make_wide({.low = b.convert(v, source, Scalar::U64),
                          .high = size_constant(0)});
    Value low = b.convert(v, source, Scalar::I64);
    return make_wide(
        {.low = low,
         .high = b.binary(Binary::Shr, low, size_constant(63), true, false)});
}

/* ---- bits, of an integer of any width ---- */

/* how many bits are set, or are 0 before the first or after the last that is
   set: a u32 */
Value FunctionLowering::count_bits(Intrinsic what, Type *t, Value x)
{
    constexpr uint32_t word_bits = 64;
    if (what == Intrinsic::CountOnes && t->is_wide())
        return combine(Binary::Add,
                       count_bits(what, types.usize, wide_word(x, 0)),
                       count_bits(what, types.usize, wide_word(x, 1)));
    std::array<Value, 2> words = {x, {}};
    uint32_t count = 1;
    if (t->is_wide()) {
        count = 2;
        words = {wide_word(x, 0), wide_word(x, 1)};
    } else if (t->bits < word_bits) {
        /* (a bit past the last one ends the count) */
        const uint32_t past = word_bits - t->bits;
        words[0] = b.convert(x, scalar_of(*t), Scalar::U64);
        if (what == Intrinsic::TrailingZeros)
            words[0] = combine(Binary::Or, words[0],
                               size_constant(uint64_t{1} << t->bits));
        else
            words[0] = combine(Binary::Shl, words[0], size_constant(past));
        if (what == Intrinsic::LeadingZeros)
            words[0] = combine(Binary::Or, words[0],
                               size_constant(uint64_t{1} << (past - 1)));
    }
    if (what == Intrinsic::CountOnes)
        return b.convert(b.bits(vir::Op::Popcnt, words[0]), Scalar::U64,
                         Scalar::U32);
    vir::Op op = vir::Op::Ctz;
    if (what == Intrinsic::LeadingZeros) {
        op = vir::Op::Clz;
        std::swap(words[0], words[count - 1]);
    }
    Value made = slot_of(types.u32);
    store_scalar(Scalar::U32, made, b.integer(vir::Type::I32, t->bits));
    Label end = b.label();
    for (uint32_t i = 0; i < count; i++) {
        Label found = b.label(), next = b.label();
        b.branch_if(b.compare(Compare::Eq, words[i], size_constant(0), false),
                    next, found);
        b.place(found);
        Value counted = b.bits(op, words[i], vir::VirInsnFlagNz);
        store_scalar(Scalar::U32, made,
                     b.convert(combine(Binary::Add, counted,
                                       size_constant(i * word_bits)),
                               Scalar::U64, Scalar::U32));
        b.branch(end);
        b.place(next);
    }
    b.place(end);
    return load_scalar(Scalar::U32, made);
}

} // namespace rust

} // extern "C++"
