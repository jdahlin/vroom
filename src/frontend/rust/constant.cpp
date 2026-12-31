/*
 * constant.cpp: integer, bool and char constants evaluated by the compiler
 * (reference.const-eval): array lengths, discriminants, patterns and the
 * initial values of statics.
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <float.h>
#include <limits>
#include <math.h>
#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

Bits integer_wrapped(Bits bits, const Type &type)
{
    if (!type.is(Type::Kind::Integer))
        return bits;
    return static_cast<Bits>(common::integer_extend(
        {.bits = type.bits, .is_signed = type.is_signed}, bits));
}

Environment Program::environment_of(const Constant &c)
{
    if (c.function)
        return environment_of(types.definition(c.function, {}));
    return {.module = c.module};
}

Type *Program::constant_type(Constant &c)
{
    if (!c.type)
        c.type = convert(*c.annotation, environment_of(c));
    return c.type;
}

bool Program::known_number(Type *of, Name name, Type *&type, Bits &bits,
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
    constexpr Bits quad_infinity = Bits{0x7fff} << 112;
    constexpr Bits quad_sign = Bits{1} << (Type::wide_bits - 1);
    struct FloatRow {
        const char *name;
        double f64, f32, f16;
        Bits f128;
    };
    static constexpr auto rows = std::to_array<FloatRow>({
        {.name = "MAX",
         .f64 = DBL_MAX,
         .f32 = double{FLT_MAX},
         .f16 = 0x1.ffcp15,
         .f128 = quad_infinity - 1},
        {.name = "MIN",
         .f64 = -DBL_MAX,
         .f32 = -double{FLT_MAX},
         .f16 = -0x1.ffcp15,
         .f128 = quad_sign | (quad_infinity - 1)},
        {.name = "MIN_POSITIVE",
         .f64 = DBL_MIN,
         .f32 = double{FLT_MIN},
         .f16 = 0x1p-14,
         .f128 = Bits{1} << 112},
        {.name = "EPSILON",
         .f64 = DBL_EPSILON,
         .f32 = double{FLT_EPSILON},
         .f16 = 0x1p-10,
         .f128 = Bits{0x3f8f} << 112},
        {.name = "INFINITY",
         .f64 = HUGE_VAL,
         .f32 = HUGE_VAL,
         .f16 = HUGE_VAL,
         .f128 = quad_infinity},
        {.name = "NEG_INFINITY",
         .f64 = -HUGE_VAL,
         .f32 = -HUGE_VAL,
         .f16 = -HUGE_VAL,
         .f128 = quad_sign | quad_infinity},
        {.name = "NAN",
         .f64 = std::numeric_limits<double>::quiet_NaN(),
         .f32 = std::numeric_limits<float>::quiet_NaN(),
         .f16 = std::numeric_limits<double>::quiet_NaN(),
         .f128 = Bits{0xffff} << 111},
    });
    for (const FloatRow &row : rows) {
        if (!unit.is_named(name, row.name))
            continue;
        floating = row.f64;
        if (of->is_quad())
            bits = row.f128;
        if (of->bits == 32)
            floating = row.f32;
        if (of->is_half())
            floating = row.f16;
        return true;
    }
    return false;
}

/* the bits of the f128 that e, a literal or a number of the language's own,
   is */
Bits quad_of(const Expression &e)
{
    if (e.kind == Expression::Kind::Integer)
        return common::softfloat_of_integer(static_cast<common::F128I>(e.value),
                                            false);
    if (e.text.empty())
        return e.value;
    /* (as it is written) */
    OwnedArray<char> digits;
    for (const uint8_t c : e.text)
        if (c != '_')
            digits.push_back(static_cast<char>(c));
    return common::softfloat_parse(digits.data(), digits.size());
}

