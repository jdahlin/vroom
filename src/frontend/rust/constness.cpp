/*
 * constness.cpp: what may be called where a constant's value is found
 * (reference.const-eval).
 *
 * A `const fn` may be.  A trait's function may be if the trait is `const` and
 * so is the impl, with what its `[const]` bounds ask for; of a type parameter
 * the bounds say it.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* what a bound, or the one that it is a supertrait of, says of its trait */
static Constness constness_of(const Bound &bound)
{
    if (!bound.path) {
        /* (Self, in the trait) */
        if (bound.trait.trait->is_constant)
            return Constness::Maybe;
        return Constness::Never;
    }
    if (bound.path->constness == Constness::Maybe && bound.by)
        return constness_of(*bound.by);
    return bound.path->constness;
}

/* an associated type's `[const] A` is as the trait is for its type */
bool Program::is_said_constant(const Bound &bound, const Type &self,
                               Constness in)
{
    const Constness said = constness_of(bound);
    if (said == Constness::Never)
        return false;
    /* (what a `const fn` gives is so if its arguments are) */
    if (said == Constness::Maybe && self.is(Type::Kind::Opaque))
        return true;
    if (said == Constness::Maybe && self.is(Type::Kind::Parameter) &&
        self.parameter->from) {
        const Bound *first = &bound;
        while (first->by)
            first = first->by;
        for (const Path *own : self.parameter->bounds)
            if (own == first->path) {
                Unmet unused;
                return is_constant(self.parameter->from, in, unused);
            }
    }
    return said >= in;
}

/* a name of a function, or a closure */
bool Program::is_constant_call(Type *f, Constness in, Unmet &missing)
{
    f = TypeTable::known(f);
    if (f->is_open())
        return true;
    if (f->is(Type::Kind::Closure))
        return f->closure->expression->is_constant;
    if (!f->is(Type::Kind::Definition))
        return false;
    const Function &of = *f->function;
    const Environment around = environment_of(f);
    if (of.trait && !is_constant(around.trait, in, missing))
        return false;
    return of.is_constant && conditions_hold(*f, in, missing);
}

/* no destructor has to be run that a constant may not run */
bool Program::is_constant_drop(Type *t, Constness in, Unmet &missing)
{
    t = TypeTable::known(t);
    /* (that a type parameter's are to be dropped, needs_drop does not say) */
    if ((!t->has_parameter && !needs_drop(t)) || is_copy(t) ||
        is_lang(*t, "manually_drop"))
        return true;
    if (!destruct_trait)
        return false;
    missing = {.trait = standard_ref(*destruct_trait, t), .constness = in};
    if (t->is(Type::Kind::Parameter))
        return is_constant(missing.trait, in, missing);
    if (has_destructor(t)) {
        if (!is_constant_impl(standard_ref(*drop_trait, t), in, missing))
            return false;
    }
    bool all = true;
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            all = all && is_constant_drop(element, in, missing);
    if (t->is(Type::Kind::Array) && t->length)
        all = is_constant_drop(t->element, in, missing);
    if (t->is(Type::Kind::Closure))
        for (const Capture &c : t->closure->captures)
            all = all && is_constant_drop(c.type, in, missing);
    if (t->is(Type::Kind::Adt) && !t->adt->is_union)
        for (const Variant &v : t->adt->variants)
            for (uint32_t i = 0; i < v.fields.count && all; i++)
                all = is_constant_drop(field_type(t, v, i), in, missing);
    return all && !t->is(Type::Kind::Object);
}

/* wanted, which holds, holds in a constant; if not, `missing` is what does not,
   which may be asked for by an impl */
