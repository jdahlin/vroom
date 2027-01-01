/*
 * traits.cpp: which types implement a trait (reference.items.impl.trait),
 * and the ones whose impls the compiler itself knows (Marker).
 */
module;

#include <algorithm>
#include <array>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* t's parts all implement trait, and t, if a struct or enum, derives it */
bool Program::parts_satisfy(Type *t, const Trait &trait, uint32_t derive)
{
    switch (t->kind) {
    case Type::Kind::Tuple:
        if (t->arguments.empty() && trait.has_unit)
            return false;
        break;
    case Type::Kind::Closure: {
        /* (what it captures is known once its function is checked) */
        bool all = (derive == derive::Copy || derive == derive::Clone) &&
                   !t->is_coroutine();
        for (const Capture &c : t->closure->captures)
            all = all && satisfies(c.type, trait);
        return all;
    }
    case Type::Kind::Array:
        return satisfies(t->element, trait);
    case Type::Kind::Adt:
        /* (a derive's impl asks it of the generic arguments; the fields are
           checked where the derived function is made) */
        if (!(t->adt->derives & derive))
            return false;
        break;
    default:
        return false;
    }
    bool all_do = true;
    for (Type *argument : t->arguments)
        all_do = all_do && (TypeTable::known(argument)->is_constant() ||
                            satisfies(argument, trait));
    return all_do;
}

bool is_primitive(const Type &t)
{
    switch (t.kind) {
    case Type::Kind::Bool:
    case Type::Kind::Character:
    case Type::Kind::Integer:
    case Type::Kind::Float:
    case Type::Kind::Never:
    case Type::Kind::Pointer:
    case Type::Kind::Function:
    case Type::Kind::Definition:
    case Type::Kind::Unknown:
        return true;
    default:
        return false;
    }
}

/* ---- a trait and its arguments ---- */

/* the trait's own arguments behind those given: the default ones, or
   unknown */
List<Type *> Program::complete(const Trait &t, OwnedArray<Type *> &arguments,
                               bool uses_defaults)
{
    for (uint32_t i = arguments.size(); i <= t.generics.count; i++) {
        const Generic &g = t.generics[i - 1];
        if (!uses_defaults || !g.standard) {
            arguments.push_back(types.unknown());
            continue;
        }
        Environment before{.self = arguments[0]};
        static_cast<List<Generic> &>(before.outer) = {.items = t.generics.items,
                                                      .count = i - 1};
        before.arguments = {.items = arguments.data() + 1, .count = i - 1};
        arguments.push_back(convert_argument(*g.standard, g, before));
    }
    return unit.pool.list(arguments);
}

TraitRef Program::standard_ref(const Trait &t, Type *self)
{
    OwnedArray<Type *> arguments;
    arguments.push_back(self);
    return {.trait = &t, .arguments = complete(t, arguments, true)};
}

TraitRef Program::open_ref(const Trait &t, Type *self)
{
    OwnedArray<Type *> arguments;
    arguments.push_back(self);
    return {.trait = &t, .arguments = complete(t, arguments, false)};
}

/* A<B> or A(B), the second of which is the Fn traits' */
void Program::gate_notation(const Module &in, const Trait &t,
                            const PathSegment &s)
{
    bool is_call = false;
    for (const char *name :
         {"Fn", "FnMut", "FnOnce", "AsyncFn", "AsyncFnMut", "AsyncFnOnce"})
        is_call = is_call || (t.module->in_core && unit.is_named(t.name, name));
    if (is_call && !s.is_parenthesized)
        unit.require_feature(in, s.at, "unboxed_closures",
                             "the precise format of `Fn`-family traits' type "
                             "parameters is subject to change");
    if (!is_call && s.is_parenthesized)
        unit.require_feature(in, s.at, "unboxed_closures",
                             "parenthetical notation is only stable when used "
                             "with `Fn`-family traits");
}

TraitRef Program::convert_trait(const Path &path, Type *self,
                                const Environment &in, bool infers)
{
    const uint32_t before = unit.errors;
    const Trait *t = unit.trait_of_path(path);
    const PathSegment &s = path.last();
    if (!t && unit.errors != before)
        return {};
    if (!t) {
        OwnedArray<Generic> generics;
        for (const Generics *some : {&in.inner, &in.outer})
            for (const Generic &g : *some)
                generics.push_back(g);
        unit.refuse_trait(path,
                          {.items = generics.data(), .count = generics.size()});
        return {};
    }
    if (s.has_arguments && !path.is_made && !path.is_qualifier && path.scope)
        gate_notation(*path.scope, *t, s);
    uint32_t required = 0;
    for (const Generic &g : t->generics)
        if (!g.standard)
            required++;
    bool are_left_out = infers && !s.has_arguments;
    if (s.arguments.count > t->generics.count ||
        (s.arguments.count < required && !are_left_out))
        unit.error(s.at, "E0107",
                   "`%.*s` takes %u generic arguments but %u were supplied",
                   unit.length_of(s.name), unit.text_of(s.name),
                   t->generics.count, s.arguments.count);
    OwnedArray<Type *> arguments;
    arguments.push_back(self);
    for (uint32_t i = 0; i < s.arguments.count && i < t->generics.count; i++)
        arguments.push_back(
            convert_argument(*s.arguments[i], t->generics[i], in));
    return {.trait = t, .arguments = complete(*t, arguments, !are_left_out)};
}

/* reference.destructors: t's own, an impl of Drop */
/* (the impl is for all of the type that there are, so that no bound is asked:
   F: Fn(T) of a closure is not known to hold while its body is checked, where T
   is still one of the function's own) */
bool Program::has_destructor(Type *t)
{
    if (!drop_trait || !t->is(Type::Kind::Adt))
        return false;
    for (Impl *i = drop_trait->first_impl; i; i = i->next_of_trait) {
        make_forms(*i);
        if (!i->names_missing && !i->forms.empty() && i->forms[0] &&
            i->forms[0]->adt == t->adt)
            return true;
    }
    return false;
}

bool Program::is_lang(const Type &t, const char *name) const
{
    bool found = false;
    for (const LangItem &item : unit.lang_items)
        found = found || (t.is(Type::Kind::Adt) && item.adt == t.adt &&
                          unit.is_named(item.name, name));
    return found;
}

bool Program::has_cell(Type *t)
{
    if (t->has_cell)
        return *t->has_cell;
    bool found = is_lang(*t, "unsafe_cell");
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || has_cell(element);
    if (t->is(Type::Kind::Array))
        found = has_cell(t->element);
    if (t->is(Type::Kind::Closure))
        for (const Capture &c : t->closure->captures) {
            /* (a K of the function, while its body is checked, stands for more) */
            Type *held = c.type;
            if (!is_for_any)
                held = types.erase(held);
            found = found || has_cell(held);
        }
    if (t->is(Type::Kind::Adt))
        for (const Variant &v : t->adt->variants)
            for (uint32_t i = 0; i < v.fields.count && !found; i++)
                found = has_cell(field_type(t, v, i));
    t->has_cell = found;
    return found;
}

/* whether anything happens when a t goes out of scope */
bool Program::may_need_drop(Type *t, uint32_t level)
{
    constexpr uint32_t deepest = 50;
    t = TypeTable::known(t);
    if (!t->has_parameter || level > deepest)
        return needs_drop(types.erase(t));
    if (t->is(Type::Kind::Array) || t->is(Type::Kind::Slice))
        return may_need_drop(t->element, level + 1);
    if (t->is(Type::Kind::Parameter))
        return !is_copy(t);
    bool found = false;
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || may_need_drop(element, level + 1);
    if (t->is(Type::Kind::Closure) || t->is(Type::Kind::Opaque))
        return needs_drop(types.erase(t));
    if (!t->is(Type::Kind::Adt) || t->adt->is_union ||
        is_lang(*t, "manually_drop"))
        return found;
    found = has_destructor(t);
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count && !found; i++)
            found = may_need_drop(field_type(t, v, i), level + 1);
    return found;
}

bool Program::is_dropped(Type *t)
{
    if (is_for_any)
        return may_need_drop(t);
    /* (what a function's `impl A` is, is asked as of the type itself) */
    GenericScope *asker = std::exchange(scope, nullptr);
    const bool was_erased = std::exchange(is_erased, true);
    const bool is = needs_drop(types.erase(t));
    is_erased = was_erased;
    scope = asker;
    return is;
}

bool Program::is_drop_in_place(const ClosureType &coroutine) const
{
    return async_drop && coroutine.in && !coroutine.outer &&
           coroutine.in->function == async_drop;
}

bool Program::awaits_drops(const ClosureType &coroutine) const
{
    if (!async_drop || coroutine.coroutine != Coroutine::Async || !coroutine.in)
        return false;
    return is_drop_in_place(coroutine) ||
           unit.has_feature(*coroutine.in->function->module->root(),
                            "async_drop");
}

bool Program::awaits_drop(Type *t)
{
    if (!async_drop || !needs_drop(t))
        return false;
    if (t->awaits_drop)
        return *t->awaits_drop;
    t->awaits_drop = false;
    bool found = t->is_coroutine() && t->closure->coroutine == Coroutine::Async;
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || awaits_drop(element);
    if (t->is(Type::Kind::Array))
        found = t->length && awaits_drop(t->element);
    if (t->is(Type::Kind::Closure) && !t->is_coroutine())
        for (const Capture &c : t->closure->captures)
            found = found || awaits_drop(c.type);
    if (t->is(Type::Kind::Adt) && !is_lang(*t, "manually_drop")) {
        found = satisfies(t, *async_drop_trait);
        if (!t->adt->is_union)
            for (const Variant &v : t->adt->variants)
                for (uint32_t i = 0; i < v.fields.count && !found; i++)
                    found = awaits_drop(field_type(t, v, i));
    }
    t->awaits_drop = found;
    return found;
}

bool Program::needs_drop(Type *t)
{
    if (t->needs_drop)
        return *t->needs_drop;
    t->needs_drop = false;
    /* (a type in ever larger ones has no layout, which is an error) */
    constexpr uint32_t deepest = 400;
    if (drop_depth > deepest) {
        const auto was = std::exchange(unit.quiet, 0);
        layout_of(t);
        unit.quiet = was;
        return false;
    }
    drop_depth++;
    t->needs_drop =
        t->is(Type::Kind::Object) || has_destructor(t) || parts_need_drop(t);
    drop_depth--;
    return *t->needs_drop;
}

/* struct S<T> { a: Box<S<(T,)>> }: a value of one has a finite size, but the
   function that drops it would call one for another type each time (rustc's
   dropck constraints, E0320) */
bool Program::drops_endlessly(Type *t, uint32_t level)
{
    constexpr uint32_t deepest = 400;
    t = TypeTable::known(t);
    if (t->drops_endlessly)
        return *t->drops_endlessly;
    if (level > deepest)
        return true;
    t->drops_endlessly = false;
    bool found = false;
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || drops_endlessly(element, level + 1);
    if (t->is(Type::Kind::Array) || t->is(Type::Kind::Slice))
        found = drops_endlessly(t->element, level + 1);
    if (t->is(Type::Kind::Closure))
        for (const Capture &c : t->closure->captures)
            found = found || drops_endlessly(c.type, level + 1);
    if (!t->is(Type::Kind::Adt) || t->adt->is_union ||
        is_lang(*t, "manually_drop")) {
        t->drops_endlessly = found;
        return found;
    }
    /* (what a Box or a Vec owns is behind a pointer) */
    if (is_lang(*t, "phantom_data") || is_lang(*t, "owned_box"))
        found = drops_endlessly(t->arguments[0], level + 1);
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count && !found; i++)
            found = drops_endlessly(field_type(t, v, i), level + 1);
    t->drops_endlessly = found;
    return found;
}

