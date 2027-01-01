/*
 * variances.cpp: how a struct, enum or union changes with each of its generics
 * (reference.subtyping.variance), by what its fields are.  One that a field
 * uses through the type itself is known only when that is, so the walk is done
 * again until nothing changes.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

using variance::Contravariant;
using variance::Covariant;
using variance::Invariant;

uint8_t inside(uint8_t outer, uint8_t inner)
{
    if (outer == Invariant)
        return Invariant;
    uint8_t made = 0;
    if (outer & Covariant)
        made |= inner;
    if ((outer & Contravariant) && (inner & Covariant))
        made |= Contravariant;
    if ((outer & Contravariant) && (inner & Contravariant))
        made |= Covariant;
    return made;
}

class VarianceWalk
{
  public:
    VarianceWalk(Unit &of, const Generics &own, List<uint8_t> &out)
        : unit(of), generics(own), found(out)
    {
    }
    void type(const TypeSyntax &t, uint8_t how);
    bool changes = false;
    /* only what is written: another type uses all that it is given.  first:
       where the last of them to be found was */
    bool is_written = false;
    Location first;
    /* the types that are named */
    OwnedArray<const Adt *> met;

  private:
    void add(uint32_t which, uint8_t how)
    {
        if ((found[which] | how) == found[which])
            return;
        first = at;
        found[which] |= how;
        changes = true;
    }
    void lifetime(Name name, uint8_t how);
    void path(const Path &p, uint8_t how);
    void projected(uint32_t which);
    /* all that is named in it */
    void all_of(const Path &p);

    Unit &unit;
    const Generics &generics;
    List<uint8_t> &found;
    uint32_t depth = 0;
    Location at;
};

void VarianceWalk::lifetime(Name name, uint8_t how)
{
    for (uint32_t i = 0; i < generics.lifetimes.count; i++)
        if (generics.lifetimes[i].name == name)
            add(i, how);
}

void VarianceWalk::all_of(const Path &p)
{
    if (p.of)
        type(*p.of, Invariant);
    if (p.as_trait)
        all_of(*p.as_trait);
    for (const PathSegment &s : p.segments) {
        for (const Lifetime &one : s.lifetimes)
            lifetime(one.name, Invariant);
        for (const TypeSyntax *argument : s.arguments)
            type(*argument, Invariant);
        for (const TypeBinding &b : s.bindings)
            if (b.type)
                type(*b.type, Invariant);
    }
    for (uint32_t i = 0; i < generics.count; i++)
        if (!p.of && !p.is_global && p.segments.count > 1 &&
            generics[i].name == p.segments[0].name)
            projected(i);
}

/* T::Name: what T: Trait<'a, B> says is a part of it too */
void VarianceWalk::projected(uint32_t which)
{
    const Generic &g = generics[which];
    add(generics.lifetimes.count + which, Invariant);
    if (depth)
        return;
    depth++;
    for (const Path *bound : g.bounds)
        all_of(*bound);
    depth--;
}