/* the f16 that is nearest, the even one of two */
uint16_t half_of(double value)
{
    constexpr uint32_t fraction_bits = 52, bias = 1023, half_bias = 15,
                       half_fraction_bits = 10, infinity = 0x7c00,
                       quiet = 0x200, sign_shift = 48, sign_bit = 0x8000;
    constexpr uint64_t one = uint64_t{1} << fraction_bits;
    const auto bits = std::bit_cast<uint64_t>(value);
    const auto sign = static_cast<uint32_t>(bits >> sign_shift & sign_bit);
    const auto exponent = static_cast<uint32_t>(bits >> fraction_bits & 0x7ff);
    const uint64_t fraction = bits & (one - 1);
    uint32_t shift = fraction_bits - half_fraction_bits, made = 0;
    if (exponent == 0x7ff && fraction)
        return static_cast<uint16_t>(sign | infinity | quiet |
                                     fraction >> shift);
    if (exponent > bias + half_bias)
        return static_cast<uint16_t>(sign | infinity);
    if (exponent > bias - half_bias)
        made = (exponent - (bias - half_bias) - 1) << half_fraction_bits;
    else
        shift += bias - half_bias + 1 - exponent;
    if (shift > fraction_bits + 2)
        return static_cast<uint16_t>(sign);
    const uint64_t digits = one | fraction;
    const uint64_t rest = digits & ((uint64_t{1} << shift) - 1);
    const uint64_t middle = uint64_t{1} << (shift - 1);
    made += static_cast<uint32_t>(digits >> shift);
    if (rest > middle || (rest == middle && made & 1))
        made++;
    return static_cast<uint16_t>(sign | made);
}

/* (exact) */
double of_half(uint16_t half)
{
    constexpr uint32_t fraction_bits = 10, most = 31, bias = 15;
    const uint32_t exponent = half >> fraction_bits & most;
    const uint32_t fraction = half & 0x3ff;
    double made = std::numeric_limits<double>::quiet_NaN();
    if (exponent == most && !fraction)
        made = HUGE_VAL;
    else if (!exponent)
        made = ldexp(static_cast<double>(fraction),
                     1 - static_cast<int>(bias + fraction_bits));
    else if (exponent < most)
        made = ldexp(static_cast<double>(fraction | 0x400),
                     static_cast<int>(exponent) -
                         static_cast<int>(bias + fraction_bits));
    if (half & 0x8000)
        return -made;
    return made;
}

/* the type e says it has: the checker's where e has been checked (an array's
   length and a discriminant are not); null: a number without one */
Type *Program::stated_type(const Expression &e, const Environment &in)
{
    if (e.type && !in.is_stale &&
        !TypeTable::known(e.type)->is(Type::Kind::Unknown))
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
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr:
        return types.boolean;
    case Expression::Kind::Character:
        return types.character;
    case Expression::Kind::If:
        if (Type *stated = stated_type(*e.third, in))
            return stated;
        if (e.right)
            return stated_type(*e.right, in);
        return nullptr;
    case Expression::Kind::Integer:
        return types.named(e.suffix);
    case Expression::Kind::Path: {
        const Path &path = *e.path;
        if (path.segments.count == 1)
            if (Type *of = constant_type(path.segments[0].name, in))
                return of;
        if (Constant *c = constant_of_path(path))
            return constant_type(*c);
        AssociatedConstant found;
        if (!associated_constant(path, in, found))
            return nullptr;
        if (found.definition)
            return types.erase(signature_of(found.definition).result);
        return found.type;
    }
    case Expression::Kind::Cast: {
        Type *to = convert(*e.annotation, in);
        /* (A as _) */
        if (TypeTable::known(to)->is_open())
            return nullptr;
        return to;
    }
    case Expression::Kind::Block:
        if (e.block->tail)
            return stated_type(*e.block->tail, in);
        return nullptr;
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
    case Expression::Kind::Constant:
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

/* a op b in t, + to %; false: it does not fit, or there is none */
static bool calculate(Operator op, const Type &t, Bits a, Bits b, Bits &bits)
{
    using common::IntegerOperation;
    IntegerOperation operation = IntegerOperation::Add;
    bool fits = true;
    switch (op) {
    case Operator::Subtract:
        operation = IntegerOperation::Subtract;
        fits = a >= b;
        break;
    case Operator::Multiply:
        operation = IntegerOperation::Multiply;
        fits = !a || b <= integer_greatest(t) / a;
        break;
    case Operator::Divide:
        operation = IntegerOperation::Divide;
        break;
    case Operator::Remainder:
        operation = IntegerOperation::Remainder;
        break;
    default:
        fits = a <= integer_greatest(t) - b;
        break;
    }
    common::IntegerResult made = common::integer_operate(
        operation, {.bits = t.bits, .is_signed = t.is_signed},
        static_cast<SignedBits>(a), static_cast<SignedBits>(b));
    bits = static_cast<Bits>(made.value);
    if (t.is_signed)
        fits = !made.overflowed;
    return fits && !made.trapped;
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
                                    const Environment &in, Bits &bits)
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
    Bits a = 0, b = 0;
    Evaluation done = evaluate(*e.left, operands, in, a);
    if (done == Evaluation::Done)
        done = evaluate(*e.right, amount, in, b);
    if (done != Evaluation::Done)
        return done;
    if (operator_compares(e.op)) {
        bool result = holds(e.op, a, b);
        if (operands->is_signed)
            result = holds(e.op, static_cast<SignedBits>(a),
                           static_cast<SignedBits>(b));
        bits = Bits{result};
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
        bits = a << static_cast<uint32_t>(b);
        if (e.op == Operator::ShiftRight) {
            bits = a >> static_cast<uint32_t>(b);
            if (type->is_signed)
                bits = static_cast<Bits>(static_cast<SignedBits>(a) >>
                                         static_cast<uint32_t>(b));
        }
        bits = integer_wrapped(bits, *type);
        break;
    default:
        fits = calculate(e.op, *type, a, b, bits);
        break;
    }
    if (!fits)
        return Evaluation::Overflow;
    return Evaluation::Done;
}