bool Program::always_drops(Type *t)
{
    if (!needs_drop(t))
        return false;
    bool found = has_destructor(t);
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || always_drops(element);
    if (t->is(Type::Kind::Array))
        found = t->length && always_drops(t->element);
    if (t->is(Type::Kind::Closure))
        for (const Capture &c : t->closure->captures)
            found = found || always_drops(c.type);
    if (t->is(Type::Kind::Adt) && !t->adt->is_enum && !t->adt->is_union) {
        const Variant &v = t->adt->variants[0];
        for (uint32_t i = 0; i < v.fields.count && !found; i++)
            found = always_drops(field_type(t, v, i));
    }
    return found;
}

bool Program::parts_need_drop(Type *t)
{
    /* (what it keeps is known once its body is made) */
    bool found = t->is_coroutine();
    if (t->is(Type::Kind::Tuple))
        for (Type *element : t->arguments)
            found = found || needs_drop(element);
    if (t->is(Type::Kind::Array) || t->is(Type::Kind::Slice))
        found = needs_drop(t->element);
    if (t->is(Type::Kind::Closure))
        for (const Capture &c : t->closure->captures)
            found = found || is_dropped(c.type);
    if (t->is(Type::Kind::Adt) && !t->adt->is_union &&
        !is_lang(*t, "manually_drop"))
        for (const Variant &v : t->adt->variants)
            for (uint32_t i = 0; i < v.fields.count && !found; i++)
                found = needs_drop(field_type(t, v, i));
    return found;
}

Type *Program::method_named(const Trait &t, const char *name, Type *self)
{
    uint32_t at = 0;
    while (!unit.is_named(t.functions[at]->name, name))
        at++;
    return method_of(t, at, self);
}

Type *Program::method_of(const Trait &t, uint32_t at, Type *self)
{
    return types.definition(t.functions[at], standard_ref(t, self).arguments);
}

/* the supertrait of `of` that its declaration names */
TraitRef Program::super_ref(const TraitRef &of, const Path &super)
{
    Environment in{.outer = of.trait->generics,
                   .arguments = {.items = of.arguments.items + 1,
                                 .count = of.arguments.count - 1},
                   .self = of.self()};
    return convert_trait(super, of.self(), in, false);
}

/* reference.expressions.method.trait-in-scope: by its name, or as the trait
   that this is in */
bool Program::is_named_in_scope(const Trait &t, const Environment &in)
{
    if (in.trait && extends(*in.trait.trait, t))
        return true;
    const Module *names = in.block;
    if (!names)
        names = in.module;
    return !names || unit.is_trait_in_scope(names, t);
}

/* ... or by a bound */
bool Program::is_in_scope(const Trait &t, const Environment &in)
{
    bool found = is_named_in_scope(t, in);
    OwnedArray<const Path *> bounds;
    for (const Generics *of : {&in.inner, &in.outer}) {
        for (const Generic &g : *of)
            for (const Path *bound : g.bounds)
                bounds.push_back(bound);
        for (const Predicate &p : of->predicates)
            for (const Path *bound : p.bounds)
                bounds.push_back(bound);
    }
    for (const Path *bound : bounds) {
        const Trait *of = unit.trait_of_path(*bound);
        found = found || (of && extends(*of, t));
    }
    return found;
}

/* the impl's or the trait's own type of that name, or null */
template <class T> static const Alias *alias_in(const T &i, Name name)
{
    for (const Alias *a : i.types)
        if (a->name == name)
            return a;
    return nullptr;
}

static bool declares_type(const Trait &t, Name name)
{
    return alias_in(t, name);
}

/* t or a supertrait of it declares the type */
bool Program::has_type(const Trait &t, Name name)
{
    constexpr uint32_t deepest = 100;
    if (declares_type(t, name))
        return true;
    if (depth > deepest)
        return false;
    depth++;
    bool found = false;
    for (const Path *super : t.supertraits) {
        const Trait *of = unit.trait_of_path(*super);
        found = found || (of && has_type(*of, name));
    }
    depth--;
    return found;
}

TraitRef Program::declaring(const TraitRef &from, Name name)
{
    constexpr uint32_t deepest = 100;
    if (!from || depth > deepest)
        return {};
    if (declares_type(*from.trait, name))
        return from;
    depth++;
    TraitRef found;
    /* (`trait A: B + C<Self::Name>`: only B is asked) */
    for (const Path *super : from.trait->supertraits) {
        const Trait *of = unit.trait_of_path(*super);
        if (!found && of && has_type(*of, name))
            found = declaring(super_ref(from, *super), name);
    }
    depth--;
    return found;
}

/* ---- bounds ---- */

/* from, and what its supertraits are, where they are `wanted` */
void Program::collect_bounds(const Bound &from, const Trait &wanted,
                             OwnedArray<Bound *> &out)
{
    constexpr uint32_t deepest = 100;
    if (!from.trait || depth > deepest || !extends(*from.trait.trait, wanted))
        return;
    auto *made = unit.pool.make<Bound>();
    *made = from;
    if (from.trait.trait == &wanted) {
        out.push_back(made);
        return;
    }
    depth++;
    const TraitRef &of = from.trait;
    const Environment *in =
        kept({.outer = of.trait->generics,
              .arguments = {.items = of.arguments.items + 1,
                            .count = of.arguments.count - 1},
              .self = of.self(),
              .trait = of});
    for (const Path *super : of.trait->supertraits) {
        const Trait *named = unit.trait_of_path(*super);
        if (named && extends(*named, wanted))
            collect_bounds({.trait = super_ref(of, *super),
                            .path = super,
                            .in = in,
                            .by = made},
                           wanted, out);
    }
    depth--;
}

void Program::collect_bounds(const List<Path *> &paths, Type *self,
                             const Environment &in, const Trait &wanted,
                             OwnedArray<Bound *> &out)
{
    constexpr uint32_t deepest = 100;
    for (const Path *path : paths) {
        const Trait *of = unit.trait_of_path(*path);
        if (!of || depth > deepest || !extends(*of, wanted))
            continue;
        /* (A: Add<B> + Add<<A as Add<B>>::Output>: the second is not asked for
           what it is itself made of) */
        bool is_inside = false;
        for (const ConvertedBound *b = converted_bound; b; b = b->outer)
            is_inside = is_inside || (b->path == path && b->self == self);
        if (is_inside) {
            bounds_skipped++;
            continue;
        }
        const uint32_t skipped = bounds_skipped;
        const bool is_nested = converted_bound != nullptr;
        const ConvertedBound now{
            .path = path, .self = self, .outer = converted_bound};
        converted_bound = &now;
        depth++;
        predicate_depth++;
        unit.quiet += static_cast<uint32_t>(is_nested);
        const TraitRef made = convert_trait(*path, self, in, false);
        unit.quiet -= static_cast<uint32_t>(is_nested);
        predicate_depth--;
        converted_bound = now.outer;
        /* (one that needs the one around it is none of what that is made of) */
        if (!is_nested || skipped == bounds_skipped)
            collect_bounds({.trait = made, .path = path, .in = &in}, wanted,
                           out);
        bounds_skipped = skipped;
        depth--;
    }
}

bool Program::names_parameter(const Bound &bound)
{
    bool found = false;
    for (Type *argument : bound.trait.arguments)
        found = found || types.resolve(argument, false)->has_parameter;
    if (!found && bound.path)
        for (const TypeBinding &binding : bound.path->last().bindings)
            found = found || convert(*binding.type, *bound.in)->has_parameter;
    return found;
}

/* the predicates that say something of the type self */
void Program::add_implied(const List<Predicate> &all, Type *self,
                          const Environment &in, bool only_marked,
                          const Trait &wanted, OwnedArray<Bound *> &out)
{
    /* (a predicate's type may need those before it) */
    Implying now{.all = all.items, .outer = implying};
    uint32_t count = all.count;
    for (const Implying *i = implying; i; i = i->outer)
        if (i->all == all.items)
            count = std::min(count, i->next);
    implying = &now;
    for (; now.next < count; now.next++) {
        const Predicate &given = all[now.next];
        if (only_marked && !given.is_implied)
            continue;
        if (types.resolve(convert(*given.type, in), false) == self)
            collect_bounds(given.bounds, self, in, wanted, out);
    }
    implying = now.outer;
}

/* I: A, where trait A: B<Item: C>, of <I as B>::Item, and of what that has */
void Program::implied_bounds(Type *self, const Trait &wanted,
                             OwnedArray<Bound *> &out)
{
    const Type *at = self;
    while (at->is(Type::Kind::Parameter) && at->parameter->from) {
        for (const Bound *same = at->parameter->by; same; same = same->other)
            for (const Bound *b = same; b; b = b->by) {
                const TraitRef &of = b->trait;
                const List<Predicate> &all = of.trait->generics.predicates;
                if (all.empty())
                    continue;
                const Environment *in =
                    kept({.outer = of.trait->generics,
                          .arguments = {.items = of.arguments.items + 1,
                                        .count = of.arguments.count - 1},
                          .self = of.self(),
                          .trait = of});
                add_implied(all, self, *in, true, wanted, out);
            }
        at = types.resolve(at->parameter->from.self(), false);
    }
    if (at->is(Type::Kind::Opaque) && at != self && at->bounds_in)
        add_implied(at->opaque_syntax().implied, self, *at->bounds_in, false,
                    wanted, out);
}

/* dyn A: A, and A's supertraits */
Match Program::match_object(const TraitRef &wanted, Type *self, bool commits,
                            const Bound *&by)
{
    if (!self->trait || !extends(*self->trait, *wanted.trait))
        return Match::None;
    OwnedArray<TraitRef> all;
    all.push_back(principal_of(*self, self));
    add_supers(all[0], all);
    const size_t mark = types.mark();
    TraitRef found;
    for (const TraitRef &own : all) {
        if (own.trait != wanted.trait)
            continue;
        bool fits = true;
        for (uint32_t i = 1; i < wanted.arguments.count; i++)
            fits = fits && types.unify(own.arguments[i], wanted.arguments[i]);
        types.undo(mark);
        if (fits && found)
            return Match::Several;
        if (fits)
            found = own;
    }
    if (!found)
        return Match::None;
    for (uint32_t i = 1; commits && i < wanted.arguments.count; i++)
        static_cast<void>(types.unify(found.arguments[i], wanted.arguments[i]));
    auto *made = unit.pool.make<Bound>();
    made->trait = found;
    by = made;
    return Match::One;
}

/* whether t is one name: what it means needs no trait */
static bool is_name(const TypeSyntax &t)
{
    return t.kind == TypeSyntax::Kind::Path && !t.path->of &&
           !t.path->as_trait && t.path->segments.count == 1 &&
           !t.path->last().has_arguments;
}

static bool has_predicates(const GenericScope &s)
{
    return s.in.outer.predicates.count || s.in.inner.predicates.count;
}

/* what the `where` predicates say of self.  (one's type may need the ones
   before it, and T::A one of T that comes later) */
void Program::predicate_bounds(GenericScope &of, Type *self,
                               const Trait &wanted, OwnedArray<Bound *> &out)
{
    uint32_t n = 0;
    const Generics *outer = &of.in.outer, *inner = &of.in.inner;
    struct Round {
        const Generics *generics;
        bool is_named;
    };
    for (const Round &round : {Round{.generics = outer, .is_named = true},
                               Round{.generics = inner, .is_named = true},
                               Round{.generics = outer, .is_named = false},
                               Round{.generics = inner, .is_named = false}})
        for (const Predicate &p : round.generics->predicates) {
            if (is_name(*p.type) != round.is_named)
                continue;
            /* (what Self is may be what is being found out) */
            if (n == of.known_subjects && !of.is_converting &&
                (of.in.self || of.in.adt || !names_self(unit, *p.type))) {
                of.is_converting = true;
                predicate_depth++;
                of.subjects[n] = types.resolve(convert(*p.type, of.in), false);
                predicate_depth--;
                of.is_converting = false;
                of.known_subjects++;
            }
            if (n < of.known_subjects &&
                (of.subjects[n] == self ||
                 /* (Arc<_>, which may be what `Arc<T>: From<U>` is of) */
                 (self->is(Type::Kind::Adt) && self->has_unknown &&
                  of.subjects[n]->is(Type::Kind::Adt) &&
                  of.subjects[n]->adt == self->adt) ||
                 (self->is(Type::Kind::Unknown) && self->is_number() &&
                  of.subjects[n]->is_number())))
                collect_bounds(p.bounds, of.subjects[n], of.in, wanted, out);
            n++;
        }
}

