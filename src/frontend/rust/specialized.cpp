/*
 * specialized.cpp: an impl of Drop, or one that takes an auto trait away, is
 * for all that the type stands for: neither for some of its arguments, nor
 * where more holds than the type itself asks for.
 */
module;

#include <initializer_list>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* 'b: 'a, of a type's own lifetimes or its impl's */
struct Outlives {
    Name longer, shorter;
};

static void orders_of(const Generics &generics, OwnedArray<Outlives> &out)
{
    for (const List<LifetimeParameter> *all :
         {&generics.lifetimes, &generics.orders})
        for (const LifetimeParameter &l : *all)
            for (const Lifetime &bound : l.bounds)
                out.push_back({.longer = l.name, .shorter = bound.name});
}

/* the place of `name` among those; their number: it is none of them */
static uint32_t place_of(List<Lifetime> in, Name name)
{
    uint32_t at = 0;
    while (at < in.count && in[at].name != name)
        at++;
    return at;
}

static uint32_t place_of(List<LifetimeParameter> in, Name name)
{
    uint32_t at = 0;
    while (at < in.count && in[at].name != name)
        at++;
    return at;
}

/* whether the impl's type names each of its lifetimes once */
static bool names_each_lifetime(const Unit &unit, const Impl &i)
{
    if (!i.self_type->path)
        return true;
    const List<Lifetime> &given = i.self_type->path->last().lifetimes;
    for (uint32_t n = 0; n < given.count; n++) {
        if (!given[n].name || unit.is_named(given[n].name, "_"))
            continue;
        if (place_of(i.generics.lifetimes, given[n].name) ==
                i.generics.lifetimes.count ||
            place_of(given, given[n].name) != n)
            return false;
    }
    return true;
}

/* what the impl says of its lifetimes that the type does not */
bool Checker::adds_order(const Impl &i, const Adt &a) const
{
    if (!i.self_type->path)
        return false;
    const List<Lifetime> &given = i.self_type->path->last().lifetimes;
    if (given.count != a.generics.lifetimes.count)
        return false;
    OwnedArray<Outlives> own, declared;
    orders_of(i.generics, own);
    orders_of(a.generics, declared);
    /* ('a: 'b and 'b: 'c say 'a: 'c) */
    for (uint32_t n = 0; n < declared.size(); n++)
        for (uint32_t k = 0; k < declared.size(); k++) {
            const Outlives longer = declared[n], shorter = declared[k];
            bool is_there = longer.shorter != shorter.longer;
            for (const Outlives &other : declared)
                is_there = is_there || (other.longer == longer.longer &&
                                        other.shorter == shorter.shorter);
            if (!is_there)
                declared.push_back(
                    {.longer = longer.longer, .shorter = shorter.shorter});
        }
    for (const Outlives &one : own) {
        const uint32_t longer = place_of(given, one.longer);
        const uint32_t shorter = place_of(given, one.shorter);
        if (longer == given.count || shorter == given.count)
            continue;
        bool is_there = false;
        for (const Outlives &other : declared)
            is_there = is_there ||
                       (other.longer == a.generics.lifetimes[longer].name &&
                        other.shorter == a.generics.lifetimes[shorter].name);
        if (!is_there)
            return true;
    }
    return false;
}

void Checker::check_unspecialized(Impl &i)
{
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{
        .outer = i.generics,
        .arguments = {.items = unknown.data(), .count = i.generics.count},
        .module = i.module};
    in.self = program.self_of(i, in);
    const Type *self = TypeTable::known(in.self);
    if (!self->is(Type::Kind::Adt))
        return;
    const Adt &a = *self->adt;
    bool is_whole = names_each_lifetime(unit, i);
    for (uint32_t n = 0; n < self->arguments.count; n++) {
        Type *argument = TypeTable::known(self->arguments[n]);
        is_whole = is_whole && argument->is(Type::Kind::Unknown);
        for (uint32_t before = 0; before < n; before++)
            is_whole = is_whole &&
                       TypeTable::known(self->arguments[before]) != argument;
    }
    /* (rustc lets it be one) */
    if (!is_whole && i.trait == program.async_drop_trait)
        return;
    if (!is_whole) {
        unit.error(i.at, "E0366", "`%.*s` impls cannot be specialized",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
        return;
    }
    if (adds_order(i, a)) {
        refuse_requirement(i, i.at);
        return;
    }
    /* (each of the type's own parameters is one of the impl's) */
    Environment own{.module = a.module};
    program.open_generics(a.generics, own);
    for (uint32_t n = 0; n < self->arguments.count; n++)
        static_cast<void>(types.unify(self->arguments[n], own.arguments[n]));
    Unmet missing;
    for (uint32_t n = 0; n < i.generics.count; n++) {
        const Generic &g = i.generics[n];
        Type *argument = types.resolve(in.arguments[n], false);
        if (!g.may_be_unsized && !g.constant &&
            program.unsized_tail(argument) && !program.is_said_sized(argument))
            refuse_requirement(i, g.at);
        for (const Path *bound : g.bounds)
            if (!program.bound_holds(*bound, argument, in, missing))
                refuse_requirement(i, bound->at);
    }
    for (const Predicate &p : i.generics.predicates)
        for (const Path *bound : p.bounds)
            if (!program.bound_holds(*bound, program.convert(*p.type, in), in,
                                     missing))
                refuse_requirement(i, bound->at);
    if (i.is_constant)
        require_constant_parts(self->adt->at, in.self);
    program.scope = nullptr;
}

/* `impl const Drop for t`: what is dropped after it can be, too */
void Checker::require_constant_parts(Location at, Type *t)
{
    Unmet missing;
    for (const Variant &v : t->adt->variants)
        for (uint32_t n = 0; n < v.fields.count; n++) {
            Type *field = program.field_type(t, v, n);
            if (program.is_constant_drop(field, Constness::Maybe, missing))
                continue;
            unit.error(at, "E0367",
                       "`%s` does not implement `[const] Destruct`",
                       Spelled(types, field).c_str());
            return;
        }
}

void Checker::refuse_requirement(const Impl &i, Location at)
{
    unit.error(at, "E0367",
               "the `%.*s` impl requires what the type it is implemented for "
               "does not",
               unit.length_of(i.trait->name), unit.text_of(i.trait->name));
}

} // namespace rust

} // extern "C++"