bool Program::is_constant(const TraitRef &wanted, Constness in, Unmet &missing)
{
    missing = {.trait = wanted, .constness = in};
    const Trait &trait = *wanted.trait;
    Type *t = types.resolve(wanted.self(), false);
    constexpr uint32_t deepest = 100;
    if (trait.is_auto && !trait.module->in_core)
        return false;
    if (!trait.is_constant || t->is_open() || depth > deepest)
        return true;
    OwnedArray<Bound *> bounds;
    bounds_about(t, trait, bounds);
    depth++;
    bool is_said = false;
    const size_t mark = types.mark();
    for (const Bound *bound : bounds) {
        bool fits = true;
        for (uint32_t i = 0; i < wanted.arguments.count; i++)
            fits = fits &&
                   types.unify(bound->trait.arguments[i], wanted.arguments[i]);
        types.undo(mark);
        is_said = is_said || (fits && is_said_constant(*bound, *t, in));
    }
    bool holds = is_said;
    const bool is_parameter =
        t->is(Type::Kind::Parameter) || t->is(Type::Kind::Opaque);
    if (!is_said && &trait == destruct_trait)
        holds = !is_parameter && is_constant_drop(t, in, missing);
    else if (!is_said && trait.marker == Marker::Callable)
        holds = is_constant_callable(wanted, *t, in, missing);
    else if (!is_said && (trait.marker == Marker::None || is_parameter))
        holds = is_constant_impl(wanted, in, missing);
    else if (!is_said)
        holds = true;
    depth--;
    return holds;
}

bool Program::is_constant_callable(const TraitRef &wanted, const Type &t,
                                   Constness in, Unmet &missing)
{
    if (!t.is(Type::Kind::Reference))
        return is_constant_call(wanted.self(), in, missing);
    /* (&F and &mut F, by core's impls) */
    TraitRef through = with_self(wanted, t.element);
    through.trait = call_shared_trait;
    if (t.is_mutable)
        through.trait = call_mutable_trait;
    return is_constant(through, in, missing);
}

/* by a #[derive_const(...)] of its own, or of what a language's type is of */
bool Program::is_derived_constant(const TraitRef &wanted, Constness in,
                                  Unmet &missing)
{
    Type *t = TypeTable::known(wanted.self());
    if (t->is(Type::Kind::Parameter) || t->is(Type::Kind::Opaque) ||
        satisfies(wanted, false) == Match::None)
        return false;
    if (t->is(Type::Kind::Adt)) {
        bool is_so = false;
        for (const Derived &one : t->adt->derived)
            is_so = is_so ||
                    (one.is_constant && is_derived_as(one.flag, *wanted.trait));
        if (!is_so)
            return false;
    }
    bool all =
        !t->is(Type::Kind::Array) ||
        is_constant(standard_ref(*wanted.trait, t->element), in, missing);
    for (Type *part : t->arguments)
        all = all &&
              (TypeTable::known(part)->is_constant() ||
               is_constant(standard_ref(*wanted.trait, part), in, missing));
    return all;
}

bool Program::is_constant_impl(const TraitRef &wanted, Constness in,
                               Unmet &missing)
{
    const Type *t = TypeTable::known(wanted.self());
    /* (a tuple's is const if its parts' are; an array's is none) */
    if (wanted.trait == clone_trait && t->is(Type::Kind::Tuple))
        return is_derived_constant(wanted, in, missing);
    if (wanted.trait == clone_trait &&
        (t->is(Type::Kind::Function) || t->is(Type::Kind::Definition)))
        return true;
    bool is_derived = false;
    if (t->is(Type::Kind::Adt))
        for (const Derived &one : t->adt->derived)
            is_derived = is_derived || is_derived_as(one.flag, *wanted.trait);
    if (is_derived)
        return is_derived_constant(wanted, in, missing);
    FoundImpl found;
    const Match match = find_impl(wanted, false, found);
    if (!found.impl)
        return match == Match::Several ||
               is_derived_constant(wanted, in, missing);
    const Impl &i = *found.impl;
    if (!i.is_constant)
        return false;
    const Environment around{
        .outer = i.generics, .arguments = found.arguments, .module = i.module};
    return !conditions_fail(i.generics, 0, around, in, missing);
}