void Program::bounds_about(Type *self, const Trait &trait,
                           OwnedArray<Bound *> &out)
{
    /* (what `where I::IntoIter: Iterator<Item = u8>` says goes before the
       Item that IntoIterator gives its IntoIter) */
    const bool is_projected =
        self->is(Type::Kind::Parameter) && self->parameter->from;
    for (GenericScope *s = scope; s && is_projected; s = s->also)
        predicate_bounds(*s, self, trait, out);
    if (self->is(Type::Kind::Parameter)) {
        const TypeParameter &p = *self->parameter;
        if (p.is_self && scope)
            collect_bounds({.trait = scope->in.trait}, trait, out);
        collect_bounds(p.bounds, self, *p.bounds_in, trait, out);
        implied_bounds(self, trait, out);
    }
    if (self->is(Type::Kind::Opaque)) {
        if (!self->bounds_in)
            self->bounds_in = kept(environment_of(
                types.definition(self->function, self->arguments)));
        collect_bounds(self->opaque_syntax().bounds, self, *self->bounds_in,
                       trait, out);
    }
    for (GenericScope *s = scope; s && !is_projected; s = s->also)
        predicate_bounds(*s, self, trait, out);
}

Match Program::match_bounds(const TraitRef &wanted, bool commits,
                            const Bound *&by)
{
    by = nullptr;
    Type *self = types.resolve(wanted.self(), false);
    if (self->is(Type::Kind::Object)) {
        const Match found = match_object(wanted, self, commits, by);
        if (found != Match::None)
            return found;
    }
    /* (where f64: Mul<T>, of a literal too) */
    bool may_be_subject = false;
    for (const GenericScope *s = scope; s; s = s->also)
        may_be_subject = may_be_subject || has_predicates(*s);
    if ((!scope && !self->is(Type::Kind::Opaque)) ||
        (!self->has_parameter && !may_be_subject))
        return Match::None;
    OwnedArray<Bound *> bounds;
    const uint32_t skipped = bounds_skipped;
    bounds_about(self, *wanted.trait, bounds);
    size_t before = types.mark();
    Bound *chosen = nullptr;
    for (Bound *bound : bounds) {
        if (names_parameter(*bound) == takes_concrete)
            continue;
        size_t mark = types.mark();
        bool fits = true, is_same = chosen != nullptr;
        for (uint32_t i = 0; i < wanted.arguments.count; i++) {
            Type *argument = bound->trait.arguments[i];
            is_same =
                is_same && types.resolve(argument, false) ==
                               types.resolve(chosen->trait.arguments[i], false);
            fits = fits && types.unify(argument, wanted.arguments[i]);
        }
        types.undo(mark);
        if (!fits)
            continue;
        /* (T: A + B, both of which are C) */
        if (is_same) {
            bound->other = chosen->other;
            chosen->other = bound;
            continue;
        }
        if (chosen)
            return Match::Several;
        chosen = bound;
    }
    if (!chosen)
        return Match::None;
    bounds_skipped = skipped;
    by = chosen;
    for (uint32_t i = 0; commits && i < wanted.arguments.count; i++)
        static_cast<void>(
            types.unify(by->trait.arguments[i], wanted.arguments[i]));
    if (!commits)
        types.undo(before);
    return Match::One;
}

/* whether a bound's Item<T> = U says what `named` is */
bool Program::is_binding_of(const TypeBinding &binding, const Bound &of,
                            const Associated &named)
{
    if (binding.name != named.name ||
        binding.arguments.count != named.arguments.count)
        return false;
    const Associated bound = associated(of.trait, binding, *of.in);
    for (uint32_t i = 0; i < bound.arguments.count; i++)
        if (types.resolve(bound.arguments[i], false) !=
            types.resolve(named.arguments[i], false))
            return false;
    return true;
}

/* the type `name` of `of` asks for itself, or for ever larger ones */
void Program::refuse_itself(Location at, const TraitRef &of, Name name)
{
    has_met_itself = true;
    if (allows_itself)
        return;
    if (unit.quiet) {
        unit.hushed++;
        return;
    }
    const Spelled as(types, of);
    /* (what grows is too long to read) */
    constexpr size_t longest = 100;
    if (strlen(as.c_str()) > longest)
        unit.error(at, "E0275", "overflow evaluating the type `%.*s::%.*s`",
                   unit.length_of(of.trait->name), unit.text_of(of.trait->name),
                   unit.length_of(name), unit.text_of(name));
    else
        unit.error(at, "E0275", "overflow evaluating the type `%.*s` of `%s`",
                   unit.length_of(name), unit.text_of(name), as.c_str());
}

Type *Program::projected_as(const TypeSyntax &is, const Environment &in,
                            const TraitRef &from)
{
    /* (rustc's recursion_limit; it may be for larger types each time) */
    constexpr uint32_t deepest = 128;
    uint32_t depth_of_it = 0;
    OwnedArray<Type *> arguments;
    for (Type *argument : from.arguments)
        arguments.push_back(types.resolve(argument, false));
    for (const Projecting *p = projecting; p; p = p->next) {
        bool is_same = p->is == &is && p->from.trait == from.trait;
        for (uint32_t i = 0; is_same && i < arguments.size(); i++)
            is_same = p->from.arguments[i] == arguments[i];
        depth_of_it += static_cast<uint32_t>(p->is == &is);
        ends_projecting = ends_projecting || depth_of_it > deepest;
        if (is_same || ends_projecting)
            return nullptr;
    }
    const Projecting now{.is = &is,
                         .from = {.trait = from.trait,
                                  .arguments = {.items = arguments.data(),
                                                .count = arguments.size()}},
                         .next = projecting};
    projecting = &now;
    Type *made = convert(is, in);
    projecting = now.next;
    ends_projecting = ends_projecting && projecting;
    return made;
}

Type *Program::bounded_type(const Bound &by, const Associated &named)
{
    const Name name = named.name;
    Type *self = TypeTable::known(by.trait.self());
    if (self->is(Type::Kind::Object))
        return object_type(*self, by.trait, name);
    for (const Bound *same = &by; same; same = same->other)
        for (const Bound *b = same; b; b = b->by)
            if (b->path)
                for (const TypeBinding &binding : b->path->last().bindings)
                    if (is_binding_of(binding, *b, named) &&
                        type_owner(*b->trait.trait, name) == by.trait.trait)
                        /* (where it is itself, that says nothing) */
                        if (Type *is =
                                projected_as(*binding.type, *b->in, by.trait))
                            return is;
    OwnedArray<Type *> arguments;
    for (Type *argument : by.trait.arguments)
        arguments.push_back(types.resolve(argument, false));
    OwnedArray<Type *> own;
    for (Type *argument : named.arguments)
        own.push_back(types.resolve(argument, false));
    if (!scope)
        open_scope({});
    for (Type *t = scope->projected; t; t = t->parameter->next) {
        const TypeParameter &p = *t->parameter;
        bool is_same = p.name == name && p.from.trait == by.trait.trait;
        for (uint32_t i = 0; is_same && i < arguments.size(); i++)
            is_same = p.from.arguments[i] == arguments[i];
        for (uint32_t i = 0; is_same && i < own.size(); i++)
            is_same = p.own[i] == own[i];
        if (is_same)
            return t;
    }
    TypeParameter made{.name = name,
                       .from = {.trait = by.trait.trait,
                                .arguments = unit.pool.list(arguments)},
                       .own = unit.pool.list(own),
                       .by = &by,
                       .next = scope->projected};
    const Alias &declared = *alias_in(*by.trait.trait, name);
    made.bounds = declared.bounds;
    made.may_be_unsized = declared.may_be_unsized;
    for (const Path *bound : declared.bounds) {
        const Trait *of = unit.trait_of_path(*bound);
        if (of && extends(*of, *sized_trait))
            made.may_be_unsized = false;
    }
    const List<Type *> of_trait{.items = made.from.arguments.items + 1,
                                .count = arguments.size() - 1};
    made.bounds_in = kept({.outer = by.trait.trait->generics,
                           .inner = declared.generics,
                           .arguments = joined(of_trait, made.own),
                           .self = made.from.self(),
                           .trait = made.from});
    scope->projected = types.parameter(made);
    return scope->projected;
}

Type *Program::projected(const TypeParameter &p)
{
    constexpr uint32_t deepest = 100;
    if (projection_depth > deepest || !p.from)
        return types.unit_type;
    projection_depth++;
    OwnedArray<Type *> arguments;
    for (Type *argument : p.from.arguments)
        arguments.push_back(types.erase(types.resolve(argument, false)));
    TraitRef erased{.trait = p.from.trait,
                    .arguments = unit.pool.list(arguments)};
    OwnedArray<Type *> own;
    for (Type *argument : p.own)
        own.push_back(types.erase(types.resolve(argument, false)));
    GenericScope *asker = scope;
    scope = nullptr;
    const bool was_erased = std::exchange(is_erased, true);
    /* (a type the bounds do not hold for is not instantiated with) */
    Type *found = nullptr;
    Match match = project(
        erased, {.name = p.name, .arguments = unit.pool.list(own)}, found);
    scope = asker;
    is_erased = was_erased;
    Type *result = types.unit_type;
    if (match == Match::One && found)
        result = types.erase(found);
    projection_depth--;
    return result;
}

/* ---- associated types ---- */

void Program::add_declaring(TraitRef &found, const TraitRef &own,
                            bool &is_ambiguous)
{
    if (!own)
        return;
    if (!found) {
        found = own;
        return;
    }
    is_ambiguous = is_ambiguous || found.trait != own.trait;
    /* (one may have an `impl A` where the other has what it is) */
    const size_t mark = types.mark();
    for (uint32_t i = 0; i < own.arguments.count && !is_ambiguous; i++)
        is_ambiguous = types.resolve(found.arguments[i], false) !=
                           types.resolve(own.arguments[i], false) &&
                       !types.unify(found.arguments[i], own.arguments[i]);
    types.undo(mark);
}

void Program::ambiguous_type(const PathSegment &s, Name name)
{
    unit.error(s.at, "E0221",
               "ambiguous associated type `%.*s` in bounds of `%.*s`",
               unit.length_of(name), unit.text_of(name), unit.length_of(s.name),
               unit.text_of(s.name));
}

/* whether the trait or a supertrait of it has a type of the name: only such a
   one's arguments are looked at, which may name the type (T: A, T: B<T::X>) */
bool Program::may_declare(const Path &bound, Name name)
{
    const Trait *of = unit.trait_of_path(bound);
    if (!of)
        return true;
    bool may = declares_type(*of, name);
    for (const Path *super : of->supertraits)
        may = may || may_declare(*super, name);
    return may;
}

