/*
 * lower-arithmetic.cpp: numbers: the operators, their panics and
 * comparisons (reference.expressions.operator-expr).
 *
 * Overflow is checked at -O0 and wraps at -O1 and up, as in rustc's debug
 * and release builds.  A division by zero always panics.
 */
#include <stdio.h>

#include "lower.h"

namespace rust
{

using codegen::gen::scalar_is_signed;
using codegen::gen::scalar_size;
using codegen::gen::scalar_type;

/* "file:line:column", what a panic says of where it is */
Value FunctionLowering::place_text(Location at)
{
    Place place = unit.place_of(unit.outermost_call(at));
    std::array<char, 1024> made{};
    snprintf(made.data(), made.size(), "%s:%u:%u", place.source->path,
             place.line, place.column);
    return text(made.data());
}

void FunctionLowering::panic_if(Value condition, Location at,
                                const char *message)
{
    Label bad = b.label(), good = b.label();
    b.branch_if(condition, bad, good);
    b.place(bad);
    std::array<Value, 2> arguments = {text(message), place_text(at)};
    call_prelude("__panic_text", arguments.data());
    b.place(good);
}

/* x op y as t keeps it, wrapped; overflows, if asked for: whether it did
   not fit */
Value FunctionLowering::integer_arithmetic(Binary op, Type *t, Value x, Value y,
                                           Value *overflows)
{
    Scalar s = scalar_of(*t);
    if (!overflows) {
        Value v = b.binary(op, x, y, t->is_signed, false);
        if (scalar_size(s) < 4)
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

Value FunctionLowering::divide(Operator op, Type *t, Value x, Value y,
                               Location at)
{
    vir::Type kept = scalar_type(scalar_of(*t));
    const char *by_zero = "attempt to divide by zero";
    const char *too_large = "attempt to divide with overflow";
    Binary how = Binary::Div;
    if (op == Operator::Remainder) {
        how = Binary::Rem;
        by_zero = "attempt to calculate the remainder with a divisor of zero";
        too_large = "attempt to calculate the remainder with overflow";
    }
    panic_if(b.compare(Compare::Eq, y, b.integer(kept, 0), false), at, by_zero);
    if (t->is_signed) {
        auto least = static_cast<int64_t>(integer_least(*t));
        Value is_least =
            b.compare(Compare::Eq, x, b.integer(kept, least), true);
        Value is_minus_one =
            b.compare(Compare::Eq, y, b.integer(kept, -1), true);
        panic_if(b.binary(Binary::And, is_least, is_minus_one, false, false),
                 at, too_large);
    }
    return b.binary(how, x, y, t->is_signed, false);
}

Value FunctionLowering::shift(Operator op, Type *t, Value x, Value y,
                              Type *amount, Location at)
{
    Scalar s = scalar_of(*t), by = scalar_of(*amount);
    const char *message = "attempt to shift left with overflow";
    if (op == Operator::ShiftRight)
        message = "attempt to shift right with overflow";
    vir::Type counted = scalar_type(by);
    if (crate.object.is_unoptimized())
        panic_if(b.compare(Compare::Ge, y, b.integer(counted, t->bits), false),
                 at, message);
    /* (only as many bits of the amount count as say how far) */
    y = b.binary(Binary::And, y, b.integer(counted, t->bits - 1), false, false);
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
                                   Type *amount, Location at)
{
    if (operator_shifts(op))
        return shift(op, t, x, y, amount, at);
    bool is_float = t->is(Type::Kind::Float);
    if (op == Operator::Divide || op == Operator::Remainder) {
        if (!is_float)
            return divide(op, t, x, y, at);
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
        return b.binary(Binary::And, x, y, false, false);
    case Operator::Or:
        return b.binary(Binary::Or, x, y, false, false);
    case Operator::Xor:
        return b.binary(Binary::Xor, x, y, false, false);
    default:
        break;
    }
    if (is_float)
        return b.binary(how, x, y, true, false);
    if (!crate.object.is_unoptimized())
        return integer_arithmetic(how, t, x, y, nullptr);
    Value overflows;
    Value v = integer_arithmetic(how, t, x, y, &overflows);
    panic_if(overflows, at, message);
    return v;
}

/* reference.expressions.operator-expr.type-cast.numeric.float-as-int: the
   nearest value there is, and 0 for a NaN */
Value FunctionLowering::float_to_integer(Value v, const Type &from,
                                         const Type &to)
{
    Scalar source = scalar_of(from), s = scalar_of(to);
    vir::Type kept = scalar_type(s), floating = scalar_type(source);
    double past = 1; /* the first power of two that is too large */
    uint32_t bits = to.bits;
    if (to.is_signed)
        bits--;
    for (uint32_t i = 0; i < bits; i++)
        past *= 2;
    double least = 0;
    if (to.is_signed)
        least = -past;
    Value made = b.slot(scalar_size(s), scalar_size(s));
    Label is_low = b.label(), not_low = b.label(), is_high = b.label();
    Label not_high = b.label(), converts = b.label(), end = b.label();
    store_scalar(s, made,
                 b.integer(kept, static_cast<int64_t>(integer_least(to))));
    b.branch_if(b.compare(Compare::Le, v, b.floating(floating, least), true),
                is_low, not_low);
    b.place(is_low);
    b.branch(end);
    b.place(not_low);
    store_scalar(s, made,
                 b.integer(kept, static_cast<int64_t>(integer_greatest(to))));
    b.branch_if(b.compare(Compare::Ge, v, b.floating(floating, past), true),
                is_high, not_high);
    b.place(is_high);
    b.branch(end);
    b.place(not_high);
    store_scalar(s, made, b.integer(kept, 0));
    b.branch_if(b.compare(Compare::Eq, v, v, true), converts, end);
    b.place(converts);
    store_scalar(s, made, b.convert(v, source, s));
    b.place(end);
    return load_scalar(s, made);
}

/* ---- comparisons ---- */

static bool compares_directly(const Type &t)
{
    switch (t.kind) {
    case Type::Kind::Bool:
    case Type::Kind::Character:
    case Type::Kind::Integer:
    case Type::Kind::Float:
    case Type::Kind::Function:
        return true;
    case Type::Kind::Pointer:
        return !t.element->is_unsized();
    default:
        return false;
    }
}

/* reference.expressions.operator-expr.comparison: two references are
   compared by what they lead to */
Value FunctionLowering::equals(Type *t, Value x, Value y, bool is_negated)
{
    Compare how = Compare::Eq;
    if (is_negated)
        how = Compare::Ne;
    if (compares_directly(*t))
        return b.compare(how, x, y, t->is_signed);
    std::array<Value, 2> arguments = {x, y};
    if (t->is(Type::Kind::Reference)) {
        t = t->element;
        if (compares_directly(*t) || t->is(Type::Kind::Reference))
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
    if (compares_directly(*t)) {
        Compare how = Compare::Lt;
        if (op == Operator::LessEqual)
            how = Compare::Le;
        else if (op == Operator::Greater)
            how = Compare::Gt;
        else if (op == Operator::GreaterEqual)
            how = Compare::Ge;
        return b.compare(how, x, y, t->is_signed);
    }
    std::array<Value, 2> arguments = {x, y};
    if (t->is(Type::Kind::Reference)) {
        t = t->element;
        if (compares_directly(*t) || t->is(Type::Kind::Reference))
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