bool Program::condition_holds(const Path &bound, Type *of,
                              const Environment &around, Constness in,
                              Unmet &missing)
{
    if (bound.constness != Constness::Maybe)
        return true;
    const TraitRef wanted = convert_trait(bound, of, around, false);
    return !wanted || is_constant(wanted, in, missing);
}

/* a `[const]` bound does not hold where all of it is called from `in` */
bool Program::conditions_fail(const Generics &generics, uint32_t first,
                              const Environment &around, Constness in,
                              Unmet &missing)
{
    bool all = true;
    for (uint32_t i = 0; i < generics.count; i++)
        for (const Path *bound : generics[i].bounds)
            all = all && condition_holds(*bound, around.arguments[first + i],
                                         around, in, missing);
    for (const Predicate &p : generics.predicates)
        for (const Path *bound : p.bounds)
            if (all && bound->constness == Constness::Maybe)
                all = condition_holds(*bound, convert(*p.type, around), around,
                                      in, missing);
    return !all;
}

/* ... those of a function, and of the impl or trait it is in */
bool Program::conditions_hold(Type &definition, Constness in, Unmet &missing)
{
    const Function &f = *definition.function;
    const Environment around = environment_of(&definition);
    if (f.impl && conditions_fail(f.impl->generics, 0, around, in, missing))
        return false;
    if (f.trait && conditions_fail(f.trait->generics, 0, around, in, missing))
        return false;
    return !conditions_fail(f.generics, around.outer.count, around, in,
                            missing);
}

/* ---- what is written ---- */

void Checker::check_constness(const List<Path *> &bounds)
{
    for (const Path *bound : bounds) {
        if (bound->constness == Constness::Never)
            continue;
        const Trait *t = unit.trait_of_path(*bound);
        if (!t || t->is_constant || t->is_auto)
            continue;
        const char *how = "const";
        if (bound->constness == Constness::Maybe)
            how = "[const]";
        unit.error(bound->at, nullptr,
                   "`%s` can only be applied to `const` traits", how);
    }
}

void Checker::check_constness(const Generics &of)
{
    for (const Generic &g : of)
        check_constness(g.bounds);
    for (const Predicate &p : of.predicates)
        check_constness(p.bounds);
}

/* ---- the calls of a body ---- */

void Checker::refuse_call(Location at, const char *what, const Function *f)
{
    const char *where = "constants";
    if (checked && checked->function->is_constant &&
        !checked->function->constant)
        where = "constant functions";
    else if (checked && checked->function->constant &&
             checked->function->constant->is_static)
        where = "statics";
    if (f)
        unit.error(at, "E0015", "cannot call non-const %s `%.*s` in %s", what,
                   unit.length_of(f->name), unit.text_of(f->name), where);
    else
        unit.error(at, "E0015", "cannot call non-const %s in %s", what, where);
}

/* e calls the function where a constant's value is found */
void Checker::check_constant_call(const Expression &e, Type &callee,
                                  const char *what)
{
    const Function &f = *callee.function;
    const Function *named = nullptr;
    if (e.kind == Expression::Kind::Call ||
        e.kind == Expression::Kind::MethodCall)
        named = &f;
    /* (of the library that stands in for core nothing is known, and little of
       1.49's) */
    if (f.module->in_core &&
        (!unit.has_newer_library || unit.written(f.name).starts_with("__")))
        return;
    Unmet missing{.constness = e.called_from};
    const bool has_traits =
        unit.has_feature(*environment.module->root(), "const_trait_impl");
    if (!f.trait) {
        if (!f.is_constant)
            refuse_call(e.at, what, named);
        else if (has_traits &&
                 !program.conditions_hold(callee, e.called_from, missing))
            unsatisfied(e.at, missing);
        return;
    }
    const TraitRef owner = program.environment_of(&callee).trait;
    if (!f.trait->is_constant || !f.is_constant) {
        refuse_call(e.at, what, named);
        return;
    }
    const bool holds = program.is_constant(owner, e.called_from, missing) &&
                       program.conditions_hold(callee, e.called_from, missing);
    if (holds && !has_traits)
        unit.error(e.at, "E0658",
                   "cannot call conditionally-const %s `%.*s` in constants",
                   what, unit.length_of(f.name), unit.text_of(f.name));
    else if (!holds && !has_traits)
        refuse_call(e.at, what, named);
    else if (!holds)
        unsatisfied(e.at, missing);
}