void VarianceWalk::path(const Path &p, uint8_t how)
{
    /* (<Self as A>::B: each may say which it is) */
    if (p.of && p.of->kind == TypeSyntax::Kind::Path && !p.of->path->of &&
        p.of->path->segments.count == 1 &&
        unit.is_named(p.of->path->last().name, "Self"))
        for (uint32_t i = 0; i < generics.lifetimes.count + generics.count; i++)
            add(i, Invariant);
    if (p.of || p.as_trait || !p.scope ||
        (is_written && p.last().has_arguments)) {
        all_of(p);
        return;
    }
    if (p.segments.count == 1 && !p.is_global) {
        /* (Self says nothing of its arguments that the other fields do not) */
        if (unit.is_named(p.segments[0].name, "Self")) {
            /* (but in what may be written to, like any other type) */
            for (uint32_t i = 0; how == Invariant && i < found.count; i++)
                add(i, Invariant);
            return;
        }
        for (uint32_t i = 0; i < generics.count; i++)
            if (generics[i].name == p.segments[0].name) {
                add(generics.lifetimes.count + i, how);
                return;
            }
    }
    const Resolved r =
        unit.resolve(p, p.segments.count, Namespace::Type, false);
    if (!r.found || r.next != p.segments.count) {
        all_of(p);
        return;
    }
    const PathSegment &s = p.last();
    const Generics *of = nullptr;
    const List<uint8_t> *own = nullptr;
    List<uint8_t> of_alias;
    if (r.found->adt) {
        of = &r.found->adt->generics;
        met.push_back(r.found->adt);
        own = &variances_of(unit, *r.found->adt);
    } else if (r.found->alias && r.found->alias->type) {
        const Alias &a = *r.found->alias;
        constexpr uint32_t deepest = 20;
        of = &a.generics;
        OwnedArray<uint8_t> none;
        none.resize(of->lifetimes.count + of->count);
        for (uint8_t &one : none)
            one = 0;
        of_alias = unit.pool.list(none);
        if (depth < deepest) {
            VarianceWalk inner(unit, a.generics, of_alias);
            inner.depth = depth + 1;
            inner.type(*a.type, Covariant);
        }
        own = &of_alias;
    }
    if (!own || (r.found->alias &&
                 r.found->alias->type->kind == TypeSyntax::Kind::Opaque)) {
        all_of(p);
        return;
    }
    for (uint32_t i = 0; i < s.lifetimes.count && i < of->lifetimes.count; i++)
        lifetime(s.lifetimes[i].name, inside(how, (*own)[i]));
    for (uint32_t i = 0; i < s.arguments.count && i < of->count; i++)
        type(*s.arguments[i], inside(how, (*own)[of->lifetimes.count + i]));
}

static bool is_plain(const Expression &length)
{
    return length.kind == Expression::Kind::Integer ||
           (length.kind == Expression::Kind::Path && length.path &&
            length.path->segments.count == 1);
}

void VarianceWalk::type(const TypeSyntax &t, uint8_t how)
{
    if (!how)
        return;
    at = t.at;
    switch (t.kind) {
    case TypeSyntax::Kind::Path:
        path(*t.path, how);
        return;
    case TypeSyntax::Kind::Reference:
        lifetime(t.lifetime.name, how);
        [[fallthrough]];
    case TypeSyntax::Kind::Pointer:
        if (t.is_mutable)
            how = Invariant;
        type(*t.element, how);
        return;
    case TypeSyntax::Kind::Array:
    case TypeSyntax::Kind::Slice:
        type(*t.element, how);
        /* (generic_const_exprs: such a length has all of them) */
        if (t.length && !is_plain(*t.length) && !unit.is_of_library(t.at) &&
            unit.has_feature(*unit.root, "generic_const_exprs"))
            for (uint32_t i = 0; i < generics.count; i++)
                add(generics.lifetimes.count + i, Invariant);
        return;
    case TypeSyntax::Kind::Tuple:
        for (const TypeSyntax *element : t.elements)
            type(*element, how);
        return;
    case TypeSyntax::Kind::Function:
        for (const TypeSyntax *element : t.elements)
            type(*element, inside(how, Contravariant));
        if (t.element)
            type(*t.element, how);
        return;
    case TypeSyntax::Kind::Object:
    case TypeSyntax::Kind::Opaque:
        for (const Lifetime &one : t.outlives)
            lifetime(one.name, how);
        for (const Path *bound : t.bounds)
            all_of(*bound);
        return;
    default:
        return;
    }
}

} // namespace

static bool is_lang(const Unit &unit, const Adt &a, const char *name)
{
    bool found = false;
    for (const LangItem &item : unit.lang_items)
        found = found || (item.adt == &a && unit.is_named(item.name, name));
    return found;
}

