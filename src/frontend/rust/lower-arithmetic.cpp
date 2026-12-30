/*
 * lower-arithmetic.cpp: numbers: the operators, their panics and
 * comparisons (reference.expressions.operator-expr).
 *
 * Overflow is checked at -O0 and wraps at -O1 and up, as in rustc's debug
 * and release builds.  A division by zero always panics.
 */
module;

#include <array>
#include <stdint.h>
#include <stdio.h>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

using codegen::gen::scalar_is_signed;
using codegen::gen::scalar_size;
using codegen::gen::scalar_type;

void FunctionLowering::panic_if(Value condition, const char *message)
{
    Label bad = b.label(), good = b.label();
    b.branch_if(condition, bad, good);
    b.place(bad);
    std::array<Value, 2> arguments = {text(message), location()};
    call_prelude("__panic_text", arguments.data());
    b.place(good);
}

/* what follows is not reached.  The newer library's panic is not caught */
void FunctionLowering::panic_about(const char *before, Type *t,
                                   const char *after)
{
    if (b.is_terminated())
        return;
    OwnedArray<char> message;
    for (; *before; before++)
        message.push_back(*before);
    types.spell_in_crate(t, message);
    for (; *after; after++)
        message.push_back(*after);
    message.push_back('\0');
    const std::array<Value, 2> arguments = {text(message.data()), location()};
    if (unit.has_newer_library)
        call_function(
            types.definition(program.lang_function("panic_nounwind"), {}),
            arguments.data(), {});
    else
        call_prelude("__panic_text", arguments.data());
    if (!b.is_terminated())
        b.trap();
    b.place(b.label());
}

bool FunctionLowering::require_inhabited(Type *t)
{
    if (!program.is_uninhabited(t, 0))
        return true;
    panic_about("attempted to instantiate uninhabited type `", t, "`");
    return false;
}

/* ... unless condition holds, by one of core's functions for it */
void FunctionLowering::panic_unless(Value condition, const char *function,
                                    const Value *arguments)
{
    Label bad = b.label(), good = b.label();
    b.branch_if(condition, good, bad);
    b.place(bad);
    call_function(types.definition(program.lang_function(function), {}),
                  arguments, {});
    if (!b.is_terminated())
        b.trap();
    b.place(good);
}

Value FunctionLowering::number(Type *t, Bits bits)
{
    if (t->is_wide() || t->is_quad())
        return wide_number(bits);
    return b.integer(scalar_type(scalar_of(*t)), static_cast<int64_t>(bits));
}

Value FunctionLowering::compare_numbers(Compare how, Type *t, Value x, Value y)
{
    if (t->is_wide())
        return wide_compare(how, t, x, y);
    if (t->is_quad())
        return quad_compare(how, x, y);
    if (t->is_half())
        return b.compare(how, single_of_half(x), single_of_half(y), true);
    return b.compare(how, x, y, t->is_signed);
}

Value FunctionLowering::single_of_half(Value v)
{
    return call_prelude("__half_to_single", &v);
}

/* v, an f32 or f64, as the nearest f16 */
Value FunctionLowering::half_of_float(Value v, Scalar s)
{
    v = b.convert(v, s, Scalar::F64);
    return call_prelude("__half_of_double", &v);
}

Value FunctionLowering::negate_float(const Type *t, Value v)
{
    if (t->is_quad())
        return quad_with_sign(Binary::Xor, v);
    if (!t->is_half())
        return b.negate(v);
    constexpr int64_t sign = 0x8000;
    return combine(Binary::Xor, v, b.integer(v.type, sign));
}

/* between integers, floats, characters, bools, enums and pointers; not from a
   float to an integer */
Value FunctionLowering::convert_number(Value v, Type *from, Type *to)
{
    if (from == to && (from->is_half() || from->is_quad()))
        return v;
    if (from->is_quad() || to->is_quad())
        return quad_convert(v, from, to);
    if (from->is_half())
        return convert_number(single_of_half(v), types.f32, to);
    /* (an integer that an f64 has not is no f16 either) */
    if (to->is_half())
        return half_of_float(convert_number(v, from, types.f64), Scalar::F64);
    if (from->is_wide() || to->is_wide())
        return wide_convert(v, from, to);
    /* (an enum of one variant is no scalar less) */
    Scalar source = Scalar::Ptr;
    if (form_of(from) == Form::Scalar)
        source = scalar_of(*from);
    return b.convert(v, source, scalar_of(*to));
}