TraitRef Program::trait_declaring(const PathSegment &s, Name name,
                                  const Environment &in)
{
    TraitRef found;
    bool is_ambiguous = false;
    if (unit.is_named(s.name, "Self")) {
        if (!in.trait || declares_type(*in.trait.trait, name))
            return in.trait;
        for (const Path *super : in.trait.trait->supertraits)
            add_declaring(found, declaring(super_ref(in.trait, *super), name),
                          is_ambiguous);
        if (is_ambiguous)
            ambiguous_type(s, name);
        /* (else the function's `where Self: A` may) */
        if (found || is_ambiguous || in.inner.predicates.empty())
            return found;
    }
    Type *of = type_of_segment(s, in);
    if (!of)
        return {};
    for (const Generics *generics : {&in.inner, &in.outer}) {
        bool is_here = false;
        for (const Generic &g : *generics) {
            if (g.name != s.name)
                continue;
            is_here = true;
            for (const Path *bound : g.bounds)
                if (may_declare(*bound, name))
                    add_declaring(
                        found,
                        declaring(convert_trait(*bound, of, in, false), name),
                        is_ambiguous);
        }
        if (is_here)
            break;
    }
    for (const Generics *generics : {&in.inner, &in.outer})
        for (const Predicate &p : generics->predicates) {
            const Path *path = p.type->path;
            if (p.type->kind != TypeSyntax::Kind::Path || path->of ||
                path->segments.count != 1 || path->segments[0].name != s.name)
                continue;
            for (const Path *bound : p.bounds)
                if (may_declare(*bound, name))
                    add_declaring(
                        found,
                        declaring(convert_trait(*bound, of, in, false), name),
                        is_ambiguous);
        }
    if (is_ambiguous)
        ambiguous_type(s, name);
    return found;
}

/* <t as Pointee>::Metadata: what a pointer to a t has beside its address */
Type *Program::metadata_of(Type *t)
{
    Type *tail = unsized_tail(t);
    if (!tail || (tail->is(Type::Kind::Parameter) && is_said_sized(tail)))
        return types.unit_type;
    if (!tail->is(Type::Kind::Object))
        return types.usize;
    return types.adt(lang_adt("dyn_metadata"), {.items = &tail, .count = 1});
}

bool Program::is_thin(Type *t)
{
    const Trait *pointee = core_trait("Pointee");
    if (!pointee)
        return false;
    Type *metadata = associated_type(open_ref(*pointee, t),
                                     {.name = unit.intern("Metadata")});
    return metadata && TypeTable::known(metadata) == types.unit_type;
}

List<Type *> Program::joined(const List<Type *> &outer,
                             const List<Type *> &inner)
{
    if (inner.empty())
        return outer;
    OwnedArray<Type *> all;
    for (Type *argument : outer)
        all.push_back(argument);
    for (Type *argument : inner)
        all.push_back(argument);
    return unit.pool.list(all);
}

static bool is_open(const Associated &named)
{
    bool is_open = false;
    for (Type *argument : named.arguments)
        is_open = is_open || TypeTable::known(argument)->is_open();
    return is_open;
}

/* <T as A>::Item<?>, where the result is known to be <T as A>::Item<u8> */
void Program::take_arguments(const Projection &p)
{
    const Type *result = TypeTable::known(p.result);
    if (!result->is(Type::Kind::Parameter))
        return;
    const TypeParameter &is = *result->parameter;
    if (is.from.trait != p.from.trait || is.name != p.named.name)
        return;
    for (uint32_t i = 0; i < is.own.count; i++)
        static_cast<void>(types.unify(p.named.arguments[i], is.own[i]));
}

Match Program::project(const TraitRef &from, const Associated &named,
                       Type *&result)
{
    const Match found = project_itself(from, named, result);
    const Bound *by = nullptr;
    if (found != Match::None || match_concrete(from, true, by) != Match::One ||
        is_open(named))
        return found;
    result = bounded_type(*by, named);
    return Match::One;
}

Match Program::project_itself(const TraitRef &from, const Associated &named,
                              Type *&result)
{
    const Name name = named.name;
    result = nullptr;
    const Bound *by = nullptr;
    Match bounded = match_bounds(from, true, by);
    if (bounded == Match::One && is_open(named))
        return Match::Several;
    if (bounded == Match::One)
        result = bounded_type(*by, named);
    if (bounded != Match::None)
        return bounded;
    if (const Type *of = TypeTable::known(from.self());
        of->is_coroutine() && is_resumed_by(*of, *from.trait)) {
        const ClosureType &c = *of->closure;
        result = c.result;
        if (unit.is_named(name, "Item") || unit.is_named(name, "Yield"))
            result = c.yielded;
        return Match::One;
    }
    if (from.trait->marker == Marker::Callable) {
        Type *f = TypeTable::known(from.self());
        if (f->is(Type::Kind::Reference)) {
            const Match by_element =
                project(with_self(from, f->element), named, result);
            if (by_element != Match::None)
                return by_element;
        }
        if (f->is(Type::Kind::Definition))
            result = signature_of(f).result;
        else if (f->is(Type::Kind::Function))
            result = f->element;
        else if (f->is(Type::Kind::Closure))
            result = f->closure->result;
        if (result)
            return Match::One;
    }
    if (from.trait->marker == Marker::AsyncCallable) {
        if (TypeTable::known(from.self())->is_open())
            return Match::Several;
        result = async_result(from, name);
        if (result)
            return Match::One;
    }
    if (from.trait->marker == Marker::Field) {
        const Match found = satisfies_field(*TypeTable::known(from.self()));
        if (found == Match::One)
            result = type_of_field(*TypeTable::known(from.self()), name);
        if (found != Match::None)
            return found;
    }
    if (from.trait == discriminant_trait) {
        const Type *t = TypeTable::known(from.self());
        if (t->is_open())
            return Match::Several;
        if (t->is(Type::Kind::Parameter))
            t = types.erase(from.self());
        /* (repr(isize), as an enum without a representation says) */
        const bool is_enum = t->is(Type::Kind::Adt) && t->adt->is_enum;
        result = types.isize;
        if (t->is_coroutine()) {
            result = types.named(unit.intern("u32"));
            return Match::One;
        }
        if (!is_enum)
            result = types.named(unit.intern("u8"));
        if (is_enum && t->adt->representation.number)
            result = types.named(t->adt->representation.number);
        return Match::One;
    }
    if (from.trait == pointee_trait) {
        if (TypeTable::known(from.self())->is_open())
            return Match::Several;
        Type *tail = unsized_tail(from.self());
        if (tail && tail->is(Type::Kind::Parameter)) {
            /* (its own type, until what is instantiated with is known) */
            auto *made = unit.pool.make<Bound>();
            made->trait = with_self(from, tail);
            result = bounded_type(*made, named);
            return Match::One;
        }
        result = metadata_of(from.self());
        return Match::One;
    }
    FoundImpl found;
    Match match = find_impl(from, true, found);
    if (match != Match::One)
        return match;
    const Impl *own = found.impl;
    const Alias *is = alias_in(*own, name);
    for (const MatchedImpl &general : found.general) {
        if (is)
            break;
        own = general.impl;
        is = alias_in(*own, name);
        found.arguments = general.arguments;
    }
    if (!is) {
        if (!own->module->in_core && alias_in(*from.trait, name) &&
            !alias_in(*from.trait, name)->type)
            unit.hushed++; /* (it is not there: E0046) */
        /* (associated_type_defaults) */
        is = alias_in(*from.trait, name);
        /* (where Self: Sized, of a type without: only what is never made
           names it) */
        if (is && !is->type &&
            unit.asks_size(is->generics, unit.intern("Self"))) {
            result = types.unit_type;
            return Match::One;
        }
        if (!is || !is->type)
            return Match::None;
        const List<Type *> of_trait{.items = from.arguments.items + 1,
                                    .count = from.arguments.count - 1};
        result =
            convert(*is->type, {.outer = from.trait->generics,
                                .inner = is->generics,
                                .arguments = joined(of_trait, named.arguments),
                                .self = from.self(),
                                .trait = from,
                                .module = from.trait->module});
        return Match::One;
    }
    /* (another impl may say otherwise of what a parameter stands for) */
    bool is_open_type = false;
    for (Type *argument : from.arguments)
        is_open_type =
            is_open_type || types.resolve(argument, false)->has_parameter;
    if ((is->is_default || own->is_partial) && is_open_type) {
        auto *made = unit.pool.make<Bound>();
        made->trait = from;
        result = bounded_type(*made, named);
        return Match::One;
    }
    result =
        projected_as(*is->type,
                     {.outer = own->generics,
                      .inner = is->generics,
                      .arguments = joined(found.arguments, named.arguments),
                      .self = from.self(),
                      .trait = from,
                      .module = own->module},
                     from);
    if (!result) {
        /* (else check_endless() says which of the impl's types it is) */
        if (own->was_followed || own->module->in_core)
            refuse_itself(is->type->at, from, name);
        else
            unit.hushed++;
        result = types.unit_type;
    }
    return Match::One;
}

/* a parameter of an impl that nothing but its bounds decides is not known as
   long as what they are of is not (`I::Item: A<B = U>`): t, which was made
   in `since`, has such a one, and no projection made since then will say it */
bool Program::is_half_known(Type &t, const Asked &since)
{
    const Type *is = TypeTable::known(&t);
    if (is->is(Type::Kind::Unknown)) {
        if (is->serial < since.serial)
            return false;
        /* (one that was there may be found to be a newer one) */
        for (Type *argument : since.of.arguments)
            if (types.contains(argument, is))
                return false;
        return !is_projected(*is, since);
    }
    if (!is->has_unknown)
        return false;
    bool found = is->element && is_half_known(*is->element, since);
    for (Type *argument : is->arguments)
        found = found || is_half_known(*argument, since);
    return found;
}

/* ... of a type that is known or will be */
bool Program::is_projected(const Type &unknown, const Asked &since)
{
    for (size_t i = since.first; i < since.last; i++) {
        const Projection p = projections[i];
        if (TypeTable::known(p.result) != &unknown)
            continue;
        /* (what it is of was there before it) */
        Asked before = since;
        before.last = i;
        bool is_half = false;
        for (Type *argument : p.from.arguments)
            is_half = is_half || is_half_known(*argument, before);
        if (!is_half)
            return true;
    }
    return false;
}

Type *Program::associated_type(const TraitRef &from, const Associated &named)
{
    TraitRef own = declaring(from, named.name);
    if (!own)
        return nullptr;
    Type *result = nullptr;
    const uint32_t serial = types.serial();
    const size_t asked = projections.size();
    const Match found = project(own, named, result);
    /* (another crate may say what it is) */
    if (found == Match::None && coherent_in)
        return types.unknown();
    if (result && found == Match::One &&
        is_half_known(*result, {.of = own,
                                .serial = serial,
                                .first = asked,
                                .last = projections.size()})) {
        /* (it asks for its parts again) */
        projections.resize(asked);
        projections.push_back({.from = own,
                               .named = named,
                               .result = result,
                               .depth = settling_depth});
    }
    if (found != Match::Several)
        return result;
    result = types.unknown();
    projections.push_back({.from = own,
                           .named = named,
                           .result = result,
                           .depth = settling_depth});
    return result;
}

void Program::misses_generics(Location at, const TraitRef &of, Name name)
{
    unit.error(at, "E0107", "missing generics for associated type `%.*s::%.*s`",
               unit.length_of(of.trait->name), unit.text_of(of.trait->name),
               unit.length_of(name), unit.text_of(name));
}

Type *Program::associated_type(const TraitRef &from, const PathSegment &s,
                               const Environment &in)
{
    TraitRef own = declaring(from, s.name);
    if (!own)
        return nullptr;
    const Alias &declared = *alias_in(*own.trait, s.name);
    unit.require_stable(s.at, declared.at, *own.trait->module);
    if (!in.allows_unknown && !declared.generics.lifetimes.empty() &&
        s.lifetimes.empty())
        misses_generics(s.at, own, s.name);
    const List<Type *> arguments = arguments_of(s, declared.generics, in);
    if (written_aliases && !declared.generics.empty()) {
        const List<Type *> outer{.items = own.arguments.items + 1,
                                 .count = own.arguments.count - 1};
        written_aliases->push_back(
            {.at = s.at,
             .generics = &declared.generics,
             .first = outer.count,
             .in = {.outer = own.trait->generics,
                    .inner = declared.generics,
                    .arguments = joined(outer, arguments),
                    .self = own.self(),
                    .trait = own,
                    .module = own.trait->module}});
    }
    return associated_type(own, {.name = s.name, .arguments = arguments});
}