/* a's fields once, with what is known so far */
static void vary(Unit &unit, Adt &a)
{
    VaryingAdts &all = unit.varying;
    a.varied_in = all.round;
    all.visited.push_back(&a);
    const uint32_t lifetimes = a.generics.lifetimes.count;
    if (!a.variances.items) {
        OwnedArray<uint8_t> none;
        for (uint32_t i = 0; i < lifetimes + a.generics.count; i++)
            none.push_back(0);
        a.variances = unit.pool.list(none);
    }
    if ((a.is_phantom || is_lang(unit, a, "phantom_data")) && a.generics.count)
        a.variances[lifetimes] = Covariant;
    if (is_lang(unit, a, "unsafe_cell") && a.generics.count)
        a.variances[lifetimes] = Invariant;
    /* (around an UnsafeCell, but only a NonNull is given out) */
    if (is_lang(unit, a, "covariant_unsafe_cell") && a.generics.count) {
        a.variances[lifetimes] = Covariant;
        return;
    }
    VarianceWalk walk(unit, a.generics, a.variances);
    for (const Variant &v : a.variants)
        for (const FieldSyntax &f : v.fields)
            walk.type(*f.type, Covariant);
    all.changes = all.changes || walk.changes;
}

const List<uint8_t> &variances_of(Unit &unit, Adt &a)
{
    VaryingAdts &all = unit.varying;
    if (a.has_variances || (all.is_running && a.varied_in == all.round) ||
        (a.generics.empty() && a.generics.lifetimes.empty()))
        return a.variances;
    if (all.is_running) {
        vary(unit, a);
        return a.variances;
    }
    all.is_running = true;
    all.changes = true;
    while (all.changes) {
        all.round++;
        all.changes = false;
        all.visited.clear();
        vary(unit, a);
    }
    for (Adt *one : all.visited)
        one->has_variances = true;
    all.is_running = false;
    return a.variances;
}

void dump_variances(Unit &unit, Adt &a)
{
    static constexpr std::array<const char *, 4> signs{"*", "+", "-", "o"};
    const List<uint8_t> &how = variances_of(unit, a);
    OwnedArray<char> text;
    text.push_back('[');
    for (uint32_t i = 0; i < how.count; i++) {
        const uint32_t lifetimes = a.generics.lifetimes.count;
        Name name{};
        if (i < lifetimes)
            name = a.generics.lifetimes[i].name;
        else
            name = a.generics[i - lifetimes].name;
        if (i)
            for (const char *c = ", "; *c; c++)
                text.push_back(*c);
        if (i < lifetimes)
            text.push_back('\'');
        const std::string_view own(unit.text_of(name),
                                   static_cast<size_t>(unit.length_of(name)));
        for (const char c : own)
            text.push_back(c);
        text.push_back(':');
        text.push_back(' ');
        text.push_back(*signs[how[i]]);
    }
    text.push_back(']');
    text.push_back('\0');
    unit.error(a.at, nullptr, "%s", text.data());
}

static List<uint8_t> none_used(Unit &unit, const Generics &all)
{
    OwnedArray<uint8_t> none;
    for (uint32_t i = 0; i < all.lifetimes.count + all.count; i++)
        none.push_back(0);
    return unit.pool.list(none);
}

/* whether a is in itself, through whatever its fields name */
static bool is_cyclical(Unit &unit, const Adt &a)
{
    OwnedArray<const Adt *> open;
    open.push_back(&a);
    for (uint32_t i = 0; i < open.size(); i++) {
        const Adt &one = *open[i];
        List<uint8_t> found = none_used(unit, one.generics);
        VarianceWalk walk(unit, one.generics, found);
        for (const Variant &v : one.variants)
            for (const FieldSyntax &f : v.fields)
                walk.type(*f.type, Covariant);
        for (const Adt *met : walk.met) {
            if (met == &a)
                return true;
            bool is_known = false;
            for (const Adt *known : open)
                is_known = is_known || known == met;
            if (!is_known)
                open.push_back(met);
        }
    }
    return false;
}

/* A: B<C, D = E>: E is known if A and C are.  subject: which of the generics A
   is, or `count` if t is */
