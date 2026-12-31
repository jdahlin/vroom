/*
 * annotations.cpp: where a type that nothing says is to be written.  Of all in
 * a body that has it (a `let`, a closure's parameter or result, a function's or
 * type's arguments, a method's trait) it is what takes the least to write, as
 * rustc weighs them, and of two such the first.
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

uint32_t cost_of(Type *t);

/* what it takes to write the arguments given for generics */
uint32_t cost_of(const Generics &generics, Type *const *given)
{
    uint32_t cost = 0;
    for (uint32_t i = 0; i < generics.count; i++)
        if (generics[i].constant)
            cost += 3;
        else if (!generics[i].standard ||
                 TypeTable::known(given[i])->has_unknown)
            cost += cost_of(given[i]);
    return cost;
}

/* ... and t, as far as it is known */
uint32_t cost_of(Type *t)
{
    t = TypeTable::known(t);
    uint32_t cost = 1;
    switch (t->kind) {
    case Type::Kind::Unknown:
        return 0;
    case Type::Kind::Closure:
        return 1000;
    case Type::Kind::Definition:
        return 150;
    case Type::Kind::Function:
        return 30;
    case Type::Kind::Adt:
        return 5 + cost_of(t->adt->generics, t->arguments.items);
    case Type::Kind::Tuple:
        cost = 5;
        for (Type *part : t->arguments)
            cost += cost_of(part);
        return cost;
    case Type::Kind::Reference:
        return 2 + cost_of(t->element);
    default:
        return cost;
    }
}

class SourceWalk
{
  public:
    SourceWalk(Program &of, Type *wanted)
        : program(of), target(TypeTable::known(wanted))
    {
    }
    void block(const Block *b);
    void value(const Expression *e);
    AnnotationSource found;

  private:
    /* whether both are one, as far as they are known */
    static bool is_same(Type *a, Type *b);
    bool has_target(Type *t) const;
    void offer(Location at, uint32_t cost, Type *of);
    /* a function's or type's arguments, which are not written there */
    void arguments(Location at, uint32_t cost, const Generics &generics,
                   Type *const *given);
    void path(const Expression &e);
    void made(const Expression &e, Location at);
    void definition(const Expression &e, const Type &of);
    void method(const Expression &e);
    void closure(const Expression &e);

    Program &program;
    Type *target;
    uint32_t least = UINT32_MAX;
};

bool SourceWalk::is_same(Type *a, Type *b)
{
    a = TypeTable::known(a);
    b = TypeTable::known(b);
    if (a == b)
        return true;
    if (a->is(Type::Kind::Unknown) || a->kind != b->kind || a->adt != b->adt ||
        a->function != b->function || a->length != b->length ||
        a->arguments.count != b->arguments.count || !a->element != !b->element)
        return false;
    bool same = !a->element || is_same(a->element, b->element);
    for (uint32_t i = 0; i < a->arguments.count; i++)
        same = same && is_same(a->arguments[i], b->arguments[i]);
    return same;
}

bool SourceWalk::has_target(Type *t) const
{
    if (!t)
        return false;
    t = TypeTable::known(t);
    if (is_same(t, target))
        return true;
    if (t->is(Type::Kind::Closure) || t->is(Type::Kind::Opaque))
        return false;
    bool found_any = t->element && has_target(t->element);
    for (Type *part : t->arguments)
        found_any = found_any || has_target(part);
    return found_any;
}

void SourceWalk::offer(Location at, uint32_t cost, Type *of)
{
    /* (what a macro has written is the last to be changed) */
    if (at.expansion)
        cost += 10000;
    if (cost >= least)
        return;
    least = cost;
    found = {.is_found = true, .at = at, .type = of};
}

void SourceWalk::arguments(Location at, uint32_t cost, const Generics &generics,
                           Type *const *given)
{
    bool is_there = false;
    for (uint32_t i = 0; i < generics.count; i++) {
        if (generics[i].is_implicit)
            return;
        is_there = is_there || has_target(given[i]);
    }
    if (is_there)
        offer(at, cost + cost_of(generics, given), nullptr);
}

/* an enum's variant or a struct, named by a path without arguments */
void SourceWalk::made(const Expression &e, Location at)
{
    const Path *p = e.path;
    if (e.kind == Expression::Kind::Call)
        p = e.left->path;
    if (!p || p->of || !e.type)
        return;
    for (const PathSegment &s : p->segments)
        if (s.has_arguments)
            return;
    Type *t = TypeTable::known(e.type);
    if (!t->is(Type::Kind::Adt))
        return;
    uint32_t cost = 10;
    if (t->adt->is_enum)
        cost = 15; /* None::<u32> */
    arguments(at, cost, t->adt->generics, t->arguments.items);
}

void SourceWalk::definition(const Expression &e, const Type &of)
{
    const Path *p = e.path;
    const Function &f = *of.function;
    if (!p || p->segments.empty() || of.arguments.count < f.generics.count)
        return;
    const uint32_t count = p->segments.count;
    if (count > 1 && !p->segments[count - 2].has_arguments && !p->of &&
        f.impl && !f.impl->trait) {
        const Environment in = program.environment_of(const_cast<Type *>(&of));
        Type *self = in.self;
        if (self && TypeTable::known(self)->is(Type::Kind::Adt)) {
            self = TypeTable::known(self);
            arguments(e.at, 10, self->adt->generics, self->arguments.items);
        }
    }
    if (!p->last().has_arguments)
        arguments(e.at, 10, f.generics,
                  of.arguments.items + of.arguments.count - f.generics.count);
}