Associated Program::associated(const TraitRef &from, const TypeBinding &binding,
                               const Environment &in)
{
    Associated made{.name = binding.name};
    const TraitRef own = declaring(from, binding.name);
    if (own && !binding.is_made)
        unit.require_stable(binding.at, alias_in(*own.trait, binding.name)->at,
                            *own.trait->module);
    if (!own)
        return made;
    const Generics &generics = alias_in(*own.trait, binding.name)->generics;
    if ((!generics.empty() && binding.arguments.empty()) ||
        (!generics.lifetimes.empty() && binding.lifetimes.empty()))
        misses_generics(binding.at, own, binding.name);
    if (binding.arguments.empty())
        return made;
    const PathSegment s{.name = binding.name,
                        .at = binding.at,
                        .has_arguments = true,
                        .arguments = binding.arguments};
    made.arguments = arguments_of(s, generics, in);
    return made;
}

Type *Program::inherent_type(Type *of, const PathSegment &s,
                             const Environment &in)
{
    for (Impl *i : unit.typed_impls) {
        const Alias *is = alias_in(*i, s.name);
        List<Type *> arguments;
        if (!is ||
            !match_impl(*i, {.arguments = unit.pool.list(&of, 1)}, arguments))
            continue;
        const Environment own{
            .outer = i->generics,
            .inner = is->generics,
            .arguments = joined(arguments, arguments_of(s, is->generics, in)),
            .self = of,
            .module = i->module};
        if (written_aliases)
            written_aliases->push_back({.at = s.at,
                                        .generics = &is->generics,
                                        .first = arguments.count,
                                        .in = own});
        return convert(*is->type, own);
    }
    return nullptr;
}

Type *Program::associated_type(Type *of, const PathSegment &s,
                               const Environment &in)
{
    if (TypeTable::known(of)->is(Type::Kind::Unknown))
        return nullptr;
    if (Type *own = inherent_type(of, s, in))
        return own;
    for (Trait *t : unit.traits) {
        if (!declares_type(*t, s.name))
            continue;
        TraitRef from = open_ref(*t, of);
        if (satisfies(from, false) != Match::None)
            return associated_type(from, s, in);
    }
    return nullptr;
}

/* ---- impls ---- */

Type *Program::self_of(Impl &i, const Environment &in)
{
    if (i.generics.empty() && i.type)
        return i.type;
    Type *self = convert(*i.self_type, in);
    if (i.generics.empty())
        i.type = self;
    return self;
}

/* what the impl says of its type alone: no type of another form fits */
static bool may_be_for(const TypeSyntax &written, const Type &t)
{
    if (t.is(Type::Kind::Unknown))
        return true;
    switch (written.kind) {
    case TypeSyntax::Kind::Reference:
        return t.is(Type::Kind::Reference) &&
               t.is_mutable == written.is_mutable;
    case TypeSyntax::Kind::Pointer:
        return t.is(Type::Kind::Pointer) && t.is_mutable == written.is_mutable;
    case TypeSyntax::Kind::Array:
        return t.is(Type::Kind::Array);
    case TypeSyntax::Kind::Slice:
        return t.is(Type::Kind::Slice);
    case TypeSyntax::Kind::Tuple:
        return t.is(Type::Kind::Tuple);
    case TypeSyntax::Kind::Never:
        return t.is(Type::Kind::Never);
    default:
        return true;
    }
}

/* whether all types that t may become are of the form it has now */
static bool has_form(const Type &t)
{
    switch (t.kind) {
    case Type::Kind::Bool:
    case Type::Kind::Character:
    case Type::Kind::Integer:
    case Type::Kind::Float:
    case Type::Kind::Str:
    case Type::Kind::Never:
    case Type::Kind::Tuple:
    case Type::Kind::Array:
    case Type::Kind::Slice:
    case Type::Kind::Reference:
    case Type::Kind::Pointer:
    case Type::Kind::Adt:
    case Type::Kind::Function:
        return true;
    case Type::Kind::Constant:
        return !t.has_unknown;
    default:
        return false;
    }
}

/* false: t is of another form than all types of an impl's header.  (most impls
   of a trait like From are refused here, before anything is made for them) */
static bool may_be_of_form(const Type *form, const Type &t)
{
    if (!form)
        return true;
    if (t.is(Type::Kind::Unknown))
        return t.unknown == Type::Unknown::Any || form->is_number();
    if (t.is(Type::Kind::Opaque))
        return true;
    /* (it may be another that is not evaluated yet, or a list of parts) */
    if (form->is(Type::Kind::Constant))
        return !t.is(Type::Kind::Constant) || t.element != form->element ||
               !t.arguments.empty() || !form->arguments.empty() ||
               t.length == form->length;
    if (t.kind != form->kind || t.adt != form->adt)
        return false;
    if (t.is(Type::Kind::Tuple))
        return t.arguments.count + t.length ==
               form->arguments.count + form->length;
    return !t.is_number() || &t == form;
}

/* in: nothing is known of i's arguments yet, but in.self is what it is for */
void Program::find_forms(Impl &i, const Environment &in)
{
    i.has_forms = true;
    OwnedArray<Type *> header;
    header.push_back(in.self);
    if (i.trait && i.trait->generics.count > 0) {
        const TraitRef trait = convert_trait(*i.trait_path, in.self, in, false);
        for (uint32_t n = 1; n < trait.arguments.count; n++)
            header.push_back(trait.arguments[n]);
    }
    OwnedArray<const Type *> forms;
    for (Type *of : header) {
        const Type *t = TypeTable::known(of);
        if (names_missing || !has_form(*t)) {
            t = nullptr;
        } else if (t->has_unknown) {
            /* (its unknowns are gone after the item) */
            Type *form = unit.pool.made(*t);
            if (t->is(Type::Kind::Tuple))
                form->length = t->arguments.count;
            form->element = nullptr;
            form->arguments = {};
            t = form;
        }
        forms.push_back(t);
    }
    i.forms = unit.pool.list(forms);
}

bool Program::match_header(Impl &i, const TraitRef &wanted, Environment &in)
{
    in.self = self_of(i, in);
    if (!i.has_forms)
        find_forms(i, in);
    bool matches = types.unify(in.self, wanted.self());
    if (!matches || wanted.arguments.count < 2)
        return matches;
    in.trait = {};
    if (!i.trait_arguments.empty())
        in.trait = {.trait = i.trait, .arguments = i.trait_arguments};
    else
        in.trait = convert_trait(*i.trait_path, in.self, in, false);
    bool is_known = i.generics.empty();
    for (const Type *t : in.trait.arguments)
        is_known = is_known && !t->has_unknown;
    if (is_known)
        i.trait_arguments = in.trait.arguments;
    for (uint32_t n = 1; n < wanted.arguments.count; n++)
        matches =
            matches && types.unify(in.trait.arguments[n], wanted.arguments[n]);
    return matches;
}

/* false: what i is for is of another form, which is seen without its
   arguments */
bool Program::may_be_header(const Impl &i, const TraitRef &wanted)
{
    if (!may_be_for(*i.self_type, *TypeTable::known(wanted.self())))
        return false;
    const uint32_t count = std::min(i.forms.count, wanted.arguments.count);
    for (uint32_t n = 0; n < count; n++)
        if (!may_be_of_form(i.forms[n], *TypeTable::known(wanted.arguments[n])))
            return false;
    return true;
}

/* whether an impl or a bound is it: <A as B>::C in one, of an A that is not
   known yet, is no error of the function that asks */
class Trying
{
  public:
    explicit Trying(Unit &of) : unit(of), hushed(of.hushed)
    {
    }
    ~Trying()
    {
        if (!unit.quiet)
            unit.hushed = hushed;
    }
    Trying(const Trying &) = delete;
    Trying &operator=(const Trying &) = delete;

  private:
    Unit &unit;
    uint32_t hushed;
};

bool Program::match_impl(Impl &i, const TraitRef &wanted,
                         List<Type *> &arguments)
{
    const Trying now(unit);
    /* an impl of bounds on itself would be asked without end */
    constexpr uint32_t usual = 100, deepest_ever = 400, most = 1u << 16;
    const uint32_t deepest =
        std::clamp(unit.root->recursion_limit, usual, deepest_ever);
    if (depth > deepest)
        matches_cut++;
    if (depth > deepest || has_overflowed || i.names_missing ||
        !may_be_header(i, wanted))
        return false;
    /* (nor may two bounds each ask for two more, and so on) */
    if (!matching)
        matches_made = 0;
    if (++matches_made > most) {
        refuse_endless(i.at, "whether this impl is meant");
        return false;
    }
    matching++;
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{
        .outer = i.generics,
        .arguments = {.items = unknown.data(), .count = i.generics.count},
        .module = i.module};
    depth++;
    size_t mark = types.mark(), projected = projections.size();
    const bool missed = names_missing;
    names_missing = false;
    const bool were_open = has_open_constants;
    has_open_constants = false;
    bool matches = match_header(i, wanted, in);
    /* (T is found behind `{ T + 1 }`, and what `T::A` is once T is) */
    if (matches && (has_open_constants || projections.size() != projected))
        matches = match_header(i, wanted, in);
    has_open_constants = has_open_constants || were_open;
    Unmet missing;
    matches = matches && !fails(i.generics, 0, in, missing) && !names_missing;
    i.names_missing = names_missing;
    names_missing = missed;
    if (matches) {
        for (Type *&argument : unknown)
            argument = types.resolve(argument, false);
        arguments = unit.pool.list(unknown);
    } else {
        types.undo(mark);
    }
    projections.resize(projected);
    depth--;
    matching--;
    if (!matching)
        answers_serial++;
    return matches;
}

/* what a trait of its own may be for, of &T, Box<T> and Pin<T>, is T */
Type *Program::inside_fundamental(Type *t, const Module *own) const
{
    for (;;) {
        t = TypeTable::known(t);
        if (own && is_own_type(*t, *own))
            return t;
        if (t->is(Type::Kind::Reference))
            t = t->element;
        else if (is_box(*t) || is_lang(*t, "pin") ||
                 (t->is(Type::Kind::Adt) && t->adt->is_fundamental &&
                  !t->arguments.empty()))
            t = t->arguments[0];
        else
            return t;
    }
}

/* whether t is the crate's */
bool is_own_type(const Type &t, const Module &root)
{
    if (t.is(Type::Kind::Adt))
        return t.adt->module->root() == &root;
    return t.is(Type::Kind::Object) && t.trait &&
           t.trait->module->root() == &root;
}

/* whether the impls that are there say it all: neither a crate after this one,
   which has types that something unknown may be, nor a later version of one
   before it may have another (reference.items.impl.trait.orphan-rule) */
bool Program::is_knowable(const TraitRef &wanted) const
{
    const Trait &trait = *wanted.trait;
    if (&trait == sized_trait || trait.marker == Marker::Callable ||
        trait.is_fundamental)
        return true;
    bool is_own = trait.module->root() == coherent_in;
    for (Type *argument : wanted.arguments) {
        const Type *t = inside_fundamental(argument, coherent_in);
        if (t->is(Type::Kind::Unknown))
            return false;
        is_own = is_own || is_own_type(*t, *coherent_in);
    }
    return is_own;
}

/* what is known of `wanted` where another crate may have an impl that is not
   here: `impl !A for T` says that none has, and what does not have a trait's
   supertraits does not have the trait */
Match Program::satisfies_unknown(const TraitRef &wanted)
{
    if (TypeTable::known(wanted.self())->is_open())
        return Match::Several;
    for (const Path *super : wanted.trait->supertraits)
        if (satisfies(super_ref(wanted, *super), false) == Match::None)
            return Match::None;
    return Match::Several;
}