/* x op y as t keeps it, wrapped; overflows, if asked for: whether it did
   not fit */
Value FunctionLowering::integer_arithmetic(Binary op, Type *t, Value x, Value y,
                                           Value *overflows)
{
    if (t->is_wide())
        return wide_arithmetic(op, t, x, y, overflows);
    Scalar s = scalar_of(*t);
    if (!overflows) {
        Value v = b.binary(op, x, y, t->is_signed, false);
        if (scalar_size(s) < 4 && s != Scalar::Bool)
            v = b.convert(v, Scalar::U32, s);
        return v;
    }
    Value stored;
    if (scalar_size(s) == 8) {
        *overflows = b.mixed_overflow(
            op, {.value = x, .is_signed = t->is_signed},
            {.value = y, .is_signed = t->is_signed}, s, stored);
        return stored;
    }
    /* 64 bits hold the exact result (a product of two u32 as an unsigned
       one): it fits if it is its own low part, extended */
    Value wide = b.binary(op, b.convert(x, s, Scalar::I64),
                          b.convert(y, s, Scalar::I64), t->is_signed, false);
    stored = b.convert(wide, Scalar::I64, s);
    *overflows =
        b.compare(Compare::Ne, b.convert(stored, s, Scalar::I64), wide, false);
    return stored;
}

Value FunctionLowering::divide(Operator op, Type *t, Value x, Value y)
{
    const char *by_zero = "attempt to divide by zero";
    const char *too_large = "attempt to divide with overflow";
    Binary how = Binary::Div;
    if (op == Operator::Remainder) {
        how = Binary::Rem;
        by_zero = "attempt to calculate the remainder with a divisor of zero";
        too_large = "attempt to calculate the remainder with overflow";
    }
    panic_if(compare_numbers(Compare::Eq, t, y, number(t, 0)), by_zero);
    if (t->is_signed) {
        Value is_least =
            compare_numbers(Compare::Eq, t, x, number(t, integer_least(*t)));
        Value is_minus_one =
            compare_numbers(Compare::Eq, t, y, number(t, ~Bits{0}));
        panic_if(b.binary(Binary::And, is_least, is_minus_one, false, false),
                 too_large);
    }
    return integer_arithmetic(how, t, x, y, nullptr);
}

Value FunctionLowering::shift(Operator op, Type *t, Value x, Value y,
                              Type *amount)
{
    const char *message = "attempt to shift left with overflow";
    if (op == Operator::ShiftRight)
        message = "attempt to shift right with overflow";
    /* (a negative one is too far too, by its top bits) */
    if (checks_overflow)
        panic_if(compare_numbers(
                     Compare::Ne, amount,
                     integer_arithmetic(
                         Binary::And, amount, y,
                         number(amount,
                                integer_wrapped(~Bits{t->bits - 1u}, *amount)),
                         nullptr),
                     number(amount, 0)),
                 message);
    /* (only as many bits of the amount count as say how far) */
    if (amount->is_wide()) {
        y = wide_word(y, 0);
        amount = types.usize;
    }
    Scalar by = scalar_of(*amount);
    y = b.binary(Binary::And, y, b.integer(scalar_type(by), t->bits - 1), false,
                 false);
    if (t->is_wide())
        return make_wide(b.shift_words(op == Operator::ShiftLeft, t->is_signed,
                                       open_wide(x),
                                       b.convert(y, by, Scalar::I32)));
    Scalar s = scalar_of(*t);
    Scalar same = Scalar::U32;
    if (scalar_size(s) == 8)
        same = Scalar::U64;
    y = b.convert(y, by, same);
    if (op == Operator::ShiftRight)
        return b.binary(Binary::Shr, x, y, t->is_signed, false);
    Value v = b.binary(Binary::Shl, x, y, false, false);
    if (scalar_size(s) < 4)
        v = b.convert(v, Scalar::U32, s);
    return v;
}