/* what an `if`, && or || goes on to where its condition or left side is as
   `holds` says; null: nothing */
static const Expression *next_of(const Expression &e, bool holds)
{
    if (e.kind == Expression::Kind::If && holds)
        return e.third;
    if (holds == (e.kind == Expression::Kind::LogicalAnd))
        return e.right;
    return nullptr;
}

const Expression *Program::overflowing(const Expression *e,
                                       const Environment &in)
{
    if (!e || depth > deepest_constant ||
        e->kind == Expression::Kind::Closure) /* (it is not called) */
        return nullptr;
    depth++;
    const Expression *found = overflowing(e->left, in);
    Bits bits = 0;
    switch (e->kind) {
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr:
    case Expression::Kind::If:
        if (!found &&
            evaluate(*e->left, types.boolean, in, bits) == Evaluation::Done)
            found = overflowing(next_of(*e, bits != 0), in);
        break;
    /* (which arm, and whether a loop's body, is not known; an array's length
       is reported by length_of) */
    case Expression::Kind::Repeat:
    case Expression::Kind::Match:
    case Expression::Kind::While:
    case Expression::Kind::Loop:
    case Expression::Kind::For:
        break;
    default:
        for (const Expression *child : {e->right, e->third})
            if (!found)
                found = overflowing(child, in);
        for (const Expression *item : e->items)
            if (!found)
                found = overflowing(item, in);
        for (const FieldValue &f : e->fields)
            if (!found)
                found = overflowing(f.value, in);
        if (!e->block)
            break;
        for (const Statement &s : e->block->statements)
            if (!found)
                found = overflowing(s.value, in);
        if (!found)
            found = overflowing(e->block->tail, in);
        break;
    }
    /* (a panic) */
    if (e->kind == Expression::Kind::Call && e->callee &&
        e->callee->function->result &&
        e->callee->function->result->kind == TypeSyntax::Kind::Never)
        found = e;
    if (!found &&
        (e->kind == Expression::Kind::Binary ||
         e->kind == Expression::Kind::Negate) &&
        evaluate(*e, e->type, in, bits) == Evaluation::Overflow)
        found = e;
    if (!found && e->kind == Expression::Kind::Index && e->right->type &&
        e->left->type && is_past_end(*e, in))
        found = e;
    depth--;
    return found;
}

/* a[i], where both the length and i are known */
bool Program::is_past_end(const Expression &e, const Environment &in)
{
    const Type *of = TypeTable::known(e.left->type);
    const Type *by = TypeTable::known(e.right->type);
    if (!of->is(Type::Kind::Array) || !by->is_size ||
        !TypeTable::known(of->arguments[0])->is(Type::Kind::Constant))
        return false;
    Bits bits = 0;
    return evaluate(*e.right, types.usize, in, bits) == Evaluation::Done &&
           bits >= of->length;
}