static bool constrain(Unit &unit, const Generics &all, const TypeSyntax *t,
                      uint32_t subject, const Path &bound, List<uint8_t> &used)
{
    const PathSegment &last = bound.last();
    if (last.bindings.empty())
        return false;
    List<uint8_t> named = none_used(unit, all);
    VarianceWalk walk(unit, all, named);
    walk.is_written = true;
    if (t)
        walk.type(*t, Invariant);
    else
        named[subject] = Invariant;
    for (const TypeSyntax *argument : last.arguments)
        walk.type(*argument, Invariant);
    for (uint32_t i = 0; i < used.count; i++)
        if (named[i] && !used[i])
            return false;
    VarianceWalk gives(unit, all, used);
    gives.is_written = true;
    for (const TypeBinding &b : last.bindings)
        if (b.type)
            gives.type(*b.type, Invariant);
    return gives.changes;
}

/* those that others decide, by what they are bound to be */
static void add_constrained(Unit &unit, const Generics &all,
                            List<uint8_t> &used)
{
    bool changes = true;
    while (changes) {
        changes = false;
        for (uint32_t i = 0; i < all.count; i++)
            for (const Path *bound : all[i].bounds)
                changes = constrain(unit, all, nullptr, all.lifetimes.count + i,
                                    *bound, used) ||
                          changes;
        for (const Predicate &p : all.predicates)
            for (const Path *bound : p.bounds)
                changes =
                    constrain(unit, all, p.type, 0, *bound, used) || changes;
    }
}

/* a type parameter that an alias's type does not name (with
   generic_const_exprs a constant in it is of all of them) */
void check_alias_used(Unit &unit, const Alias &a)
{
    if (a.module->root()->has_generic_constants || a.generics.is_wrong ||
        unit.has_feature(*a.module->root(), "checked_type_aliases"))
        return;
    List<uint8_t> written = none_used(unit, a.generics);
    VarianceWalk walk(unit, a.generics, written);
    walk.is_written = true;
    walk.type(*a.type, Covariant);
    for (uint32_t i = 0; i < a.generics.count; i++)
        if (const Generic &g = a.generics[i];
            !g.constant && !written[a.generics.lifetimes.count + i])
            unit.error(g.at, "E0091", "type parameter `%.*s` is never used",
                       unit.length_of(g.name), unit.text_of(g.name));
}

/* (reference.items.generics: each is used, or in a PhantomData) */
void check_generics_used(Unit &unit, Adt &a)
{
    if (a.generics.is_wrong)
        return;
    const uint32_t lifetimes = a.generics.lifetimes.count;
    const List<uint8_t> &how = variances_of(unit, a);
    List<uint8_t> known = none_used(unit, a.generics);
    for (uint32_t i = 0; i < how.count; i++)
        known[i] = how[i];
    add_constrained(unit, a.generics, known);
    for (uint32_t i = 0; i < how.count; i++) {
        if (known[i])
            continue;
        Name name{};
        Location at;
        const char *what = "lifetime";
        const char *quote = "'";
        if (i < lifetimes) {
            name = a.generics.lifetimes[i].name;
            at = a.generics.lifetimes[i].at;
        } else {
            const Generic &g = a.generics[i - lifetimes];
            if (g.constant)
                continue;
            what = "type";
            quote = "";
            name = g.name;
            at = g.at;
        }
        List<uint8_t> written = none_used(unit, a.generics);
        VarianceWalk walk(unit, a.generics, written);
        walk.is_written = true;
        Location used;
        for (const Variant &v : a.variants)
            for (const FieldSyntax &f : v.fields) {
                const bool was = written[i] != 0;
                walk.type(*f.type, Covariant);
                if (!was && written[i])
                    used = walk.first;
            }
        if (written[i] && is_cyclical(unit, a))
            unit.error(used, nullptr,
                       "%s parameter `%s%.*s` is only used recursively", what,
                       quote, unit.length_of(name), unit.text_of(name));
        else
            unit.error(at, "E0392", "%s parameter `%s%.*s` is never used", what,
                       quote, unit.length_of(name), unit.text_of(name));
    }
}

} // namespace rust

} // extern "C++"
