/*
 * useless.cpp: lints about what is written and does nothing: a comparison whose
 * answer the type gives, a drop() of what has no destructor, and macros and
 * their rules that nothing uses.
 */
#include "flow.h"
#include "lints.h"
#include "macros.h"
#include "unit.h"

#include <utility>

namespace rust
{

/* where the text of e begins: an operator's own place is between its operands */
Location starts_at(const Expression &e)
{
    const Expression *first = &e;
    for (;;) {
        switch (first->kind) {
        case Expression::Kind::Binary:
        case Expression::Kind::LogicalAnd:
        case Expression::Kind::LogicalOr:
        case Expression::Kind::Assign:
        case Expression::Kind::CompoundAssign:
        case Expression::Kind::Cast:
            first = first->left;
            break;
        default:
            return first->at;
        }
    }
}

/* `value op x`, for an x that is at least `least` and at most `greatest` */
static bool says_something(Operator op, Bits value, Bits least, Bits greatest)
{
    switch (op) {
    case Operator::Less:
        return value > least && value <= greatest;
    case Operator::LessEqual:
        return value >= least && value < greatest;
    case Operator::Greater:
        return value >= least && value < greatest;
    case Operator::GreaterEqual:
        return value > least && value <= greatest;
    default:
        return value >= least && value <= greatest;
    }
}

static Operator turned(Operator op)
{
    switch (op) {
    case Operator::Less:
        return Operator::Greater;
    case Operator::LessEqual:
        return Operator::GreaterEqual;
    case Operator::Greater:
        return Operator::Less;
    case Operator::GreaterEqual:
        return Operator::LessEqual;
    default:
        return op;
    }
}

/* n < 0 of a u8: one that no value, or every value, answers with yes */
static void check_comparison(Unit &unit, const Expression &e)
{
    if (!operator_compares(e.op) || !e.left || !e.right)
        return;
    const Expression *number = e.right;
    Operator op = e.op;
    if (e.left->kind == Expression::Kind::Integer) {
        number = e.left;
        op = turned(op);
    }
    if (number->kind != Expression::Kind::Integer || number->is_negated ||
        !number->type || !number->type->is(Type::Kind::Integer))
        return;
    const Type &type = *number->type;
    /* (a signed one's least is less than any that can be written) */
    const Bits greatest = integer_greatest(type);
    bool is_useful = says_something(op, number->value, 0, greatest);
    if (type.is_signed && number->value <= greatest)
        is_useful = says_something(op, number->value + 1, 0, greatest + 1);
    if (!is_useful)
        unit.lint(Lint::UnusedComparisons, starts_at(e),
                  "comparison is useless due to type limits");
}

/* drop(1) and forget(&a) */
static void check_drop(Program &program, const Expression &e)
{
    Unit &unit = program.unit;
    const Type *callee = e.callee;
    if (!callee || !callee->is(Type::Kind::Definition) || !callee->function ||
        e.items.count != 1 || !e.items[0]->type)
        return;
    const Function &f = *callee->function;
    if (!f.module->in_core || f.impl || f.trait ||
        !unit.is_named(f.module->name, "mem"))
        return;
    const bool drops = unit.is_named(f.name, "drop");
    if (!drops && !unit.is_named(f.name, "forget"))
        return;
    /* (`1 => drop(f())`: it makes the arm's value a ()) */
    const Expression &given = *e.items[0];
    if (e.is_arm && (given.kind == Expression::Kind::Call ||
                     given.kind == Expression::Kind::MethodCall))
        return;
    const char *name = "forget";
    if (drops)
        name = "drop";
    Type *type = program.types.resolve(given.type, false);
    if (type->is(Type::Kind::Reference)) {
        Lint lint = Lint::ForgettingReferences;
        if (drops)
            lint = Lint::DroppingReferences;
        unit.lint(lint, starts_at(e),
                  "calls to `std::mem::%s` with a reference instead of an "
                  "owned value does nothing",
                  name);
    } else if (program.is_copy(type)) {
        Lint lint = Lint::ForgettingCopies;
        if (drops)
            lint = Lint::DroppingCopies;
        unit.lint(lint, starts_at(e),
                  "calls to `std::mem::%s` with a value that implements "
                  "`Copy` does nothing",
                  name);
    } else if (drops && type->is(Type::Kind::Adt) &&
               type->adt->module->in_core &&
               unit.is_named(type->adt->name, "ManuallyDrop")) {
        unit.lint(Lint::UndroppedManually, starts_at(e),
                  "calls to `std::mem::drop` with `std::mem::ManuallyDrop` "
                  "instead of the inner value does nothing");
    }
}

void check_useless(Program &program, const Expression &e)
{
    if (e.kind == Expression::Kind::Binary)
        check_comparison(program.unit, e);
    else if (e.kind == Expression::Kind::Call)
        check_drop(program, e);
}

/* (one that only says that it is wrong is not to be used) */
static bool is_refusal(const Unit &unit, const MacroRule &rule)
{
    for (uint32_t i = 0; i + 2 < rule.body.count; i++)
        if (rule.body[i].token.kind == TokenKind::Identifier &&
            unit.is_named(rule.body[i].token.name, "compile_error") &&
            rule.body[i + 1].token.kind == TokenKind::Not &&
            opens(rule.body[i + 2].token.kind))
            return true;
    return false;
}

static bool is_imported(const Unit &unit, const MacroRules &m)
{
    for (const Import *i : unit.imports)
        if (!i->in->in_core && i->path && i->path->segments.count &&
            i->path->last().name == m.name)
            return true;
    return false;
}

static bool is_used(const Unit &unit, const MacroRule &rule)
{
    for (const MacroRule *used : unit.used_rules)
        if (used == &rule)
            return true;
    return false;
}

void check_unused_macros(Unit &unit)
{
    for (const MacroRules *m : unit.own_macros) {
        if (m->is_exported || m->scope->root() != unit.root ||
            unit.text_of(m->name)[0] == '_')
            continue;
        uint32_t used = 0;
        for (const MacroRule &rule : m->rules)
            if (is_used(unit, rule))
                used++;
        if (!used && !is_imported(unit, *m)) {
            unit.lint(Lint::UnusedMacros, m->at,
                      "unused macro definition: `%.*s`",
                      unit.length_of(m->name), unit.text_of(m->name));
            continue;
        }
        for (uint32_t i = 0; used && i < m->rules.count; i++)
            if (!is_used(unit, m->rules[i]) && !is_refusal(unit, m->rules[i]))
                unit.lint(Lint::UnusedMacroRules, m->rules[i].at,
                          "rule #%u of macro `%.*s` is never used", i + 1,
                          unit.length_of(m->name), unit.text_of(m->name));
    }
}

} // namespace rust