Value FunctionLowering::arithmetic(Operator op, Type *t, Value x, Value y,
                                   Type *amount)
{
    if (operator_shifts(op))
        return shift(op, t, x, y, amount);
    /* (an f32 has more than twice the digits: rounding twice is as once) */
    if (t->is_half())
        return half_of_float(arithmetic(op, types.f32, single_of_half(x),
                                        single_of_half(y), types.f32),
                             Scalar::F32);
    bool is_float = t->is(Type::Kind::Float);
    if (op == Operator::Divide || op == Operator::Remainder) {
        if (!is_float)
            return divide(op, t, x, y);
        if (t->is_quad() && op == Operator::Divide)
            return quad_arithmetic(Binary::Div, x, y);
        if (t->is_quad())
            return quad_arithmetic(Binary::Rem, x, y);
        if (op == Operator::Divide)
            return b.binary(Binary::Div, x, y, true, false);
        Scalar s = scalar_of(*t);
        /* (exact in an f64 for an f32 too) */
        std::array<Value, 2> arguments = {b.convert(x, s, Scalar::F64),
                                          b.convert(y, s, Scalar::F64)};
        return b.convert(call_prelude("__remainder", arguments.data()),
                         Scalar::F64, s);
    }
    Binary how = Binary::Add;
    const char *message = "attempt to add with overflow";
    switch (op) {
    case Operator::Subtract:
        how = Binary::Sub;
        message = "attempt to subtract with overflow";
        break;
    case Operator::Multiply:
        how = Binary::Mul;
        message = "attempt to multiply with overflow";
        break;
    case Operator::And:
        return integer_arithmetic(Binary::And, t, x, y, nullptr);
    case Operator::Or:
        return integer_arithmetic(Binary::Or, t, x, y, nullptr);
    case Operator::Xor:
        return integer_arithmetic(Binary::Xor, t, x, y, nullptr);
    default:
        break;
    }
    if (t->is_quad())
        return quad_arithmetic(how, x, y);
    if (is_float)
        return b.binary(how, x, y, true, false);
    if (!checks_overflow)
        return integer_arithmetic(how, t, x, y, nullptr);
    Value overflows;
    Value v = integer_arithmetic(how, t, x, y, &overflows);
    panic_if(overflows, message);
    return v;
}

/* reference.expressions.operator-expr.type-cast.numeric.float-as-int: the
   nearest value there is, and 0 for a NaN */
Value FunctionLowering::float_to_integer(Value v, Type *from, Type *to)
{
    if (from->is_half())
        return float_to_integer(single_of_half(v), types.f32, to);
    if (from->is_quad())
        return quad_convert(v, from, to);
    vir::Type floating = scalar_type(scalar_of(*from));
    double past = 1; /* the first power of two that is too large */
    uint32_t bits = to->bits;
    if (to->is_signed)
        bits--;
    for (uint32_t i = 0; i < bits; i++)
        past *= 2;
    double least = 0;
    if (to->is_signed)
        least = -past;
    Value made = slot_of(to);
    Label is_low = b.label(), not_low = b.label(), is_high = b.label();
    Label not_high = b.label(), converts = b.label(), end = b.label();
    store(to, made, number(to, integer_least(*to)));
    b.branch_if(b.compare(Compare::Le, v, b.floating(floating, least), true),
                is_low, not_low);
    b.place(is_low);
    b.branch(end);
    b.place(not_low);
    store(to, made, number(to, integer_greatest(*to)));
    b.branch_if(b.compare(Compare::Ge, v, b.floating(floating, past), true),
                is_high, not_high);
    b.place(is_high);
    b.branch(end);
    b.place(not_high);
    store(to, made, number(to, 0));
    b.branch_if(b.compare(Compare::Eq, v, v, true), converts, end);
    b.place(converts);
    store(to, made, convert_number(v, from, to));
    b.place(end);
    return load(to, made);
}

Value FunctionLowering::cast_number(Value v, Type *from, Type *to)
{
    if (from->is(Type::Kind::Float) && to->is(Type::Kind::Integer))
        return float_to_integer(v, from, to);
    /* (`N as u8` of a const parameter is an instruction's immediate) */
    uint64_t bits = 0;
    if (is_integer(*from) && is_integer(*to) && !from->is_wide() &&
        !to->is_wide() && b.constant_bits(v, bits))
        return number(to,
                      integer_wrapped(integer_wrapped(Bits{bits}, *from), *to));
    return convert_number(v, from, to);
}

/* ---- comparisons ---- */

static bool compares_directly(Program &program, const Type &t)
{
    switch (t.kind) {
    case Type::Kind::Bool:
    case Type::Kind::Character:
    case Type::Kind::Integer:
    case Type::Kind::Float:
    case Type::Kind::Function:
        return true;
    case Type::Kind::Pointer:
        return !program.unsized_tail(t.element);
    default:
        return false;
    }
}