Location Program::failure_place(Location whole)
{
    const Location found = std::exchange(failed_at, {});
    if (!found.at)
        return whole;
    return found;
}

Evaluation Program::evaluate(const Expression &e, Type *type,
                             const Environment &in, Bits &bits)
{
    bool is_scalar = type->is(Type::Kind::Integer) ||
                     type->is(Type::Kind::Bool) ||
                     type->is(Type::Kind::Character);
    if (!is_scalar || depth > deepest_constant)
        return Evaluation::NotConstant;
    if (!depth)
        failed_at = {};
    depth++;
    Evaluation done = Evaluation::NotConstant;
    switch (e.kind) {
    case Expression::Kind::Integer:
    case Expression::Kind::Bool:
    case Expression::Kind::Character:
        bits = e.value;
        done = Evaluation::Done;
        /* (without a module it is of a body, which is checked) */
        if (e.more().offset && in.module)
            bits = offset_of(*e.more().offset, in);
        if (type->is(Type::Kind::Integer) && e.may_overflow)
            bits = integer_wrapped(bits, *type);
        else if (type->is(Type::Kind::Integer) &&
                 bits > integer_greatest(*type))
            done = Evaluation::Overflow;
        break;
    case Expression::Kind::Negate:
        /* (-128 as an i8: 128 is none) */
        if (e.left->kind == Expression::Kind::Integer && type->is_signed) {
            bits = Bits{0} - e.left->value;
            done = Evaluation::Done;
            if (e.left->value > Bits{0} - integer_least(*type))
                done = Evaluation::Overflow;
            break;
        }
        done = evaluate(*e.left, type, in, bits);
        if (done == Evaluation::Done && bits == integer_least(*type))
            done = Evaluation::Overflow;
        bits = Bits{0} - bits;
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
        uint32_t variant = 0;
        if (Adt *a = enum_of_path(*e.left, variant)) {
            done = number_of_variant(*a, variant, number_of(*a, types), bits);
            bits = integer_wrapped(bits, *type);
            break;
        }
        if (e.left->kind == Expression::Kind::Float &&
            type->is(Type::Kind::Integer) && e.left->floating < 1e18) {
            bits = std::min(Bits{static_cast<uint64_t>(e.left->floating)},
                            integer_greatest(*type));
            done = Evaluation::Done;
            break;
        }
        Type *from = stated_type(*e.left, in);
        if (!from)
            from = types.i32;
        done = evaluate(*e.left, from, in, bits);
        bits = integer_wrapped(bits, *type);
        break;
    }
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr:
    case Expression::Kind::If:
        done = evaluate(*e.left, types.boolean, in, bits);
        if (done != Evaluation::Done)
            break;
        if (e.has_constant_block) {
            done = Evaluation::NotConstant;
            break;
        }
        if (const Expression *next = next_of(e, bits != 0))
            done = evaluate(*next, type, in, bits);
        else if (e.kind == Expression::Kind::If)
            done = Evaluation::NotConstant;
        break;
    case Expression::Kind::Constant:
        done = evaluate(*e.left, type, in, bits);
        break;
    case Expression::Kind::Block:
        if (e.block->statements.empty() && e.block->tail)
            done = evaluate(*e.block->tail, type, in, bits);
        break;
    case Expression::Kind::Path: {
        const Path &path = *e.path;
        /* (a const parameter, in a body that is checked) */
        if (e.is_known && !in.module) {
            bits = e.value;
            done = Evaluation::Done;
            break;
        }
        if (!in.is_stale && e.local && e.local->is_known) {
            bits = e.local->known;
            done = Evaluation::Done;
            break;
        }
        if (Type *parameter = constant_parameter(path, in)) {
            parameter = types.erase(parameter);
            if (parameter->is(Type::Kind::Constant) && is_number(*type)) {
                bits = integer_wrapped(TypeTable::bits_of(*parameter), *type);
                done = Evaluation::Done;
                break;
            }
            uses_parameter = true;
        }
        /* (what the checker found: a T of the function's is not in `in`) */
        if (!in.is_stale && e.is_known) {
            bits = e.value;
            done = Evaluation::Done;
            break;
        }
        if (!in.is_stale && e.callee && e.constant) {
            done = evaluate_associated(e.callee, bits);
            break;
        }
        if (Constant *c = constant_of_path(path)) {
            done = evaluate_constant(*c, bits);
            break;
        }
        AssociatedConstant found;
        if (!associated_constant(path, in, found))
            break;
        FoundImpl impl;
        if (found.definition) {
            done = evaluate_associated(found.definition, bits);
            if (done != Evaluation::NotConstant)
                break;
            const TraitRef from = environment_of(found.definition).trait;
            if (from && !found.definition->function->impl &&
                find_impl(from, false, impl) == Match::Several) {
                unit.error(path.last().at, "E0283",
                           "type annotations needed: several impls have the "
                           "constant");
                done = Evaluation::Done;
            }
        } else if (found.type->is(Type::Kind::Integer)) {
            bits = found.bits;
            done = Evaluation::Done;
        }
        break;
    }
    default:
        break;
    }
    if (done == Evaluation::Overflow && !failed_at.at)
        failed_at = first_place(e);
    depth--;
    return done;
}