/* `impl !A for T` is for it, or an impl that is only reserved */
bool Program::has_refusal(const TraitRef &wanted, bool is_reserved)
{
    if (TypeTable::known(wanted.self())->is_open())
        return false;
    bool refuses = false;
    for (Impl *i = wanted.trait->first_refusal; i && !refuses;
         i = i->next_of_trait) {
        List<Type *> arguments;
        const size_t mark = types.mark();
        refuses =
            i->is_reserved == is_reserved && match_impl(*i, wanted, arguments);
        types.undo(mark);
    }
    return refuses;
}

/* Impl::forms, of one that has not been asked for yet */
void Program::make_forms(Impl &i)
{
    if (i.has_forms)
        return;
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{
        .outer = i.generics,
        .arguments = {.items = unknown.data(), .count = i.generics.count},
        .module = i.module};
    in.self = self_of(i, in);
    find_forms(i, in);
}

/* false: the headers of a and b are of forms that no type has both of */
bool Program::may_forms_meet(Impl &a, Impl &b)
{
    make_forms(a);
    make_forms(b);
    const uint32_t count = std::min(a.forms.count, b.forms.count);
    for (uint32_t n = 0; n < count; n++)
        if (a.forms[n] && !may_be_of_form(b.forms[n], *a.forms[n]))
            return false;
    return true;
}

bool Program::overlaps(Impl &a, Impl &b)
{
    if (!may_forms_meet(a, b))
        return false;
    coherent_in = a.module->root();
    has_negative_coherence =
        unit.has_feature(*coherent_in, "with_negative_coherence");
    /* (what an associated type of the first's own parameter is, is known only
       where the other's type is asked for: so each is asked) */
    const bool does = may_overlap(a, b) && may_overlap(b, a);
    coherent_in = nullptr;
    return does;
}

bool Program::may_overlap(Impl &a, Impl &b)
{
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < a.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{
        .outer = a.generics,
        .arguments = {.items = unknown.data(), .count = a.generics.count},
        .module = a.module};
    in.self = self_of(a, in);
    in.trait = convert_trait(*a.trait_path, in.self, in, false);
    size_t mark = types.mark();
    List<Type *> arguments;
    Unmet missing;
    has_open_constants = false;
    bool does = match_impl(b, in.trait, arguments) &&
                !fails(a.generics, 0, in, missing);
    /* (`{ N + 1 }` of any N: not known to be the same) */
    does = does && !has_open_constants;
    types.undo(mark);
    return does;
}

/* whether b is for all that a is for, whatever a's generics are */
bool Program::is_part_of(Impl &a, Impl &b)
{
    GenericScope *asker = scope;
    Environment in{.module = a.module};
    open_generics(a.generics, in);
    in.self = self_of(a, in);
    /* (where Self: B) */
    scope->in.self = in.self;
    in.trait = convert_trait(*a.trait_path, in.self, in, false);
    const size_t mark = types.mark();
    List<Type *> arguments;
    bool is = match_impl(b, in.trait, arguments);
    /* (nor does it take from b that it may be called in a constant) */
    if (is && b.is_constant) {
        Unmet missing;
        const Environment around{
            .outer = b.generics, .arguments = arguments, .module = b.module};
        is = a.is_constant &&
             !conditions_fail(b.generics, 0, around, Constness::Maybe, missing);
    }
    types.undo(mark);
    scope = asker;
    return is;
}

bool may_have_twin(const Impl &i)
{
    const TypeSyntax &t = *i.self_type;
    if (t.kind == TypeSyntax::Kind::Object)
        return true;
    if (t.kind != TypeSyntax::Kind::Path || t.path->of)
        return false;
    const List<TypeSyntax *> &arguments = t.path->last().arguments;
    return !arguments.empty() && arguments[0]->kind == TypeSyntax::Kind::Object;
}

/* whether two impls of a trait are for the same types and arguments */
bool Program::is_same_header(Impl &a, Impl &b)
{
    if (a.generics.count != b.generics.count)
        return false;
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < a.generics.count; n++)
        unknown.push_back(types.unknown());
    const size_t before = types.mark();
    std::array<TraitRef, 2> headers;
    for (uint32_t k = 0; k < headers.size(); k++) {
        Impl *of = &a;
        if (k)
            of = &b;
        Environment in{
            .outer = of->generics,
            .arguments = {.items = unknown.data(), .count = unknown.size()},
            .module = of->module};
        in.self = self_of(*of, in);
        headers[k] = convert_trait(*of->trait_path, in.self, in, false);
    }
    bool same = types.mark() == before;
    for (uint32_t n = 0; same && n < headers[0].arguments.count; n++)
        same = types.unify(headers[0].arguments[n], headers[1].arguments[n]);
    /* (nothing had to be found out) */
    same = same && types.mark() == before;
    types.undo(before);
    return same && !differ_in_binders(a, b);
}

bool Program::match_self(Impl &i, Type *t, List<Type *> &arguments)
{
    return match_impl(
        i, {.trait = nullptr, .arguments = {.items = &t, .count = 1}},
        arguments);
}

/* whether t shows all that is left to find out about it.  what the closures in
   it take and give it does not: what of that is not known yet goes to `open` */
static bool is_settled(TypeTable &types, Type *t, uint32_t depth,
                       OwnedArray<Type *> &open)
{
    constexpr uint32_t deepest = 50;
    t = types.resolve(t, false);
    if (depth > deepest)
        return false;
    if (!t->has_closure)
        return true;
    if (t->closure) {
        const ClosureType &c = *t->closure;
        if (!c.result || !is_settled(types, c.result, depth + 1, open))
            return false;
        if (Type *result = types.resolve(c.result, false); result->has_unknown)
            open.push_back(result);
        for (Type *parameter : c.parameters) {
            if (!is_settled(types, parameter, depth + 1, open))
                return false;
            Type *known = types.resolve(parameter, false);
            if (known->has_unknown)
                open.push_back(known);
        }
    }
    if (t->element && !is_settled(types, t->element, depth + 1, open))
        return false;
    for (Type *argument : t->arguments)
        if (!is_settled(types, argument, depth + 1, open))
            return false;
    return true;
}

static bool has_newer(const Type &t, uint32_t serial)
{
    if (!t.has_unknown)
        return false;
    if (t.is(Type::Kind::Unknown))
        return t.serial >= serial;
    bool found = t.element && has_newer(*t.element, serial);
    for (const Type *argument : t.arguments)
        found = found || has_newer(*argument, serial);
    return found;
}

/* where the answer to wanted is or is to be; null: it may still change */
Program::Answer *Program::answer_for(const TraitRef &wanted,
                                     OwnedArray<Type *> &open)
{
    if (!matching || coherent_in || (scope && scope->is_converting))
        return nullptr;
    uint64_t hash = address_of(wanted.trait);
    for (Type *argument : wanted.arguments) {
        if (!is_settled(types, argument, 0, open))
            return nullptr;
        hash = common::hash_combine(
            hash, TypeTable::hash_of(types.resolve(argument, false)));
    }
    return &answers[hash % answers.size()];
}

/* t, a part of an answer, has no unknown that the question made, nor a closure
   with one that the question, which has `open`, does not show */
bool Program::is_answered(Type *t, uint32_t first_newer,
                          const OwnedArray<Type *> &open)
{
    OwnedArray<Type *> own;
    if (!is_settled(types, t, 0, own) ||
        has_newer(*types.resolve(t, false), first_newer))
        return false;
    for (const Type *one : own) {
        bool is_shown = false;
        for (const Type *known : open)
            is_shown = is_shown || TypeTable::is_same(one, known);
        if (!is_shown)
            return false;
    }
    return true;
}

/* whether wanted, resolved, is a question in the middle of whose answer it is,
   but for which unknowns are in it: an impl of D<(A, B)> where D<A> asks what
   has D<_> again, and what it would find is no new answer */
bool Program::is_searched(const TraitRef &wanted) const
{
    for (const TraitRef &one : open_searches) {
        bool is_same = one.trait == wanted.trait &&
                       one.arguments.count == wanted.arguments.count;
        OwnedArray<const Type *> names;
        for (uint32_t n = 0; is_same && n < wanted.arguments.count; n++)
            is_same = TypeTable::is_renamed(one.arguments[n],
                                            wanted.arguments[n], names);
        if (is_same)
            return true;
    }
    return false;
}

Match Program::find_impl(const TraitRef &wanted, bool commits, FoundImpl &out)
{
    OwnedArray<Type *> asked;
    bool is_open = false;
    for (Type *argument : wanted.arguments) {
        asked.push_back(types.resolve(argument, false));
        is_open = is_open || asked.back()->has_unknown;
    }
    if (!is_open || retraced)
        return find_known_impl(wanted, commits, out);
    const TraitRef now{
        .trait = wanted.trait,
        .arguments = {.items = asked.data(), .count = asked.size()}};
    if (is_searched(now)) {
        matches_cut++;
        return Match::Several;
    }
    open_searches.push_back(now);
    const Match match = find_known_impl(wanted, commits, out);
    open_searches.pop_back();
    return match;
}

/* ... which is the first to ask it */
Match Program::find_known_impl(const TraitRef &wanted, bool commits,
                               FoundImpl &out)
{
    Answer *kept = nullptr;
    OwnedArray<Type *> open;
    if (!retraced)
        kept = answer_for(wanted, open);
    if (!kept)
        return search_impls(wanted, commits, out);
    bool is_known = kept->is_erased == is_erased &&
                    kept->serial == answers_serial && kept->scope == scope &&
                    kept->trait == wanted.trait &&
                    kept->open.count == open.size();
    for (uint32_t n = 0; is_known && n < open.size(); n++)
        is_known = TypeTable::is_same(kept->open[n], open[n]);
    for (uint32_t n = 0; is_known && n < wanted.arguments.count; n++)
        is_known = TypeTable::is_same(
            kept->wanted[n], types.resolve(wanted.arguments[n], false));
    if (is_known) {
        out = kept->found;
        return kept->match;
    }
    OwnedArray<Type *> arguments;
    for (Type *argument : wanted.arguments)
        arguments.push_back(types.resolve(argument, false));
    const uint32_t cut = matches_cut, serial = answers_serial;
    const uint32_t first_newer = types.serial();
    const size_t mark = types.mark(), constants = open_constants.size();
    const bool had_open_constants = std::exchange(has_open_constants, false);
    FoundImpl found;
    /* (as if it commits: what it would find out about the unknowns that are
       asked of is no part of the answer) */
    const Match match = search_impls(wanted, true, found);
    out = found;
    bool is_final = match != Match::Several && cut == matches_cut &&
                    serial == answers_serial && !has_overflowed &&
                    !has_open_constants && constants == open_constants.size() &&
                    !types.found_older(mark, first_newer);
    has_open_constants = has_open_constants || had_open_constants;
    for (Type *argument : found.arguments)
        is_final = is_final && is_answered(argument, first_newer, open);
    for (const MatchedImpl &general : found.general)
        for (Type *argument : general.arguments)
            is_final = is_final && is_answered(argument, first_newer, open);
    if (!commits)
        types.undo(mark);
    if (!is_final)
        return match;
    *kept = {.is_erased = is_erased,
             .serial = serial,
             .scope = scope,
             .trait = wanted.trait,
             .wanted = unit.pool.list(arguments),
             .open = unit.pool.list(open),
             .match = match,
             .found = found};
    return match;
}

/* those of `found` that `only` is more special than, the most special first */
List<MatchedImpl> Program::more_general(const OwnedArray<MatchedImpl> &found,
                                        const Impl &only)
{
    OwnedArray<MatchedImpl> made;
    for (const MatchedImpl &one : found) {
        if (one.impl == &only)
            continue;
        size_t to = made.size();
        made.push_back(one);
        for (; to > 0 && is_part_of(*one.impl, *made[to - 1].impl); to--)
            made[to] = made[to - 1];
        made[to] = one;
    }
    return unit.pool.list(made);
}

