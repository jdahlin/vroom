/*
 * constant.cpp: integer, bool and char constants evaluated by the compiler
 * (reference.const-eval): array lengths, discriminants, patterns and the
 * initial values of statics.
 */
#include <float.h>
#include <math.h>

#include <array>
#include <limits>

#include "common/checked-arithmetic.h"
#include "program.h"

namespace rust
{

uint64_t integer_wrapped(uint64_t bits, const Type &type)
{
    if (!type.is(Type::Kind::Integer) || type.bits == 64)
        return bits;
    uint64_t low = bits & (~uint64_t{0} >> (64 - type.bits));
    if (type.is_signed && (low >> (type.bits - 1)))
        low |= ~uint64_t{0} << type.bits;
    return low;
}

Type *Program::constant_type(Constant &c)
{
    if (!c.type)
        c.type = convert(*c.annotation, {});
    return c.type;
}

bool Program::known_number(Type *of, Name name, Type *&type, uint64_t &bits,
                           double &floating)
{
    of = TypeTable::known(of);
    type = of;
    if (of->is(Type::Kind::Integer)) {
        if (unit.is_named(name, "MAX")) {
            bits = integer_greatest(*of);
        } else if (unit.is_named(name, "MIN")) {
            bits = integer_least(*of);
        } else if (unit.is_named(name, "BITS")) {
            bits = of->bits;
            type = types.u32;
        } else {
            return false;
        }
        return true;
    }
    if (!of->is(Type::Kind::Float))
        return false;
    bool is_single = of->bits == 32;
    struct FloatRow {
        const char *name;
        double f64, f32;
    };
    static constexpr auto rows = std::to_array<FloatRow>({
        {.name = "MAX", .f64 = DBL_MAX, .f32 = double{FLT_MAX}},
        {.name = "MIN", .f64 = -DBL_MAX, .f32 = -double{FLT_MAX}},
        {.name = "MIN_POSITIVE", .f64 = DBL_MIN, .f32 = double{FLT_MIN}},
        {.name = "EPSILON", .f64 = DBL_EPSILON, .f32 = double{FLT_EPSILON}},
        {.name = "INFINITY", .f64 = HUGE_VAL, .f32 = HUGE_VAL},
        {.name = "NEG_INFINITY", .f64 = -HUGE_VAL, .f32 = -HUGE_VAL},
        {.name = "NAN",
         .f64 = std::numeric_limits<double>::quiet_NaN(),
         .f32 = std::numeric_limits<float>::quiet_NaN()},
    });
    for (const FloatRow &row : rows) {
        if (!unit.is_named(name, row.name))
            continue;
        floating = row.f64;
        if (is_single)
            floating = row.f32;
        return true;
    }
    return false;
}

/* the type e says it has: the checker's where e has been checked (an array's
   length and a discriminant are not); null: a number without one */
Type *Program::stated_type(const Expression &e, const Environment &in)
{
    if (e.type && !TypeTable::known(e.type)->is(Type::Kind::Unknown))
        return TypeTable::known(e.type);
    /* (evaluate refuses what is deeper) */
    if (depth > deepest_constant)
        return nullptr;
    depth++;
    Type *stated = stated_by_kind(e, in);
    depth--;
    if (stated)
        stated = TypeTable::known(stated);
    return stated;
}

Type *Program::stated_by_kind(const Expression &e, const Environment &in)
{
    switch (e.kind) {
    case Expression::Kind::Bool:
        return types.boolean;
    case Expression::Kind::Character:
        return types.character;
    case Expression::Kind::Integer:
        return types.named(e.suffix);
    case Expression::Kind::Path: {
        const Path &path = *e.path;
        if (Constant *c = constant_of_path(path))
            return constant_type(*c);
        if (path.segments.count == 1 && !path.of)
            return nullptr;
        Type *of = type_of_path(path, path.segments.count - 1, in);
        Type *got = nullptr;
        uint64_t bits = 0;
        double floating = 0;
        if (of && known_number(of, path.last().name, got, bits, floating))
            return got;
        return nullptr;
    }
    case Expression::Kind::Cast:
        return convert(*e.annotation, in);
    case Expression::Kind::Block:
        if (e.block->tail)
            return stated_type(*e.block->tail, in);
        return nullptr;
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
        return stated_type(*e.left, in);
    case Expression::Kind::Binary: {
        if (operator_compares(e.op))
            return types.boolean;
        Type *left = stated_type(*e.left, in);
        if (left || operator_shifts(e.op))
            return left;
        return stated_type(*e.right, in);
    }
    default:
        return nullptr;
    }
}

template <class T> static bool calculate(Operator op, T a, T b, uint64_t &bits)
{
    T result = 0;
    bool fits = true;
    switch (op) {
    case Operator::Add:
        fits = common::checked_add(a, b, &result);
        break;
    case Operator::Subtract:
        fits = common::checked_subtract(a, b, &result);
        break;
    case Operator::Multiply:
        fits = common::checked_multiply(a, b, &result);
        break;
    case Operator::Divide:
    case Operator::Remainder:
        /* (the least value over -1) */
        fits = b != 0 && (T(-1) > 0 || b != T(-1) ||
                          common::checked_subtract(T(0), a, &result));
        if (fits && op == Operator::Divide)
            result = a / b;
        else if (fits)
            result = a % b;
        break;
    default:
        break;
    }
    bits = static_cast<uint64_t>(result);
    return fits;
}

template <class T> static bool holds(Operator op, T a, T b)
{
    switch (op) {
    case Operator::Equal:
        return a == b;
    case Operator::NotEqual:
        return a != b;
    case Operator::Less:
        return a < b;
    case Operator::LessEqual:
        return a <= b;
    case Operator::Greater:
        return a > b;
    default:
        return a >= b;
    }
}

Evaluation Program::evaluate_binary(const Expression &e, Type *type,
                                    const Environment &in, uint64_t &bits)
{
    Type *operands = type;
    if (operator_compares(e.op)) {
        operands = stated_type(*e.left, in);
        if (!operands)
            operands = stated_type(*e.right, in);
        if (!operands)
            operands = types.i32;
    }
    Type *amount = operands;
    if (operator_shifts(e.op))
        amount = types.u32;
    uint64_t a = 0, b = 0;
    Evaluation done = evaluate(*e.left, operands, in, a);
    if (done == Evaluation::Done)
        done = evaluate(*e.right, amount, in, b);
    if (done != Evaluation::Done)
        return done;
    if (operator_compares(e.op)) {
        bool result = holds(e.op, a, b);
        if (operands->is_signed)
            result =
                holds(e.op, static_cast<int64_t>(a), static_cast<int64_t>(b));
        bits = uint64_t{result};
        return Evaluation::Done;
    }
    bool fits = true;
    switch (e.op) {
    case Operator::And:
        bits = a & b;
        break;
    case Operator::Or:
        bits = a | b;
        break;
    case Operator::Xor:
        bits = a ^ b;
        break;
    case Operator::ShiftLeft:
    case Operator::ShiftRight:
        fits = b < type->bits;
        if (!fits)
            break;
        bits = a << b;
        if (e.op == Operator::ShiftRight) {
            bits = a >> b;
            if (type->is_signed)
                bits = static_cast<uint64_t>(static_cast<int64_t>(a) >> b);
        }
        bits = integer_wrapped(bits, *type);
        break;
    default:
        if (type->is_signed)
            fits = calculate(e.op, static_cast<int64_t>(a),
                             static_cast<int64_t>(b), bits);
        else
            fits = calculate(e.op, a, b, bits);
        fits = fits && integer_wrapped(bits, *type) == bits;
        break;
    }
    if (!fits)
        return Evaluation::Overflow;
    return Evaluation::Done;
}

Evaluation Program::evaluate(const Expression &e, Type *type,
                             const Environment &in, uint64_t &bits)
{
    bool is_scalar = type->is(Type::Kind::Integer) ||
                     type->is(Type::Kind::Bool) ||
                     type->is(Type::Kind::Character);
    if (!is_scalar || depth > deepest_constant)
        return Evaluation::NotConstant;
    depth++;
    Evaluation done = Evaluation::NotConstant;
    switch (e.kind) {
    case Expression::Kind::Integer:
    case Expression::Kind::Bool:
    case Expression::Kind::Character:
        bits = e.value;
        done = Evaluation::Done;
        if (type->is(Type::Kind::Integer) && bits > integer_greatest(*type))
            done = Evaluation::Overflow;
        break;
    case Expression::Kind::Negate:
        /* (-128 as an i8: 128 is none) */
        if (e.left->kind == Expression::Kind::Integer && type->is_signed) {
            bits = uint64_t{0} - e.left->value;
            done = Evaluation::Done;
            if (e.left->value > uint64_t{0} - integer_least(*type))
                done = Evaluation::Overflow;
            break;
        }
        done = evaluate(*e.left, type, in, bits);
        if (done == Evaluation::Done && bits == integer_least(*type))
            done = Evaluation::Overflow;
        bits = uint64_t{0} - bits;
        break;
    case Expression::Kind::Not:
        done = evaluate(*e.left, type, in, bits);
        if (type->is(Type::Kind::Bool))
            bits ^= 1;
        else
            bits = integer_wrapped(~bits, *type);
        break;
    case Expression::Kind::Binary:
        done = evaluate_binary(e, type, in, bits);
        break;
    case Expression::Kind::Cast: {
        Type *from = stated_type(*e.left, in);
        if (!from)
            from = types.i32;
        done = evaluate(*e.left, from, in, bits);
        bits = integer_wrapped(bits, *type);
        break;
    }
    case Expression::Kind::Block:
        if (e.block->statements.empty() && e.block->tail)
            done = evaluate(*e.block->tail, type, in, bits);
        break;
    case Expression::Kind::Path: {
        const Path &path = *e.path;
        if (Constant *c = constant_of_path(path)) {
            if (!c->is_static && c->value)
                done = evaluate(*c->value, constant_type(*c), {}, bits);
            break;
        }
        if (path.segments.count > 1 || path.of) {
            Type *of = type_of_path(path, path.segments.count - 1, in);
            Type *got = nullptr;
            double floating = 0;
            if (of && known_number(of, path.last().name, got, bits, floating) &&
                got->is(Type::Kind::Integer))
                done = Evaluation::Done;
        }
        break;
    }
    default:
        break;
    }
    depth--;
    return done;
}

Constant *Program::constant_of_path(const Path &path)
{
    if (path.of)
        return nullptr;
    uint32_t segments = path.segments.count;
    Resolved r = unit.resolve(path, segments, Namespace::Value, true);
    if (!r.found || r.next != segments)
        return nullptr;
    return r.found->constant;
}

uint64_t Program::length_of(const Expression &e, const Environment &in)
{
    uint64_t length = 0;
    switch (evaluate(e, types.usize, in, length)) {
    case Evaluation::Done:
        return length;
    case Evaluation::NotConstant:
        unit.unsupported(e.at, "this expression as an array's length");
        return 0;
    case Evaluation::Overflow:
        unit.error(e.at, "E0080", "evaluation of constant value failed");
        return 0;
    }
    return 0;
}

} // namespace rust