/* the enum whose variant without fields e names */
Adt *Program::enum_of_path(const Expression &e, uint32_t &variant)
{
    if (e.kind != Expression::Kind::Path || e.path->of ||
        e.path->segments.count < 2)
        return nullptr;
    const uint32_t segments = e.path->segments.count - 1;
    const Resolved r = unit.resolve(*e.path, segments, Namespace::Type, true);
    if (!r.found || r.next != segments || !r.found->adt ||
        !r.found->adt->is_enum)
        return nullptr;
    for (const Variant &v : r.found->adt->variants)
        if (v.name == e.path->last().name && v.fields.empty()) {
            variant = v.index;
            return r.found->adt;
        }
    return nullptr;
}

Constant *Program::constant_of_path(const Path &path)
{
    if (path.of)
        return nullptr;
    uint32_t segments = path.segments.count;
    Resolved r = unit.resolve(path, segments, Namespace::Value, true);
    if (!r.found || r.next != segments || !r.found->constant ||
        r.found->constant->function)
        return nullptr;
    return r.found->constant;
}

/* the constant that is f's value, with the arguments s gives it */
Type *Program::constant_definition(Function *f, List<Type *> outer,
                                   const PathSegment &s, const Environment &in)
{
    if (f->generics.empty())
        return types.definition(f, outer);
    OwnedArray<Type *> arguments;
    for (Type *argument : outer)
        arguments.push_back(argument);
    for (uint32_t i = 0; i < f->generics.count; i++) {
        if (i < s.arguments.count)
            arguments.push_back(convert_argument(
                *s.arguments[i], f->generics[i], in,
                constant_kind(
                    f->generics[i], f->generics,
                    {.items = arguments.data() + outer.count, .count = i})));
        else
            arguments.push_back(types.unknown());
    }
    return types.definition(f, unit.pool.list(arguments));
}

/* an item's, `const N<T>: usize = 1;` */
Type *Program::generic_constant(const Path &path, const Environment &in)
{
    if (path.of)
        return nullptr;
    const uint32_t segments = path.segments.count;
    const Resolved r = unit.resolve(path, segments, Namespace::Value, true);
    if (!r.found || r.next != segments || !r.found->constant ||
        !r.found->constant->function)
        return nullptr;
    /* (`use Trait::N`: of which type is not said, only found in a body) */
    if (r.found->constant->function->trait && !in.allows_unknown) {
        unit.error(path.last().at, "E0223", "ambiguous associated constant");
        return nullptr;
    }
    return constant_definition(r.found->constant->function, {}, path.last(),
                               in);
}

Evaluation Program::evaluate_associated(Type *definition, Bits &bits)
{
    /* (one that is still being looked for) */
    definition = types.erase(types.resolve(definition, false));
    Type *own = implementation_of(definition);
    if (!own || !read_value(unit, *own->function->constant))
        return Evaluation::NotConstant;
    if (own->arguments.empty())
        return evaluate_constant(*own->function->constant, bits);
    Type *type = TypeTable::known(signature_of(own).result);
    /* (in a trait, Self::N is the trait's, whatever else the type has) */
    GenericScope *outer = scope;
    Environment in = environment_of(with_parameters(own));
    in.is_stale = !own->arguments.empty();
    Evaluation done = evaluate(*own->function->constant->value, type, in, bits);
    scope = outer;
    if (done == Evaluation::NotConstant)
        return run_associated(own, type, bits);
    return done;
}

