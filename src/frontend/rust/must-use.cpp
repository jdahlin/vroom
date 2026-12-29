/*
 * must-use.cpp: the lint unused_must_use: a statement `a;` whose value is not
 * to be thrown away, by its type, the function it is of or its operator
 * (reference.attributes.diagnostics.must_use).  And must_not_suspend: what a
 * coroutine has where it stops, by its type.
 */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string_view>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

enum class Need : uint8_t {
    None,
    Trivial, /* it has one value or none: whether it is used says nothing */
    Reported,
};

/* what is written around the name of the type that is to be used */
struct Around {
    const char *before = "", *behind = "";
    const char *path = ""; /* ... its module's */
    bool is_plural = false;
};

class UseCheck
{
  public:
    /* suspends: for must_not_suspend */
    UseCheck(Program &of, bool suspends)
        : program(of), unit(of.unit), is_held(suspends)
    {
    }
    void value(const Expression *e);
    void held(Type *t, Location at)
    {
        type(t, nullptr, at, {});
    }

  private:
    const char *joined(const char *a, const char *b, const char *c = "") const
    {
        return unit.pool.text(a, strlen(a), b, strlen(b), c);
    }
    bool is_library(const Type *t, const char *name) const
    {
        return t->is(Type::Kind::Adt) && t->adt->module->in_core &&
               unit.is_named(t->adt->name, name);
    }
    Need named(Location at, Name name, const Around &around);
    Need type(Type *t, const Expression *e, Location at, Around around);
    Need parts(const Type *t, const Expression *e, Location at,
               const Around &around);
    Need closure(Location at, const Around &around);
    Need opaque(Type *t, Location at, Around around);
    Need adt(Type *t, Location at, Around around);
    bool function(const Expression *e);
    template <class T> bool is_marked(const T &of) const
    {
        if (is_held)
            return of.must_not_suspend;
        return of.must_use;
    }
    const char *path_of(const Adt &a) const;

    Program &program;
    Unit &unit;
    bool is_held;
};

/* std::sync:: for one of the library's */
const char *UseCheck::path_of(const Adt &a) const
{
    const Module *m = a.module;
    if (!is_held || !m->in_core || !m->parent)
        return "";
    while (m->parent->parent)
        m = m->parent;
    const std::string_view name = unit.written(m->name);
    return joined("std::", unit.pool.text(name.data(), name.size(), "", 0, ""),
                  "::");
}

Need UseCheck::named(Location at, Name name, const Around &around)
{
    if (is_held)
        unit.lint(Lint::MustNotSuspend, at,
                  "%s`%s%.*s`%s held across a suspend point, but should not be",
                  around.before, around.path, unit.length_of(name),
                  unit.text_of(name), around.behind);
    else
        unit.lint(Lint::UnusedMustUse, at,
                  "unused %s`%.*s`%s that must be used", around.before,
                  unit.length_of(name), unit.text_of(name), around.behind);
    return Need::Reported;
}

Need UseCheck::closure(Location at, const Around &around)
{
    const char *what = "closure";
    if (around.is_plural)
        what = "closures";
    unit.lint(Lint::UnusedMustUse, at, "unused %s%s%s that must be used",
              around.before, what, around.behind);
    return Need::Reported;
}

/* a tuple's elements, each where it is written */
Need UseCheck::parts(const Type *t, const Expression *e, Location at,
                     const Around &around)
{
    Need need = Need::None;
    for (uint32_t i = 0; i < t->arguments.count; i++) {
        const Expression *part = nullptr;
        if (e && e->kind == Expression::Kind::Tuple && i < e->items.count)
            part = e->items[i];
        Location where = at;
        if (part)
            where = part->at;
        std::array<char, 48> behind{};
        snprintf(behind.data(), behind.size(), " in tuple element %u", i);
        if (type(t->arguments[i], part, where,
                 {.before = around.before,
                  .behind = joined(behind.data(), around.behind),
                  .is_plural = around.is_plural}) == Need::Reported)
            need = Need::Reported;
    }
    return need;
}

Need UseCheck::opaque(Type *t, Location at, Around around)
{
    const char *what = "implementer of ";
    if (around.is_plural)
        what = "implementers of ";
    around.before = joined(around.before, what);
    for (const Trait *trait : unit.traits) {
        if (!is_marked(*trait))
            continue;
        OwnedArray<Bound *> found;
        program.bounds_about(t, *trait, found);
        if (!found.empty())
            return named(at, trait->name, around);
    }
    return Need::None;
}