/* ... that compares two of the same type.  The language's own do not call */
void Checker::check_constant_comparison(const Expression &e)
{
    Type *t = settled(used_type(e.left));
    if (t->is_number() || t->is_open() || !unit.has_newer_library ||
        is_primitive(*t))
        return;
    const Trait *of = program.compare_trait;
    if (e.op == Operator::Equal || e.op == Operator::NotEqual)
        of = program.equal_trait;
    const std::array<Type *, 2> arguments{t, t};
    Unmet missing;
    if (program.is_constant(
            {.trait = of, .arguments = unit.pool.list(arguments.data(), 2)},
            e.called_from, missing))
        return;
    if (unit.has_feature(*environment.module->root(), "const_trait_impl"))
        unsatisfied(e.at, missing);
    else
        refuse_call(e.at, "operator", nullptr);
}

void Checker::check_constant_use(const Expression &e)
{
    using Kind = Expression::Kind;
    if (e.callee && e.callee->function && e.callee->function->is_compile_time &&
        e.called_from != Constness::Always)
        unit.error(e.at, nullptr,
                   "comptime functions can only be called at compile time");
    if (e.called_from == Constness::Never || environment.module->in_core)
        return;
    for (const DereferenceStep &step : e.steps)
        if (step.callee)
            check_constant_call(e, *step.callee, "deref");
    const char *what = "operator";
    switch (e.kind) {
    case Kind::Path:
        return;
    case Kind::Call:
        what = "function";
        break;
    case Kind::MethodCall:
        what = "method";
        break;
    case Kind::Dereference:
        what = "deref";
        break;
    case Kind::For:
        what = "`for` loop";
        break;
    case Kind::Try:
        what = "`?`";
        break;
    default:
        break;
    }
    if (e.kind == Kind::Call && !e.callee && !e.variant &&
        !e.more().async_call) {
        uint32_t count = 0;
        Type *f = peel(e.left->type, count);
        if (f->is(Type::Kind::Function)) {
            unit.error(e.at, nullptr,
                       "function pointer calls are not allowed in constants");
            return;
        }
        if (f->is(Type::Kind::Definition) || f->is(Type::Kind::Never))
            return;
        OwnedArray<Type *> given;
        for (const Expression *item : e.items)
            given.push_back(used_type(item));
        const std::array<Type *, 2> arguments{
            f, types.tuple(unit.pool.list(given))};
        Unmet missing{.constness = e.called_from};
        missing.trait = {.trait = program.trait_of_use(e.calls_by),
                         .arguments = unit.pool.list(arguments.data(), 2)};
        const TraitRef wanted = missing.trait;
        if (program.is_constant(wanted, e.called_from, missing))
            return;
        if (unit.has_feature(*environment.module->root(), "const_trait_impl"))
            unsatisfied(e.at, missing);
        else
            refuse_call(e.at, "closure", nullptr);
        return;
    }
    if (e.kind == Kind::For && e.source == LoopSource::Range &&
        unit.has_newer_library)
        refuse_call(e.at, what, nullptr);
    if (e.kind == Kind::Binary && !e.callee && e.op >= Operator::Less)
        check_constant_comparison(e);
    if (e.callee)
        check_constant_call(e, *e.callee, what);
    if (e.kind == Kind::For && e.more().helpers[0])
        check_constant_call(e, *e.more().helpers[0], what);
}

} // namespace rust

} // extern "C++"