void Program::add_candidate(const Constant &c, const TraitRef &from,
                            const PathSegment &s, const Environment &in,
                            OwnedArray<const Trait *> &found,
                            AssociatedConstant &out)
{
    found.push_back(from.trait);
    if (!out.definition || nearest_of(found, in) == from.trait)
        out.definition = constant_definition(c.function, from.arguments, s, in);
}

bool Program::associated_constant(Type *of, const PathSegment &s,
                                  const Environment &in,
                                  AssociatedConstant &out)
{
    const Name name = s.name;
    Constant *first = unit.entry(name).first_constant;
    OwnedArray<const Trait *> found;
    if (TypeTable::known(of)->is(Type::Kind::Parameter))
        for (const Constant *c = first; c; c = c->same_name) {
            if (!c->function->trait)
                continue;
            TraitRef from = open_ref(*c->function->trait, of);
            const Bound *by = nullptr;
            if (match_bounds(from, true, by) != Match::None)
                add_candidate(*c, from, s, in, found, out);
        }
    if (out.definition) {
        if (!nearest_of(found, in))
            unit.error(s.at, "E0034", "multiple applicable items in scope");
        return true;
    }
    if (known_number(of, name, out.type, out.bits, out.floating))
        return true;
    for (const Constant *c = first; c; c = c->same_name) {
        Impl *i = c->function->impl;
        List<Type *> arguments;
        if (!i || i->trait_path || !match_self(*i, of, arguments))
            continue;
        out.definition = constant_definition(c->function, arguments, s, in);
        return true;
    }
    for (const Constant *c = first; c; c = c->same_name) {
        if (!c->function->trait)
            continue;
        TraitRef from = open_ref(*c->function->trait, of);
        if (is_in_scope(*c->function->trait, in) &&
            satisfies(from, true) != Match::None) {
            const Module *names = in.block;
            if (!names)
                names = in.module;
            if (names && !names->in_core)
                unit.use_trait(names, *c->function->trait);
            add_candidate(*c, from, s, in, found, out);
        }
    }
    if (out.definition && !nearest_of(found, in))
        unit.error(s.at, "E0034", "multiple applicable items in scope");
    return out.definition != nullptr;
}

bool Program::associated_constant(const Path &path, const Environment &in,
                                  AssociatedConstant &out)
{
    const Name name = path.last().name;
    uint32_t segments = path.segments.count;
    out.definition = generic_constant(path, in);
    if (out.definition)
        return true;
    if (!path.as_trait) {
        if (segments < 2 && !path.of)
            return false;
        Type *of = type_of_path(path, segments - 1, in);
        return of && associated_constant(of, path.last(), in, out);
    }
    if (segments != 1)
        return false;
    TraitRef from = convert_trait(*path.as_trait, convert(*path.of, in), in,
                                  in.allows_unknown);
    if (!from)
        return false;
    for (const Constant *c : from.trait->constants)
        if (c->name == name)
            out.definition = constant_definition(c->function, from.arguments,
                                                 path.last(), in);
    return out.definition != nullptr;
}

/* whether e, a type's constant, is of a generic parameter; open: one that is
   not known yet */
bool Program::is_generic(const Expression &e, const Environment &in,
                         bool open) const
{
    bool is = false;
    TokenKind before = TokenKind::End;
    for (const Token &t : e.more().written) {
        const bool is_first =
            before != TokenKind::PathSeparator && before != TokenKind::Dot;
        before = t.kind;
        if (t.kind == TokenKind::SelfType && in.self) {
            const Type *self = TypeTable::known(in.self);
            is = is || self->has_unknown ||
                 (!open &&
                  (in.outer.count || self->has_parameter ||
                   (!in.outer.lifetimes.empty() && self->is(Type::Kind::Adt) &&
                    !self->adt->generics.lifetimes.empty())));
        }
        if (t.kind != TokenKind::Identifier || !is_first)
            continue;
        /* (a function's own arguments are there before its generics are:
           Program::environment_of) */
        const uint32_t count =
            std::min(in.arguments.count, in.outer.count + in.inner.count);
        for (uint32_t i = 0; i < count; i++) {
            const Generic *g = nullptr;
            if (i < in.outer.count)
                g = &in.outer[i];
            else
                g = &in.inner[i - in.outer.count];
            is = is ||
                 (g->name == t.name &&
                  (!open || TypeTable::known(in.arguments[i])->has_unknown));
        }
    }
    return is;
}