void SourceWalk::path(const Expression &e)
{
    if (e.variant) {
        made(e, e.at);
        return;
    }
    const Type *of = e.callee;
    if (!of && e.type)
        of = TypeTable::known(e.type);
    if (of && of->is(Type::Kind::Definition) && !e.local)
        definition(e, *of);
}

void SourceWalk::method(const Expression &e)
{
    if (!e.callee || !e.callee->is(Type::Kind::Definition))
        return;
    const Type &of = *e.callee;
    const Function &f = *of.function;
    if (of.arguments.count < f.generics.count)
        return;
    if (!e.method || !e.method->has_arguments)
        arguments(e.at, 10, f.generics,
                  of.arguments.items + of.arguments.count - f.generics.count);
    const bool is_of_trait = f.trait || (f.impl && f.impl->trait);
    bool is_there = false;
    uint32_t cost = 20;
    for (Type *given : of.arguments) {
        is_there = is_there || has_target(given);
        cost += cost_of(given);
    }
    for (const Generic &g : f.generics)
        if (g.is_implicit)
            return;
    if (is_of_trait && is_there)
        offer(e.at, cost, nullptr);
}

void SourceWalk::closure(const Expression &e)
{
    for (const Parameter &p : e.more().parameters)
        if (!p.type && p.pattern && has_target(p.pattern->type))
            offer(p.pattern->at, cost_of(p.pattern->type), p.pattern->type);
    value(e.left);
    if (!e.type || !e.type->is(Type::Kind::Closure) ||
        e.coroutine != Coroutine::None)
        return;
    Type *result = e.type->closure->result;
    if (!has_target(result))
        return;
    constexpr uint32_t of_result = 30, of_braces = 10;
    uint32_t cost = of_result + cost_of(result);
    if (e.left->kind != Expression::Kind::Block)
        cost += of_braces;
    Location at = e.left->at;
    if (e.annotation)
        at = e.annotation->at;
    offer(at, cost, result);
}

void SourceWalk::value(const Expression *e)
{
    if (!e)
        return;
    switch (e->kind) {
    case Expression::Kind::Closure:
        closure(*e);
        return;
    case Expression::Kind::Constant: /* (a body of its own) */
        return;
    case Expression::Kind::Call:
        /* (an argument is nearer to it than the function) */
        for (const Expression *item : e->items)
            value(item);
        if (e->variant)
            made(*e, e->at);
        else
            value(e->left);
        return;
    case Expression::Kind::Assign:
    case Expression::Kind::CompoundAssign:
        value(e->right);
        value(e->left);
        return;
    default:
        break;
    }
    for (const Expression *part : {e->left, e->right, e->third})
        value(part);
    for (const Expression *item : e->items)
        value(item);
    for (const FieldValue &f : e->fields)
        value(f.value);
    for (const Arm &arm : e->arms) {
        value(arm.guard);
        value(arm.body);
    }
    if (e->block)
        block(e->block);
    if (e->kind == Expression::Kind::Path)
        path(*e);
    else if (e->kind == Expression::Kind::Struct)
        made(*e, e->at);
    else if (e->kind == Expression::Kind::MethodCall)
        method(*e);
}

void SourceWalk::block(const Block *b)
{
    for (const Statement &s : b->statements) {
        value(s.value);
        if (s.otherwise)
            block(s.otherwise);
        if (!s.pattern || s.annotation)
            continue;
        Type *t = s.pattern->type;
        if (s.pattern->local)
            t = s.pattern->local->type;
        if (has_target(t))
            offer(s.pattern->at, cost_of(t), t);
    }
    value(b->tail);
}

} // namespace

AnnotationSource Checker::annotation_source(Type *unknown) const
{
    SourceWalk walk(program, unknown);
    if (checked && checked->function->body)
        walk.block(checked->function->body);
    else if (!checked && checked_constant)
        walk.value(checked_constant->value);
    return walk.found;
}

/* the first in t that nothing says; is_constant: a value, not a type */
Type *Checker::first_unknown(Type *t, bool &is_constant)
{
    t = TypeTable::known(t);
    is_constant = false;
    if (t->is(Type::Kind::Unknown))
        return t;
    Type *found = nullptr;
    if (t->element)
        found = first_unknown(t->element, is_constant);
    Generics own;
    uint32_t first = 0;
    if (t->is(Type::Kind::Adt))
        own = t->adt->generics;
    if (t->is(Type::Kind::Definition) &&
        t->arguments.count >= t->function->generics.count) {
        own = t->function->generics;
        first = t->arguments.count - own.count;
    }
    for (uint32_t i = 0; i < t->arguments.count && !found; i++) {
        found = first_unknown(t->arguments[i], is_constant);
        if (found &&
            (t->is(Type::Kind::Array) ||
             (i >= first && i - first < own.count && own[i - first].constant)))
            is_constant = true;
    }
    return found;
}

/* `unknown`, which nothing says, is asked for at `at` */
void Checker::refuse_unknown(Location at, const char *code, Type *unknown)
{
    const AnnotationSource source = annotation_source(unknown);
    if (source.is_found)
        at = source.at;
    if (!source.type ||
        TypeTable::known(source.type)->is(Type::Kind::Unknown)) {
        unit.error(at, code, "type annotations needed");
        return;
    }
    if (TypeTable::known(source.type)->is(Type::Kind::Closure)) {
        unit.error(at, code, "type annotations needed for the closure");
        return;
    }
    Spelled spelled(types, source.type);
    unit.error(at, code, "type annotations needed for `%s`", spelled.c_str());
}

} // namespace rust

} // extern "C++"
