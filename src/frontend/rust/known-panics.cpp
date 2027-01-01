/*
 * known-panics.cpp: the lints arithmetic_overflow and unconditional_panic: an
 * operation whose operands are known, and which does not fit, divides by 0 or
 * reads past an array's end, where the program may come to it.
 *
 * Known are numbers, constants, and what `let` gives a variable that never
 * changes.  A constant of a type parameter is not, nor is what an `if` gives.
 * Where a condition is known, nothing is said of the branch not taken: `if N !=
 * 0 { a / N }` is right for every N.
 */
module;

#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using Kind = Expression::Kind;

class PanicCheck
{
  public:
    PanicCheck(Program &of, const Environment &around)
        : program(of), unit(of.unit), in(around)
    {
    }
    void expression(const Expression *e);
    void block(const Block *b);

  private:
    bool is_fixed(const Expression &e) const;
    /* e's value; false: it is not known */
    bool known(const Expression &e, Bits &bits);
    bool is_condition_known(const Expression &e, bool &holds);
    /* e where the program comes to it only if `comes`; whether it goes on
       behind e */
    bool branch(const Expression *e, bool comes);
    void branches(const Expression &e);
    void match(const Expression &e);
    void parts(const Expression &e);
    void statement(const Statement &s);
    void binary(const Expression &e);
    void require(const Expression &e);
    void overflows(const Expression &e);
    void panics(const Expression &e);

    Program &program;
    Unit &unit;
    const Environment &in;
    bool is_dead = false; /* the program does not come here */
};

bool PanicCheck::is_fixed(const Expression &e) const
{
    switch (e.kind) {
    case Kind::Integer:
        return !e.more().offset;
    case Kind::Float:
    case Kind::Bool:
    case Kind::Character:
        return true;
    case Kind::Negate:
    case Kind::Not:
    case Kind::Cast:
        return is_fixed(*e.left);
    case Kind::Binary:
    case Kind::LogicalAnd:
    case Kind::LogicalOr:
        return !e.callee && is_fixed(*e.left) && is_fixed(*e.right);
    case Kind::Block:
        return !e.is_unsafe && e.block->statements.empty() && e.block->tail &&
               is_fixed(*e.block->tail);
    case Kind::Path:
        if (e.local)
            return e.local->is_known;
        if (e.constant)
            return !e.callee && !e.constant->is_static;
        return e.variant ||
               (e.is_known && !program.constant_parameter(*e.path, in));
    default:
        return false;
    }
}

bool PanicCheck::known(const Expression &e, Bits &bits)
{
    if (!e.type)
        return false;
    /* [64][0] */
    if (e.kind == Kind::Index && e.left->kind == Kind::Array) {
        Bits at = 0;
        return known(*e.right, at) && at < e.left->items.count &&
               known(*e.left->items[static_cast<uint32_t>(at)], bits);
    }
    Type *type = TypeTable::known(e.type);
    return is_number(*type) && is_fixed(e) &&
           program.evaluate(e, type, in, bits) == Evaluation::Done;
}

void PanicCheck::overflows(const Expression &e)
{
    unit.lint(Lint::ArithmeticOverflow, e.at,
              "this arithmetic operation will overflow");
}

void PanicCheck::panics(const Expression &e)
{
    unit.lint(Lint::UnconditionalPanic, e.at,
              "this operation will panic at runtime");
}

void PanicCheck::binary(const Expression &e)
{
    if (e.callee || operator_compares(e.op) || !e.left->type || !e.right->type)
        return;
    const Type *type = TypeTable::known(e.left->type);
    if (!type->is(Type::Kind::Integer) ||
        !TypeTable::known(e.right->type)->is(Type::Kind::Integer))
        return;
    const bool divides =
        e.op == Operator::Divide || e.op == Operator::Remainder;
    Bits by = 0, from = 0;
    if (e.op == Operator::And || e.op == Operator::Or ||
        e.op == Operator::Xor || !known(*e.right, by))
        return;
    if (operator_shifts(e.op)) {
        if (by >= type->bits)
            overflows(e);
        return;
    }
    if (divides && !by) {
        panics(e);
        return;
    }
    if (e.kind != Kind::Binary || !known(*e.left, from))
        return;
    Bits made = 0;
    if (program.evaluate(e, TypeTable::known(e.type), in, made) !=
        Evaluation::Overflow)
        return;
    if (divides)
        panics(e);
    else
        overflows(e);
}