Match Program::search_impls(const TraitRef &wanted, bool commits,
                            FoundImpl &out)
{
    if (!retraced)
        return search_among(wanted, commits, out);
    if (!begin_step(wanted))
        return Match::None;
    const Match found = search_among(wanted, commits, out);
    end_step();
    return found;
}

/* which of the two is meant only a type's `for<'a>` says */
void Program::refuse_binder_twins(const Impl &i)
{
    if (i.trait->is_twin_refused || coherent_in || unit.quiet)
        return;
    i.trait->is_twin_refused = true;
    Location at = i.at;
    if (checker)
        at = checker->place();
    unit.unsupported(
        at, "the use of a type that two impls are for, which differ in a "
            "`for<'a>` only");
}

Match Program::search_among(const TraitRef &wanted, bool commits,
                            FoundImpl &out)
{
    const Type *self = TypeTable::known(wanted.self());
    if (self->is_open())
        return Match::Several;
    bool is_open = false;
    for (Type *argument : wanted.arguments)
        is_open = is_open ||
                  types.resolve(TypeTable::known(argument), false)->has_unknown;
    Impl *only = nullptr;
    OwnedArray<MatchedImpl> others;
    List<TypeTable::Found> found;
    const Module *own_crate = nullptr;
    if (checker)
        own_crate = checker->crate();
    const uint64_t head = head_of(*self);
    const List<ImplEntry> all = impls_of(*wanted.trait);
    for (uint32_t n = all.count; n-- > 0;) {
        if (!may_be_for_head(all.items[n], head))
            continue;
        Impl *const i = all.items[n].impl;
        /* (what is not known in a crate, one that it does not load does not
           decide) */
        if (is_open && own_crate &&
            !Unit::knows_crate(*own_crate, *i->module->root()))
            continue;
        size_t mark = types.mark();
        List<Type *> arguments;
        if (!match_impl(*i, wanted, arguments))
            continue;
        List<TypeTable::Found> with_it;
        if (commits)
            with_it = types.found_since(mark);
        types.undo(mark);
        if (i->is_default)
            others.push_back({.impl = i, .arguments = arguments});
        if (i->is_partial)
            continue;
        /* (of an impl and one that specializes it the second is meant, once
           it is known that it is for these types) */
        /* (the first of twins, which is the last here, is meant: std writes
           the second in terms of it) */
        const bool is_twin = only && may_have_twin(*i) &&
                             may_have_twin(*only) && is_same_header(*only, *i);
        if (only && !is_twin) {
            if (!is_open && only->has_binder_twin && i->has_binder_twin)
                refuse_binder_twins(*i);
            if (!only->is_default && !i->is_default)
                return Match::Several;
            bool is_special = is_part_of(*i, *only);
            const bool is_general = is_part_of(*only, *i);
            if (!is_special && !is_general)
                return Match::Several;
            /* (T: Send, which every T is here) */
            if (is_special && is_general)
                is_special = i->generics.predicates.count >
                             only->generics.predicates.count;
            if (is_special == is_open)
                continue;
        }
        only = i;
        found = with_it;
        out.impl = i;
        out.arguments = arguments;
        if (!is_open && !wanted.trait->is_specialized && !may_have_twin(*i) &&
            !i->has_binder_twin) {
            /* (of what a closure takes) */
            types.find_again(found);
            return Match::One;
        }
    }
    if (!only)
        return Match::None;
    out.general = more_general(others, *only);
    /* (matched once: each level of a type would double the work) */
    types.find_again(found);
    return Match::One;
}

TraitRef Program::with_self(const TraitRef &of, Type *self)
{
    OwnedArray<Type *> arguments;
    for (Type *argument : of.arguments)
        arguments.push_back(argument);
    arguments[0] = self;
    return {.trait = of.trait, .arguments = unit.pool.list(arguments)};
}

Use Program::use_of(const Trait &t) const
{
    if (&t == call_shared_trait)
        return Use::Read;
    if (&t == call_mutable_trait)
        return Use::Write;
    return Use::Move;
}

const Trait *Program::trait_of_use(Use use) const
{
    if (use == Use::Read)
        return call_shared_trait;
    if (use == Use::Write)
        return call_mutable_trait;
    return call_trait;
}

Use Program::use_of_call(Type *f, int arguments)
{
    f = TypeTable::known(f);
    switch (f->kind) {
    case Type::Kind::Reference: {
        Use through = use_of_call(f->element, arguments);
        if (f->is_mutable && through != Use::Read)
            return Use::Write;
        return Use::Read;
    }
    case Type::Kind::Closure:
        return f->closure->use;
    case Type::Kind::Parameter:
    case Type::Kind::Object:
    case Type::Kind::Opaque: {
        const Bound *by = nullptr;
        if (match_bounds(open_ref(*call_shared_trait, f), false, by) !=
            Match::None)
            return Use::Read;
        if (match_bounds(open_ref(*call_mutable_trait, f), false, by) !=
            Match::None)
            return Use::Write;
        return Use::Move;
    }
    case Type::Kind::Adt: {
        TraitRef wanted = open_ref(*call_shared_trait, f);
        /* (it may have impls for other numbers of them) */
        OwnedArray<Type *> elements;
        for (int i = 0; i < arguments; i++)
            elements.push_back(types.unknown());
        Type *tuple = types.tuple(unit.pool.list(elements));
        if (arguments >= 0 && !types.unify(wanted.arguments[1], tuple))
            return Use::Move;
        if (satisfies(wanted, false) != Match::None)
            return Use::Read;
        wanted.trait = call_mutable_trait;
        if (satisfies(wanted, false) != Match::None)
            return Use::Write;
        return Use::Move;
    }
    default:
        return Use::Read;
    }
}

/* a function's name, a pointer to one or a closure, as FnOnce<(A, B)> */
Match Program::is_callable(const TraitRef &wanted, bool commits)
{
    Type *f = TypeTable::known(wanted.self());
    if (f->is_open())
        return Match::Several;
    if (f->is(Type::Kind::Reference)) {
        /* (impl all of them for &F, F: Fn, and FnMut for &mut F, F: FnMut) */
        TraitRef through = with_self(wanted, f->element);
        through.trait = call_shared_trait;
        if (f->is_mutable && wanted.trait == call_shared_trait)
            return Match::None;
        if (f->is_mutable)
            through.trait = call_mutable_trait;
        const Match by_element = satisfies(through, commits);
        FoundImpl own;
        if (by_element != Match::None)
            return by_element;
        /* (core's `impl FnMut for &mut Drain`) */
        return find_impl(wanted, commits, own);
    }
    List<Type *> parameters = f->arguments;
    if (f->is(Type::Kind::Definition)) {
        if (f->function->is_unsafe || f->function->is_variadic ||
            f->function->features)
            return Match::None;
        parameters = signature_of(f).parameters;
    } else if (f->is_coroutine()) {
        return Match::None;
    } else if (f->is(Type::Kind::Closure)) {
        const ClosureType &c = *f->closure;
        Use most = Use::Move;
        if (wanted.trait == call_shared_trait)
            most = Use::Read;
        else if (wanted.trait == call_mutable_trait)
            most = Use::Write;
        if (c.has_captures && c.use > most)
            return Match::None;
        parameters = c.parameters;
    } else if (!f->is(Type::Kind::Function) || f->convention.is_unsafe ||
               f->convention.is_variadic) {
        FoundImpl found;
        return find_impl(wanted, commits, found);
    }
    size_t mark = types.mark();
    bool fits = types.unify(types.tuple(parameters), wanted.arguments[1]);
    if (!fits || !commits)
        types.undo(mark);
    if (fits)
        return Match::One;
    return Match::None;
}

static Match match_if(bool holds)
{
    if (holds)
        return Match::One;
    return Match::None;
}

/* (T: ?Sized + Default is sized, as Default says of all that have it; and so is
   a struct that ends in one) */
Match Program::is_sized(Type *t)
{
    Type *tail = unsized_tail(t);
    if (!tail || tail == TypeTable::known(t) ||
        !tail->is(Type::Kind::Parameter))
        return match_if(!tail);
    return satisfies(standard_ref(*sized_trait, tail), false);
}

/* what is called without an impl */
static bool is_function(const Type &t)
{
    return (t.is(Type::Kind::Closure) && !t.is_coroutine()) ||
           t.is(Type::Kind::Definition) || t.is(Type::Kind::Function);
}

/* AsyncFnMut<A> as FnMut<A> */
TraitRef Program::plain_call(const TraitRef &wanted) const
{
    TraitRef plain = wanted;
    plain.trait = call_trait;
    if (wanted.trait == async_calls[static_cast<size_t>(Use::Read)])
        plain.trait = call_shared_trait;
    else if (wanted.trait == async_calls[static_cast<size_t>(Use::Write)])
        plain.trait = call_mutable_trait;
    return plain;
}

/* a function that returns a future is an AsyncFn */
Match Program::is_async_callable(const TraitRef &wanted, bool commits)
{
    const Type *f = TypeTable::known(wanted.self());
    if (f->is_open())
        return Match::Several;
    if (!is_function(*f)) {
        FoundImpl found;
        return find_impl(wanted, commits, found);
    }
    const TraitRef plain = plain_call(wanted);
    const Match match = is_callable(plain, commits);
    Type *made = nullptr;
    if (match != Match::One ||
        project(plain, {.name = unit.intern("Output")}, made) != Match::One)
        return match;
    return satisfies(open_ref(*future_trait, made), commits);
}

/* ... whose types are the future, and what that ends with */
Type *Program::async_result(const TraitRef &from, Name name)
{
    Type *of = TypeTable::known(from.self());
    if (!is_function(*of))
        return nullptr;
    Type *made = nullptr;
    if (project(plain_call(from), {.name = unit.intern("Output")}, made) !=
        Match::One)
        return nullptr;
    if (unit.is_named(name, "Output"))
        return associated_type(open_ref(*future_trait, made), {.name = name});
    if (unit.is_named(name, "CallOnceFuture") && of->is(Type::Kind::Closure))
        return once_made(of);
    return made;
}

/* the trait whose one function the coroutine t's body is */
bool Program::is_resumed_by(const Type &t, const Trait &trait) const
{
    const Trait *by = nullptr;
    switch (t.closure->coroutine) {
    case Coroutine::None:
        return false;
    case Coroutine::Async:
        by = future_trait;
        break;
    case Coroutine::Gen:
        if (&trait == fused_iterator_trait)
            return true;
        by = iterator_trait;
        break;
    case Coroutine::AsyncGen:
        by = async_iterator_trait;
        break;
    case Coroutine::Yielding:
        by = coroutine_trait;
        break;
    }
    return by == &trait;
}

/* it has the trait, for what it is resumed with */
Match Program::match_resumed(const TraitRef &wanted, bool commits)
{
    if (wanted.trait != coroutine_trait)
        return Match::One;
    const ClosureType &c = *TypeTable::known(wanted.self())->closure;
    const size_t mark = types.mark();
    const bool fits = types.unify(c.resumed, wanted.arguments[1]);
    if (!fits || !commits)
        types.undo(mark);
    return match_if(fits);
}

/* ... whose function it is */
bool Program::is_resuming(const Type &definition) const
{
    const Function &f = *definition.function;
    if (!f.trait || f.trait->functions[0] != &f)
        return false;
    const Type *of = TypeTable::known(definition.arguments[0]);
    return of->is_coroutine() && is_resumed_by(*of, *f.trait);
}

/* what a `where` says of types without a parameter, which nothing else does:
   it is taken at its word (such a function is never made) */
Match Program::match_concrete(const TraitRef &wanted, bool commits,
                              const Bound *&by)
{
    by = nullptr;
    bool has_any = false;
    for (const GenericScope *s = scope; s; s = s->also)
        has_any = has_any || has_predicates(*s);
    if (takes_concrete || !has_any)
        return Match::None;
    takes_concrete = true;
    const Match found = match_bounds(wanted, commits, by);
    takes_concrete = false;
    return found;
}