bool Program::names_constant(const Expression &e, const Environment &in) const
{
    bool names = false;
    for (const Token &t : e.more().written)
        for (const Generics *generics : {&in.outer, &in.inner})
            for (const Generic &g : *generics)
                names = names || (g.constant && g.name == t.name &&
                                  t.kind == TokenKind::Identifier);
    return names;
}

/* rustc's const_evaluatable_unchecked: a repeat's count may be of a type
   parameter.  Its value is known where what the parameter stands for is;
   for any type it is taken to be 0 */
Type *Program::repeat_of(Expression &e, const Environment &asked)
{
    if (!asked.module || asked.module->root()->has_generic_constants ||
        !is_generic(e, asked, false) || names_constant(e, asked))
        return length_of(e, asked);
    if (is_for_any || (scope && scope->is_for_any))
        return types.constant(types.usize, 0);
    Environment in = asked;
    OwnedArray<Type *> known;
    for (Type *argument : in.arguments)
        known.push_back(types.erase(argument));
    in.arguments = {.items = known.data(), .count = known.size()};
    if (in.self)
        in.self = types.erase(in.self);
    Bits value = 0;
    const Evaluation done = evaluate_whole(e, types.usize, in, value);
    if (done == Evaluation::Done)
        return types.constant(types.usize, value);
    if (done == Evaluation::NotConstant)
        unit.unsupported(e.at, "this expression as an array's length");
    else
        unit.error(failure_place(e.at), "E0080",
                   "evaluation of constant value failed");
    return types.unknown();
}

/* rustc's direct constants (gca_min_const_items): what a type's constant is
   made of is part of the type, not the value of a body, but for a `const {}` */
bool Program::is_direct(const Expression &e)
{
    const Expression *whole = &e;
    while (whole->kind == Expression::Kind::Block &&
           whole->block->statements.empty() && whole->block->tail)
        whole = whole->block->tail;
    return whole->is_of_type;
}

/* e says no other type than `of`; reported otherwise */
bool Program::is_stated_as(const Expression &e, Type *of, const Environment &in)
{
    Type *stated = stated_type(e, in);
    if (!stated || stated == of || stated->is(Type::Kind::Never))
        return true;
    Spelled wanted(types, of), given(types, stated);
    if (is_direct(e))
        unit.error(e.at, nullptr, "the constant is not of type `%s`",
                   wanted.c_str());
    else
        unit.error(e.at, "E0308", "mismatched types: expected `%s`, found `%s`",
                   wanted.c_str(), given.c_str());
    return false;
}