/* two pointers of an address and a length or a table: by the address, then by
   the other */
Value FunctionLowering::compare_wide(Compare how, Value x, Value y)
{
    const Reached a = open_fat(x), c = open_fat(y);
    const Value left = b.convert(a.address, Scalar::Ptr, Scalar::U64);
    const Value right = b.convert(c.address, Scalar::Ptr, Scalar::U64);
    const Value rest = b.compare(how, a.length, c.length, false);
    if (how == Compare::Ne)
        return b.binary(Binary::Or, b.compare(how, left, right, false), rest,
                        false, false);
    const Value decides =
        b.binary(Binary::And, b.compare(Compare::Eq, left, right, false), rest,
                 false, false);
    if (how == Compare::Eq)
        return decides;
    Compare strictly = Compare::Lt;
    if (how == Compare::Gt || how == Compare::Ge)
        strictly = Compare::Gt;
    return b.binary(Binary::Or, b.compare(strictly, left, right, false),
                    decides, false, false);
}

/* reference.expressions.operator-expr.comparison: two references are
   compared by what they lead to */
Value FunctionLowering::equals(Type *t, Value x, Value y, bool is_negated)
{
    Compare how = Compare::Eq;
    if (is_negated)
        how = Compare::Ne;
    if (compares_directly(program, *t))
        return compare_numbers(how, t, x, y);
    if (t->is(Type::Kind::Pointer))
        return compare_wide(how, x, y);
    std::array<Value, 2> arguments = {x, y};
    if (t->is(Type::Kind::Reference)) {
        t = t->element;
        if (compares_directly(program, *t) || t->is(Type::Kind::Reference) ||
            t->is(Type::Kind::Pointer))
            return equals(t, load(t, x), load(t, y), is_negated);
    } else {
        arguments = {spill(t, x), spill(t, y)};
    }
    if (is_negated && t->is(Type::Kind::Tuple))
        return tuples_differ(t, arguments[0], arguments[1]);
    /* (eq, then ne: a type may have its own of both) */
    return call_function(
        program.method_of(*program.equal_trait, uint32_t{is_negated}, t),
        arguments.data(), {});
}

/* != of tuples, by address: some element's is */
Value FunctionLowering::tuples_differ(Type *t, Value x, Value y)
{
    Value into = slot_of(types.boolean);
    Label done = b.label();
    store_scalar(Scalar::Bool, into, b.integer(vir::Type::I32, 1));
    for (uint32_t i = 0; i < t->arguments.count; i++) {
        Type *element = t->arguments[i];
        auto at =
            static_cast<int64_t>(program.layout_of(t).variants[0][i].offset);
        Label next = b.label();
        Value differ = equals(element, load(element, b.offset(x, at)),
                              load(element, b.offset(y, at)), true);
        b.branch_if(differ, done, next);
        b.place(next);
    }
    store_scalar(Scalar::Bool, into, b.integer(vir::Type::I32, 0));
    b.branch(done);
    b.place(done);
    return load(types.boolean, into);
}

/* <, <=, > or >= */
Value FunctionLowering::compares(Operator op, Type *t, Value x, Value y)
{
    if (compares_directly(program, *t) || t->is(Type::Kind::Pointer)) {
        Compare how = Compare::Lt;
        if (op == Operator::LessEqual)
            how = Compare::Le;
        else if (op == Operator::Greater)
            how = Compare::Gt;
        else if (op == Operator::GreaterEqual)
            how = Compare::Ge;
        if (!compares_directly(program, *t))
            return compare_wide(how, x, y);
        return compare_numbers(how, t, x, y);
    }
    std::array<Value, 2> arguments = {x, y};
    if (t->is(Type::Kind::Reference)) {
        t = t->element;
        if (compares_directly(program, *t) || t->is(Type::Kind::Reference) ||
            t->is(Type::Kind::Pointer))
            return compares(op, t, load(t, x), load(t, y));
    } else {
        arguments = {spill(t, x), spill(t, y)};
    }
    /* partial_cmp, then lt, le, gt, ge in the prelude's PartialOrd */
    uint32_t at =
        1 + static_cast<uint32_t>(op) - static_cast<uint32_t>(Operator::Less);
    return call_function(program.method_of(*program.compare_trait, at, t),
                         arguments.data(), {});
}

} // namespace rust

} // extern "C++"