Match Program::satisfies(const TraitRef &wanted, bool commits)
{
    /* (what is asked of a type without an end is taken to hold) */
    constexpr uint32_t deepest = 400;
    if (question_depth > deepest) {
        matches_cut++;
        return Match::One;
    }
    if (coherent_in && has_negative_coherence && is_refused(wanted))
        return Match::None;
    if (coherent_in && !is_knowable(wanted))
        return satisfies_unknown(wanted);
    question_depth++;
    const Match found = satisfies_itself(wanted, commits);
    question_depth--;
    const Bound *by = nullptr;
    if (found != Match::None)
        return found;
    if (coherent_in && has_refusal(wanted, true))
        return Match::Several;
    return match_concrete(wanted, commits, by);
}

/* whether t is compared as its parts are, and by no impl of the library: that
   has its own for arrays, and the newer one's for tuples are read.  Two impls
   would be one too many where the parts are not known yet */
bool Program::compares_parts(const Type &t) const
{
    return !unit.alloc || t.is(Type::Kind::Adt) ||
           (t.is(Type::Kind::Tuple) && !unit.has_newer_library);
}

Match Program::satisfies_itself(const TraitRef &wanted, bool commits)
{
    const Trait &trait = *wanted.trait;
    Type *t = TypeTable::known(wanted.self());
    if (t->is_open() && trait.marker != Marker::Always)
        return Match::Several;
    /* (`1.0` as an `impl Into<f32>` is an f32, whatever else can be one) */
    if (prefers_single && wanted.trait == from_trait && t == types.f32) {
        Type *from = TypeTable::known(wanted.arguments[1]);
        if (from->is(Type::Kind::Unknown) &&
            from->unknown == Type::Unknown::Float)
            return match_if(types.unify(from, types.f32));
    }
    const Bound *by = nullptr;
    Match bounded = match_bounds(wanted, commits, by);
    if (bounded != Match::None)
        return bounded;
    FoundImpl found;
    if (t->is_coroutine() && is_resumed_by(*t, trait))
        return match_resumed(wanted, commits);
    switch (trait.marker) {
    case Marker::Always:
        return satisfies_auto(wanted, commits);
    case Marker::Sized:
        return is_sized(t);
    case Marker::Copy:
        if (is_primitive(*t))
            return Match::One;
        if (t->is(Type::Kind::Reference))
            return match_if(!t->is_mutable);
        if (parts_satisfy(t, trait, derive::Copy))
            return Match::One;
        return find_impl(wanted, commits, found);
    case Marker::Callable:
        return is_callable(wanted, commits);
    case Marker::AsyncCallable:
        return is_async_callable(wanted, commits);
    case Marker::Reflected:
        return match_if(t->is(Type::Kind::Object) &&
                        object_types(*t->trait).empty());
    case Marker::Tuple:
        return match_if(t->is(Type::Kind::Tuple));
    case Marker::Unsize:
        return unsizes(t, wanted.arguments[1], commits);
    case Marker::Field:
        return satisfies_field(*t);
    case Marker::Transmutable:
        return is_transmutable(wanted);
    case Marker::FunctionPointer:
        return match_if(t->is(Type::Kind::Function));
    case Marker::Integer:
        return match_if(t->is_integral());
    case Marker::Signed:
        return match_if(t->is_integral() &&
                        (t->is_signed || t->is(Type::Kind::Unknown)));
    case Marker::Unsigned:
        return match_if(t->is_integral() && !t->is_signed);
    case Marker::Float:
        return match_if(t->is_number() && !t->is_integral());
    case Marker::Primitive:
        return match_if(is_primitive(*t));
    case Marker::EqualParts:
        return match_if(compares_parts(*t) &&
                        parts_satisfy(t, *equal_trait, derive::PartialEq));
    case Marker::TotalParts:
        return match_if(compares_parts(*t) &&
                        parts_satisfy(t, *total_trait, derive::Eq));
    case Marker::CompareParts:
        return match_if(compares_parts(*t) &&
                        parts_satisfy(t, *compare_trait, derive::PartialOrd));
    case Marker::OrderParts:
        return match_if(compares_parts(*t) &&
                        parts_satisfy(t, *order_trait, derive::Ord));
    case Marker::CloneParts:
        /* (core has impls for the other types that are copied) */
        if (unit.alloc &&
            (t->is(Type::Kind::Function) || t->is(Type::Kind::Definition)))
            return Match::One;
        return match_if(parts_satisfy(t, *clone_trait, derive::Clone));
    case Marker::DebugParts:
        /* (tuples and arrays have impls in the library) */
        return match_if(t->is(Type::Kind::Adt) &&
                        parts_satisfy(t, *debug_trait, derive::Debug));
    case Marker::None:
        if (&trait == structural_trait && t->is(Type::Kind::Adt) &&
            (t->adt->derives & derive::PartialEq))
            return Match::One;
        return find_impl(wanted, commits, found);
    }
    return Match::None;
}

/* the trait that has the constant `name`: from, or a supertrait */
TraitRef Program::constant_owner(const TraitRef &from, Name name,
                                 Constant *&out)
{
    for (Constant *c : from.trait->constants)
        if (c->name == name) {
            out = c;
            return from;
        }
    TraitRef found;
    for (const Path *super : from.trait->supertraits)
        if (!found)
            found = constant_owner(super_ref(from, *super), name, out);
    return found;
}

/* T: A<C = 1> */
bool Program::constant_is(const TraitRef &of, const Constant &c,
                          const TypeBinding &binding, const Environment &in)
{
    const Type *self = types.resolve(of.self(), false);
    if (is_for_any || self->has_unknown || self->has_parameter)
        return true;
    const PathSegment s{.name = binding.name,
                        .at = binding.at,
                        .has_arguments = !binding.arguments.empty(),
                        .arguments = binding.arguments};
    Type *definition = constant_definition(c.function, of.arguments, s, in);
    Type *type = types.erase(signature_of(definition).result);
    Type *wanted = constant_from(*binding.type, type, in);
    for (Type *argument : definition->arguments)
        if (types.resolve(argument, false)->has_unknown)
            return true;
    Bits bits = 0;
    if (!is_number(*type) ||
        evaluate_associated(definition, bits) != Evaluation::Done)
        return true;
    return types.unify(types.constant(type, bits), wanted);
}

bool Program::bound_holds(const Path &bound, Type *of, const Environment &in,
                          Unmet &missing)
{
    const Trying now(unit);
    TraitRef wanted = convert_trait(bound, of, in, false);
    if (!wanted)
        return true;
    missing = {.trait = wanted};
    if (satisfies(wanted, true) == Match::None)
        return false;
    if (bound.constness == Constness::Always &&
        !is_constant(wanted, Constness::Always, missing))
        return false;
    for (const TypeBinding &binding : bound.last().bindings) {
        Constant *c = nullptr;
        const TraitRef holder = constant_owner(wanted, binding.name, c);
        if (holder) {
            if (!constant_is(holder, *c, binding, in))
                return false;
            continue;
        }
        Type *got = associated_type(wanted, associated(wanted, binding, in));
        if (!got) {
            unit.error(binding.at, "E0220", "associated type `%.*s` not found",
                       unit.length_of(binding.name),
                       unit.text_of(binding.name));
            return true;
        }
        missing.binding = binding.name;
        missing.wanted = convert(*binding.type, in);
        if (!types.unify(got, missing.wanted))
            return false;
    }
    return true;
}

void Program::failing(const Generics &generics, uint32_t first,
                      const Environment &in, OwnedArray<Unmet> &out)
{
    find_failing(generics, first, in, false, out);
}

bool Program::fails(const Generics &generics, uint32_t first,
                    const Environment &in, Unmet &missing)
{
    OwnedArray<Unmet> found;
    find_failing(generics, first, in, true, found);
    if (found.empty())
        return false;
    missing = found[0];
    return true;
}

/* only_one: the first is enough */
void Program::find_failing(const Generics &generics, uint32_t first,
                           const Environment &in, bool only_one,
                           OwnedArray<Unmet> &out)
{
    OwnedArray<uint32_t> open;
    for (uint32_t i = 0; i < generics.count; i++) {
        const Generic &g = generics[i];
        Type *argument = in.arguments[first + i];
        Unmet missing;
        if (only_one && !g.bounds.empty() &&
            TypeTable::known(argument)->is_open())
            open.push_back(i);
        if (!g.may_be_unsized && unsized_tail(argument) &&
            !is_said_sized(argument))
            out.push_back(
                {.trait = standard_ref(*sized_trait, argument), .of = g.name});
        for (const Path *bound : g.bounds) {
            if (only_one && !out.empty())
                return;
            if (bound_holds(*bound, argument, in, missing))
                continue;
            missing.of = g.name;
            out.push_back(missing);
        }
    }
    for (const Predicate &p : generics.predicates)
        for (const Path *bound : p.bounds) {
            if (only_one && !out.empty())
                return;
            /* (a type of a trait that is missing is no other error) */
            const bool follows = !out.empty();
            const uint32_t before = unit.failures();
            unit.quiet += static_cast<uint32_t>(follows);
            Unmet missing;
            const bool holds =
                bound_holds(*bound, convert(*p.type, in), in, missing);
            unit.quiet -= static_cast<uint32_t>(follows);
            if (holds || (follows && unit.failures() != before))
                continue;
            missing.predicate = &p;
            missing.bound = bound;
            out.push_back(missing);
        }
    /* (A: B, C: D<Item = A>: what A is, C has said) */
    for (const uint32_t i : open) {
        Type *argument = in.arguments[first + i];
        if (!out.empty() || TypeTable::known(argument)->is_open())
            continue;
        for (const Path *bound : generics[i].bounds) {
            Unmet missing;
            if (bound_holds(*bound, argument, in, missing))
                continue;
            missing.of = generics[i].name;
            out.push_back(missing);
        }
    }
}

/* whether more than one impl may be what a bound asks for, as nothing says what
   its type is, or an argument of its trait */
OpenQuestion Program::undecided(const Generics &generics, uint32_t first,
                                const Environment &in, uint32_t nested)
{
    OpenQuestion found;
    for (uint32_t i = 0; i < generics.count; i++)
        for (const Path *bound : generics[i].bounds)
            if (!found.asked)
                found = undecided(*bound, in.arguments[first + i], in, nested);
    for (const Predicate &p : generics.predicates)
        for (const Path *bound : p.bounds)
            if (!found.asked)
                found = undecided(*bound, convert(*p.type, in), in, nested);
    return found;
}

OpenQuestion Program::undecided(const Path &bound, Type *of,
                                const Environment &in, uint32_t nested)
{
    const TraitRef asked = convert_trait(bound, of, in, false);
    if (!asked || asked.trait == sized_trait)
        return {};
    return undecided(asked, nested);
}

/* (what the impl that has it asks is a question too) */
OpenQuestion Program::undecided(const TraitRef &asked, uint32_t nested)
{
    constexpr uint32_t deepest = 8;
    bool is_open = false;
    for (Type *argument : asked.arguments)
        is_open = is_open || types.resolve(argument, false)->has_unknown;
    if (!is_open || nested > deepest)
        return {};
    const Match match = satisfies(asked, false);
    if (match == Match::Several)
        return {.asked = asked, .is_inner = nested > 0};
    const Bound *by = nullptr;
    FoundImpl found;
    if (match == Match::None || match_bounds(asked, false, by) != Match::None ||
        find_impl(asked, false, found) != Match::One || !found.impl)
        return {};
    const Environment in = {.outer = found.impl->generics,
                            .arguments = found.arguments,
                            .self = asked.self(),
                            .module = found.impl->module};
    return undecided(found.impl->generics, 0, in, nested + 1);
}

} // namespace rust

} // extern "C++"