Need UseCheck::adt(Type *t, Location at, Around around)
{
    if (program.is_box(*t) && is_held && t->arguments.count > 1) {
        Around allocator = around;
        allocator.before = joined(around.before, "allocator ");
        if (type(t->arguments[1], nullptr, at, allocator) == Need::Reported)
            return Need::Reported;
    }
    if (program.is_box(*t)) {
        around.before = joined(around.before, "boxed ");
        return type(t->arguments[0], nullptr, at, around);
    }
    if (is_library(t, "Pin") && !is_held) {
        around.before = joined(around.before, "pinned ");
        return type(t->arguments[0], nullptr, at, around);
    }
    /* (one that is never an error is as good as what it has) */
    const bool is_result = is_library(t, "Result");
    if (!is_held && (is_result || is_library(t, "ControlFlow")) &&
        t->arguments.count == 2) {
        Type *value = t->arguments[0], *error = t->arguments[1];
        const char *behind = " in a `Result` with an uninhabited error";
        if (!is_result) {
            std::swap(value, error);
            behind = " in a `ControlFlow` with an uninhabited `Break`";
        }
        if (program.is_uninhabited(error, 0)) {
            around.behind = joined(behind, around.behind);
            return type(value, nullptr, at, around);
        }
    }
    around.path = path_of(*t->adt);
    if (is_marked(*t->adt))
        return named(at, t->adt->name, around);
    return Need::None;
}

Need UseCheck::type(Type *t, const Expression *e, Location at, Around around)
{
    t = program.types.resolve(t, false);
    if (t->is_unit() || program.is_uninhabited(t, 0))
        return Need::Trivial;
    switch (t->kind) {
    case Type::Kind::Adt:
        return adt(t, at, around);
    case Type::Kind::Opaque:
        return opaque(t, at, around);
    case Type::Kind::Parameter:
        if (!t->parameter->from)
            return Need::None;
        return opaque(t, at, around);
    case Type::Kind::Object:
        if (!t->trait || !is_marked(*t->trait))
            return Need::None;
        if (around.is_plural)
            around.behind = joined(" trait objects", around.behind);
        else
            around.behind = joined(" trait object", around.behind);
        return named(at, t->trait->name, around);
    case Type::Kind::Tuple:
        return parts(t, e, at, around);
    case Type::Kind::Array:
        if (!t->length)
            return Need::None;
        if (around.is_plural)
            around.before = joined(around.before, "arrays of ");
        else
            around.before = joined(around.before, "array of ");
        around.is_plural = true;
        return type(t->element, nullptr, at, around);
    case Type::Kind::Reference:
        if (!is_held)
            return Need::None;
        if (around.is_plural)
            around.before = joined(around.before, "references to ");
        else
            around.before = joined(around.before, "reference to ");
        return type(t->element, nullptr, at, around);
    case Type::Kind::Closure:
        if (is_held)
            return Need::None;
        return closure(at, around);
    default:
        return Need::None;
    }
}

/* the function's own #[must_use]; a call of a value has none */
bool UseCheck::function(const Expression *e)
{
    const char *what = "return value of";
    if (e->kind == Expression::Kind::Await && e->left) {
        e = e->left;
        what = "output of future returned by";
        if (!e->callee || !e->callee->is(Type::Kind::Definition) ||
            e->callee->function->coroutine == Coroutine::None)
            return false;
    }
    if ((e->kind != Expression::Kind::Call &&
         e->kind != Expression::Kind::MethodCall) ||
        !e->callee || !e->callee->is(Type::Kind::Definition))
        return false;
    const Function &f = *e->callee->function;
    if (!f.must_use)
        return false;
    unit.lint(Lint::UnusedMustUse, e->at, "unused %s `%.*s` that must be used",
              what, unit.length_of(f.name), unit.text_of(f.name));
    return true;
}

const char *unused_operator(const Expression &e)
{
    switch (e.kind) {
    case Expression::Kind::Binary:
        if (operator_compares(e.op))
            return "comparison";
        if (operator_shifts(e.op) || e.op == Operator::And ||
            e.op == Operator::Or || e.op == Operator::Xor)
            return "bitwise operation";
        return "arithmetic operation";
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr:
        return "logical operation";
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
    case Expression::Kind::Dereference:
        return "unary operation";
    case Expression::Kind::Borrow:
        return "borrow";
    default:
        return nullptr;
    }
}

void UseCheck::value(const Expression *e)
{
    while (e->kind == Expression::Kind::Block && e->block->tail &&
           !e->is_labeled_block)
        e = e->block->tail;
    if (e->kind == Expression::Kind::Return || !e->type)
        return;
    if (e->kind == Expression::Kind::Path) {
        const char *effect = "with no effect";
        if (program.needs_drop(program.types.resolve(e->type, false)))
            effect = "drops value";
        unit.lint(Lint::PathStatements, e->at, "path statement %s", effect);
    }
    const Need need = type(e->type, e, e->at, {});
    if (function(e) || need != Need::None)
        return;
    const char *what = unused_operator(*e);
    if (what)
        unit.lint(Lint::UnusedMustUse, starts_at(*e),
                  "unused %s that must be used", what);
}

} // namespace

void report_discarded(Program &program, const Expression *value)
{
    UseCheck(program, false).value(value);
}

void report_held(Program &program, Type *t, Location at)
{
    if (program.unit.has_levels)
        UseCheck(program, true).held(t, at);
}

} // namespace rust

} // extern "C++"