/* e, whose parts have been looked at */
void PanicCheck::require(const Expression &e)
{
    Bits bits = 0;
    if (e.kind == Kind::Binary || e.kind == Kind::CompoundAssign) {
        binary(e);
    } else if (e.kind == Kind::Negate && !e.callee && e.type) {
        /* (a literal's sign is part of it) */
        Type *type = TypeTable::known(e.type);
        if (type->is(Type::Kind::Integer) && e.left->kind != Kind::Integer &&
            known(*e.left, bits) &&
            program.evaluate(e, type, in, bits) == Evaluation::Overflow)
            overflows(e);
    } else if (e.kind == Kind::Index && e.left->type && e.right->type) {
        const Type *of = TypeTable::known(e.left->type);
        while (of->is(Type::Kind::Reference))
            of = TypeTable::known(of->element);
        if (of->is(Type::Kind::Array) &&
            TypeTable::known(of->arguments[0])->is(Type::Kind::Constant) &&
            TypeTable::known(e.right->type)->is_size && known(*e.right, bits) &&
            bits >= of->length)
            panics(e);
    }
}

bool PanicCheck::is_condition_known(const Expression &e, bool &holds)
{
    Bits bits = 0;
    if (!known(e, bits))
        return false;
    holds = bits != 0;
    return true;
}

bool PanicCheck::branch(const Expression *e, bool comes)
{
    const bool before = is_dead;
    is_dead = is_dead || !comes;
    if (e)
        expression(e);
    const bool goes_on = !is_dead;
    is_dead = before;
    return goes_on;
}

void PanicCheck::branches(const Expression &e)
{
    expression(e.left);
    bool holds = false;
    const bool is_known = is_condition_known(*e.left, holds);
    const bool first = branch(e.third, !is_known || holds);
    const bool second = branch(e.right, !is_known || !holds);
    is_dead = is_dead || (!first && !second);
}

void PanicCheck::match(const Expression &e)
{
    expression(e.left);
    /* (which arm of a known value's is not asked) */
    Bits bits = 0;
    bool is_known = known(*e.left, bits), goes_on = is_known;
    for (const Arm &arm : e.arms) {
        bool holds = false;
        if (arm.guard) {
            static_cast<void>(branch(arm.guard, !is_known));
            is_known = is_known || is_condition_known(*arm.guard, holds);
        }
        if (branch(arm.body, !is_known))
            goes_on = true;
    }
    is_dead = is_dead || !goes_on;
}

void PanicCheck::statement(const Statement &s)
{
    if (!s.value)
        return;
    expression(s.value);
    if (s.otherwise) {
        const bool before = is_dead;
        block(s.otherwise);
        is_dead = before;
    }
    if (!s.pattern || s.pattern->kind != Pattern::Kind::Binding ||
        s.pattern->element || !s.pattern->local)
        return;
    Local &local = *s.pattern->local;
    Bits bits = 0;
    local.is_known = !local.is_mutable && !local.is_late &&
                     !s.pattern->by_reference && known(*s.value, bits);
    local.known = bits;
}

void PanicCheck::block(const Block *b)
{
    for (const Statement &s : b->statements)
        statement(s);
    if (b->tail)
        expression(b->tail);
}

void PanicCheck::parts(const Expression &e)
{
    switch (e.kind) {
    case Kind::Block:
        block(e.block);
        return;
    case Kind::If:
        branches(e);
        return;
    case Kind::Match:
        match(e);
        return;
    case Kind::LogicalAnd:
    case Kind::LogicalOr: {
        expression(e.left);
        bool holds = false;
        const bool is_known = is_condition_known(*e.left, holds);
        static_cast<void>(branch(
            e.right, !is_known || holds == (e.kind == Kind::LogicalAnd)));
        return;
    }
    case Kind::Loop:
    case Kind::While:
    case Kind::For: {
        if (e.left)
            expression(e.left);
        bool holds = true;
        if (e.kind == Kind::While)
            is_condition_known(*e.left, holds);
        const bool before = is_dead;
        is_dead = is_dead || !holds;
        block(e.block);
        is_dead = before;
        return;
    }
    case Kind::Closure:
        static_cast<void>(branch(e.left, true));
        return;
    /* (evaluated: an error of its own) */
    case Kind::Constant:
        return;
    default:
        break;
    }
    for (const Expression *part : {e.left, e.right, e.third})
        if (part)
            expression(part);
    for (const Expression *item : e.items)
        expression(item);
    for (const FieldValue &f : e.fields)
        expression(f.value);
}

void PanicCheck::expression(const Expression *e)
{
    parts(*e);
    if (!is_dead)
        require(*e);
    if (e->type && TypeTable::known(e->type)->is(Type::Kind::Never))
        is_dead = true;
}

} // namespace

void check_known_panics(Program &program, const FlowBody &body)
{
    if (!program.unit.is_built)
        return;
    PanicCheck check(program, *body.in);
    /* (one that can be evaluated is) */
    if (body.value && program.is_for_any)
        check.expression(body.value);
    if (body.function && body.function->body)
        check.block(body.function->body);
}

} // namespace rust

} // extern "C++"