Type *Program::constant_of(Expression &e, Type *of, const Environment &asked)
{
    Module *where = asked.module;
    if (!where)
        where = unit.root;
    Environment in = asked;
    in.module = where;
    if (e.is_complex) {
        unit.hushed++;
        return types.unknown();
    }
    if (const auto found = constants_found.find(&e);
        found != constants_found.end() && found->second.of == of)
        return found->second.value;
    const Type *const wanted_type = of;
    const Expression *named = &e;
    uint32_t braces = 0;
    while (named->kind == Expression::Kind::Block &&
           named->block->statements.empty() && named->block->tail) {
        named = named->block->tail;
        braces++;
    }
    /* (`[x; _]`: as in a type) */
    if (named->kind == Expression::Kind::Path && !named->path->of &&
        named->path->segments.count == 1 &&
        unit.is_named(named->path->last().name, "_"))
        return types.unknown();
    /* (core has parameters that are of an enum: a variant's number) */
    if (of->is(Type::Kind::Adt) && of->adt->is_enum &&
        of->adt->module->in_core && named->kind == Expression::Kind::Path) {
        const Path &path = *named->path;
        if (path.segments.count > 1 &&
            type_of_path(path, path.segments.count - 1, in) == of)
            for (uint32_t i = 0; i < of->adt->variants.count; i++)
                if (of->adt->variants[i].name == path.last().name)
                    return types.constant(of, i);
    }
    if (named->kind == Expression::Kind::Path)
        if (Type *t = constant_parameter(*named->path, in)) {
            /* (`{ { N } }`: only one block is no body) */
            if (braces > 1 && !where->root()->has_generic_constants) {
                unit.error(named->at, nullptr,
                           "generic parameters may not be used in const "
                           "operations");
                return types.unknown();
            }
            const Name name = named->path->segments[0].name;
            if (Type *stated = constant_type(name, in))
                if (is_number(*stated) && is_number(*of) && stated != of) {
                    const Spelled wanted(types, of);
                    if (unit.quiet || unit.is_first(e.at, "constant's type"))
                        unit.error(e.at, nullptr,
                                   "the constant `%.*s` is not of type `%s`",
                                   unit.length_of(name), unit.text_of(name),
                                   wanted.c_str());
                    else
                        unit.hushed++;
                    return types.unknown();
                }
            return t;
        }
    OwnedArray<Type *> known;
    /* (`const { N }`: a body still sees none of them) */
    const Module &root = *where->root();
    const bool sees_none = !root.has_generic_constants ||
                           (named->kind == Expression::Kind::Constant &&
                            unit.has_feature(root, "gca_min_const_items") &&
                            !unit.has_feature(root, "generic_const_exprs") &&
                            !unit.has_feature(root, "gca_const_items"));
    if (sees_none) {
        if (is_generic(e, in, false)) {
            unit.error(e.at, nullptr,
                       "generic parameters may not be used in const "
                       "operations");
            return types.unknown();
        }
    } else {
        /* (nothing is known of what is for any type: what is asked of the
           constant is taken to hold) */
        const bool is_any = is_for_any || (scope && scope->is_for_any);
        if (is_generic(e, in, !is_any)) {
            has_open_constants = true;
            Type *result = types.unknown();
            if (is_any || matching)
                return result;
            in.arguments =
                unit.pool.list(in.arguments.items, in.arguments.count);
            open_constants.push_back(
                {.e = &e, .of = of, .in = in, .result = result});
            return result;
        }
        /* (evaluated for what the parameters stand for) */
        for (Type *argument : in.arguments)
            known.push_back(types.erase(argument));
        in.arguments = {.items = known.data(), .count = known.size()};
        if (in.self)
            in.self = types.erase(in.self);
    }
    if (of->is(Type::Kind::Unknown))
        if (Type *stated = stated_type(*named, in))
            if (!stated->is_open())
                of = stated;
    if (!is_number(*of) && (!of->is(Type::Kind::Unknown) ||
                            (named->kind != Expression::Kind::Integer &&
                             where->root()->has_generic_constants))) {
        if (Type *t = constant_of_parts(e, of, in))
            return t;
        return types.unknown();
    }
    if (!is_stated_as(*named, of, in))
        return types.unknown();
    /* (`where [u8; I::N]: Sized`: what is known of I is asked to find it) */
    for (const Finding *f = finding; f; f = f->next) {
        bool is_same = f->e == &e && f->arguments.count == in.arguments.count;
        for (uint32_t i = 0; is_same && i < in.arguments.count; i++)
            is_same = f->arguments[i] == in.arguments[i];
        if (is_same)
            return types.unknown();
    }
    const Finding now{.e = &e, .arguments = in.arguments, .next = finding};
    finding = &now;
    uses_parameter = false;
    Bits value = 0;
    const uint32_t failures = unit.failures();
    Evaluation done = evaluate_whole(e, of, in, value);
    finding = now.next;
    if (done == Evaluation::Done && unit.failures() != failures)
        return types.unknown();
    if (uses_parameter) {
        unit.error(e.at, nullptr,
                   "generic parameters may not be used in const operations");
        return types.unknown();
    }
    switch (done) {
    case Evaluation::Done: {
        Type *result = types.constant(of, value);
        if (sees_none && named->kind != Expression::Kind::Integer)
            constants_found[&e] = {.of = wanted_type, .value = result};
        return result;
    }
    case Evaluation::NotConstant:
        unit.unsupported(e.at, "this expression as a type's constant");
        break;
    case Evaluation::Overflow:
        unit.error(failure_place(e.at), "E0080",
                   "evaluation of constant value failed");
        break;
    }
    return types.unknown();
}

} // namespace rust

} // extern "C++"
