/*
 * regions.cpp: the regions of a type (regions.h), from its syntax and from
 * those of what it is a part of, and what a use of one type as another asks of
 * them.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

RegionTable::RegionTable(Program &of)
    : program(of), unit(of.unit), types(of.types)
{
    regions.push_back({});
    regions.push_back({.kind = Region::Kind::Static});
    binders.push_back(0);
}

/* ---- how many there are ---- */

uint32_t RegionTable::count_of(Type *t)
{
    t = TypeTable::known(t);
    uint32_t found = 0;
    switch (t->kind) {
    case Type::Kind::Reference:
        return 1 + count_of(t->element);
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::Slice:
        return count_of(t->element);
    case Type::Kind::Function:
        found = 1 + count_of(t->element);
        break;
    case Type::Kind::Adt:
        found = t->adt->generics.lifetimes.count;
        break;
    case Type::Kind::Object:
        found = 1;
        if (t->trait)
            found += 1 + t->trait->generics.lifetimes.count;
        break;
    case Type::Kind::Opaque:
        found = 1;
        break;
    case Type::Kind::Parameter:
        return static_cast<uint32_t>(!t->parameter->constant);
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures)
            found += count_of(c.type);
        return found;
    case Type::Kind::Tuple:
    case Type::Kind::Definition:
        break;
    default:
        return 0;
    }
    for (Type *argument : t->arguments)
        found += count_of(argument);
    return found;
}

uint32_t RegionTable::fresh(Region::Kind kind, Name name)
{
    regions.push_back({.kind = kind, .name = name});
    return regions.size() - 1;
}

uint32_t RegionTable::region_of(Type *parameter)
{
    for (const uint32_t region : of_parameters)
        if (regions[region].type == parameter)
            return region;
    regions.push_back({.kind = Region::Kind::Parameter, .type = parameter});
    const uint32_t made = regions.size() - 1;
    of_parameters.push_back(made);
    /* (trait A<'a> { type B: 'a; }) */
    const TraitRef &from = parameter->parameter->from;
    if (from)
        for (const Alias *a : from.trait->types)
            if (a->name == parameter->parameter->name)
                for (const Lifetime &one : a->outlives) {
                    know_bound(made, one, from);
                    /* (type B<'a>: 'a: which 'a is not in the type) */
                    for (const LifetimeParameter &p : a->generics.lifetimes)
                        if (p.name == one.name)
                            known.push_back(
                                {.longer = made, .shorter = static_region});
                }
    /* (type B: C, where C: 'static) */
    if (from)
        for (const Path *bound : parameter->parameter->bounds)
            if (const Trait *t = unit.trait_of_path(*bound);
                t && is_endless(*t, 0)) {
                known.push_back({.longer = made, .shorter = static_region});
                break;
            }
    /* (impl A<B: 'static>) */
    const Type *self = nullptr;
    if (from)
        self = TypeTable::known(from.self());
    if (self && self->is(Type::Kind::Opaque) && self->bounds_in)
        for (const Predicate &p : self->opaque_syntax().implied)
            for (const Lifetime &one : p.outlives)
                if (unit.is_named(one.name, "static") &&
                    types.resolve(program.convert(*p.type, *self->bounds_in),
                                  false) == parameter)
                    known.push_back({.longer = made, .shorter = static_region});
    return made;
}

/* the associated type outlives `one`, if that is 'static or there is one bound of
   the type parameter that says which it is */
void RegionTable::know_bound(uint32_t type, const Lifetime &one,
                             const TraitRef &from)
{
    if (unit.is_named(one.name, "static")) {
        known.push_back({.longer = type, .shorter = static_region});
        return;
    }
    if (!body)
        return;
    const Type *self = TypeTable::known(from.self());
    if (!self->is(Type::Kind::Parameter))
        return;
    /* (Self::B in the trait itself) */
    if (self->parameter->is_self && body->in.trait.trait == from.trait) {
        known.push_back({.longer = type, .shorter = lifetime(one, *body)});
        return;
    }
    const Path *found = nullptr;
    if (bounds_of(*self, *from.trait, found) != 1)
        return;
    const List<LifetimeParameter> &all = from.trait->generics.lifetimes;
    for (uint32_t i = 0; i < all.count && i < found->last().lifetimes.count;
         i++)
        if (all[i].name == one.name)
            known.push_back(
                {.longer = type,
                 .shorter = lifetime(found->last().lifetimes[i], *body)});
}

/* how often the parameter t is said to have the trait */
uint32_t RegionTable::bounds_of(const Type &t, const Trait &of,
                                const Path *&found) const
{
    uint32_t count = 0;
    if (t.parameter->from)
        return 0;
    for (const Generics *all : {&body->in.outer, &body->in.inner}) {
        for (const Generic &g : *all)
            for (const Path *bound : g.bounds)
                if (g.name == t.parameter->name &&
                    unit.trait_of_path(*bound) == &of) {
                    found = bound;
                    count++;
                }
        for (const Predicate &p : all->predicates)
            for (const Path *bound : p.bounds)
                if (p.type && p.type->kind == TypeSyntax::Kind::Path &&
                    !p.type->path->of && p.type->path->segments.count == 1 &&
                    p.type->path->last().name == t.parameter->name &&
                    unit.trait_of_path(*bound) == &of) {
                    found = bound;
                    count++;
                }
    }
    return count;
}

void RegionTable::add(Type *t, uint32_t one, OwnedArray<uint32_t> &out)
{
    t = TypeTable::known(t);
    uint32_t own = 0;
    switch (t->kind) {
    case Type::Kind::Parameter:
        if (!t->parameter->constant)
            out.push_back(region_of(t));
        return;
    case Type::Kind::Reference:
        own = 1;
        break;
    case Type::Kind::Adt:
        own = t->adt->generics.lifetimes.count;
        break;
    case Type::Kind::Object:
        own = 1;
        if (t->trait)
            own += t->trait->generics.lifetimes.count;
        break;
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures)
            add(c.type, one, out);
        return;
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::Slice:
    case Type::Kind::Function:
    case Type::Kind::Opaque:
    case Type::Kind::Tuple:
    case Type::Kind::Definition:
        break;
    default:
        return;
    }
    const auto opaque = static_cast<uint32_t>(t->is(Type::Kind::Opaque));
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer) ||
        t->is(Type::Kind::Array) || t->is(Type::Kind::Slice)) {
        for (; own > 0; own--)
            out.push_back(own_or(one));
        add(t->element, one, out);
        return;
    }
    for (uint32_t i = 0; i < own; i++)
        out.push_back(own_or(one));
    for (Type *argument : t->arguments)
        add(argument, one, out);
    if (t->is(Type::Kind::Function))
        add(t->element, one, out);
    if (opaque)
        out.push_back(own_or(one));
    if (t->is(Type::Kind::Function) || (t->is(Type::Kind::Object) && t->trait))
        out.push_back(own_or(one));
}

RegionType RegionTable::fresh(Type *t)
{
    OwnedArray<uint32_t> made;
    add_fresh(t, made);
    return {.type = t, .regions = unit.pool.list(made)};
}

/* t with new lifetimes, but that a `dyn Fn(&A)` or `fn(&A)` in it may be called
   with one of any: a parameter's of a closure, which does not say that */
RegionType RegionTable::callable(Type *t)
{
    OwnedArray<uint32_t> made;
    add_callable(t, made);
    return {.type = t, .regions = unit.pool.list(made)};
}

void RegionTable::add_callable(Type *t, OwnedArray<uint32_t> &out)
{
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer)) {
        if (t->is(Type::Kind::Reference))
            out.push_back(fresh());
        add_callable(t->element, out);
        return;
    }
    const bool is_object = t->is(Type::Kind::Object) && t->trait &&
                           t->trait->marker == Marker::Callable;
    if (!is_object && !t->is(Type::Kind::Function)) {
        add_fresh(t, out);
        return;
    }
    const uint32_t binder = new_binder(), first = out.size();
    add_fresh(t, out);
    for (uint32_t i = first + static_cast<uint32_t>(is_object);
         i + 1 < out.size(); i++)
        if (!(out[i] & bound_region) &&
            regions[out[i]].kind == Region::Kind::Found)
            out[i] = bound_by(binder);
    out[out.size() - 1] = binder;
}

bool has_no_element(const Type &t)
{
    if (!t.is(Type::Kind::Array))
        return false;
    const Type *length = TypeTable::known(t.arguments[0]);
    return length->is(Type::Kind::Constant) && !length->length;
}

RegionType RegionTable::fixed(Type *t)
{
    OwnedArray<uint32_t> made;
    add(t, static_region, made);
    return {.type = t, .regions = unit.pool.list(made)};
}

/* a lifetime that a binder of the one binds is one that the
   binder at the same place of the other does, and always the same one */
bool RegionTable::is_other_binder(const RegionType &a,
                                  const RegionType &b) const
{
    if (a.regions.count != b.regions.count)
        return false;
    for (uint32_t i = 0; i < a.regions.count; i++) {
        const uint32_t one = a.regions[i], other = b.regions[i];
        for (uint32_t k = i + 1; k < a.regions.count; k++) {
            /* (a T that is all of a `fn(&u8)` says nothing of its binder) */
            if (!(a.regions[k] & b.regions[k] & bound_region))
                continue;
            if (is_bound_by(one, a.regions[k]) !=
                is_bound_by(other, b.regions[k]))
                return true;
        }
        if (!(one & other & bound_region))
            continue;
        for (uint32_t k = i + 1; k < a.regions.count; k++)
            if ((a.regions[k] & b.regions[k] & bound_region) &&
                (a.regions[k] == one) != (b.regions[k] == other))
                return true;
    }
    return false;
}

RegionType RegionTable::instance(const RegionType &of)
{
    if (known_as(of.regions[of.regions.count - 1]) & bound_region)
        return {.type = of.type,
                .regions = opened(of.regions.items, of.regions.count,
                                  Region::Kind::Found)};
    OwnedArray<uint32_t> made, bound;
    for (const uint32_t region : of.regions) {
        uint32_t own = region;
        for (uint32_t i = 0; i < made.size(); i++)
            if ((region & bound_region) && bound[i] == region)
                own = made[i];
        if (own & bound_region)
            own = fresh();
        bound.push_back(region);
        made.push_back(own);
    }
    return {.type = of.type, .regions = unit.pool.list(made)};
}

List<uint32_t> RegionTable::opened(const uint32_t *all, uint32_t count,
                                   Region::Kind kind)
{
    const uint32_t binder = known_as(all[count - 1]);
    OwnedArray<uint32_t> bound, own, made;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t region = known_as(all[i]);
        if (is_bound_by(region, binder)) {
            uint32_t n = 0;
            while (n < bound.size() && bound[n] != region)
                n++;
            if (n == bound.size()) {
                bound.push_back(region);
                own.push_back(fresh(kind));
                regions[own[n]].of = proved;
            }
            region = own[n];
        }
        made.push_back(region);
    }
    return unit.pool.list(made);
}

/* a closure expression's types by the bound it is written for, or else by what
   is written in it */
ClosureRegions RegionTable::closure(const ClosureType &c, const RegionScope &in)
{
    const Expression &e = *c.expression;
    const uint32_t count = c.parameters.count;
    ClosureRegions made{.of = &c, .result = fresh(c.result)};
    OwnedArray<RegionType> parameters;
    const bool is_written = e.more().parameters.count == count;
    const uint32_t binds = new_binder();
    made.own_binder = binds;
    OwnedArray<RegionName> binder;
    add_binder(e.more().binder, binds, binder);
    unit.quiet++;
    if (c.bound && c.bound->last().arguments[0]->elements.count == count) {
        const PathSegment &last = c.bound->last();
        RegionScope callee{.in = *c.bound_in};
        OwnedArray<RegionName> names;
        add_binder(c.bound_binder, binds, names);
        add_binder(c.bound->binder, binds, names);
        callee.names = {.items = names.data(), .count = names.size()};
        OwnedArray<uint32_t> all;
        is_of_closure = true;
        fill_signature(last.arguments[0]->elements, c.parameters,
                       last.bindings[0].type, c.result, callee, binds, all);
        is_of_closure = false;
        const List<uint32_t> kept = unit.pool.list(all);
        uint32_t first = 0;
        for (Type *parameter : c.parameters) {
            const uint32_t own = count_of(parameter);
            if (first + own <= kept.count)
                parameters.push_back(
                    {.type = parameter,
                     .regions = {.items = kept.items + first, .count = own}});
            first += own;
        }
        if (parameters.size() == count &&
            first + count_of(c.result) == kept.count)
            made.result.regions = {.items = kept.items + first,
                                   .count = kept.count - first};
        made.binder = binds;
    }
    if (parameters.size() != count) {
        parameters.clear();
        RegionScope own{.in = in.in,
                        .arguments = in.arguments,
                        .self = in.self,
                        .outer = &in,
                        .left_out_by = binds,
                        .object = in.object,
                        .is_body = true};
        own.names = {.items = binder.data(), .count = binder.size()};
        made.binder = binds;
        for (uint32_t i = 0; i < count; i++) {
            Type *t = c.parameters[i];
            if (is_written && e.more().parameters[i].type) {
                parameters.push_back(
                    convert(*e.more().parameters[i].type, t, own));
            } else {
                RegionType left_out = fresh(t);
                if (c.has_wanted)
                    left_out = callable(t);
                parameters.push_back(left_out);
                if (!parameters.back().regions.empty()) {
                    made.binder = 0;
                    made.is_unsure = c.is_unsure;
                }
            }
        }
    }
    /* (what a dyn Fn(&A) -> B<'_> says of its result is taken to be what it
       leaves out) */
    if (c.has_wanted && !e.annotation) {
        uint32_t only = 0;
        bool is_one = true;
        for (const RegionType &p : parameters)
            for (const uint32_t region : p.regions)
                if (region & bound_region) {
                    is_one = is_one && (!only || only == region);
                    only = region;
                }
        OwnedArray<uint32_t> all;
        for (const uint32_t own : made.result.regions)
            if (only && is_one)
                all.push_back(only);
            else
                all.push_back(own);
        made.result.regions = unit.pool.list(all);
    }
    /* (|x: &'a u8| where one of any lifetime is asked for) */
    for (uint32_t i = 0; is_written && i < count; i++) {
        const Parameter &p = e.more().parameters[i];
        if (!p.type || parameters[i].regions.empty())
            continue;
        const RegionType written = convert(*p.type, c.parameters[i], in);
        bool is_other = written.regions.count == parameters[i].regions.count;
        for (uint32_t n = 0; is_other && n < written.regions.count; n++) {
            const uint32_t given = written.regions[n];
            if (!(parameters[i].regions[n] & bound_region) ||
                (given & bound_region) ||
                regions[given].kind == Region::Kind::Found)
                continue;
            not_general.push_back(p.pattern->at);
            parameters[i] = written;
            made.binder = 0;
            made.is_unsure = true;
            break;
        }
    }
    if (e.annotation) {
        const RegionScope own{
            .in = in.in,
            .names = {.items = binder.data(), .count = binder.size()},
            .arguments = in.arguments,
            .self = in.self,
            .outer = &in,
            .object = in.object,
            .is_body = true};
        const RegionType written = convert(*e.annotation, c.result, own);
        if (e.more().has_binder)
            made.result = written;
        const RegionType found = made.result;
        relate(written, found, e.annotation->at, Cause::Other);
        relate(found, written, e.annotation->at, Cause::Other);
    }
    if (&e == output_by && output.type)
        made.result = output;
    unit.quiet--;
    made.parameters = unit.pool.list(parameters);
    closure_regions.push_back(made);
    return made;
}

const ClosureRegions *RegionTable::known_closure(const Type &t) const
{
    if (t.is(Type::Kind::Closure))
        for (const ClosureRegions &one : closure_regions)
            if (one.of == t.closure)
                return &one;
    return nullptr;
}

ClosureRegions RegionTable::instance(const ClosureRegions &of,
                                     Region::Kind kind)
{
    OwnedArray<uint32_t> bound, own;
    OwnedArray<RegionType> all;
    for (uint32_t i = 0; i <= of.parameters.count; i++) {
        RegionType one = of.result;
        if (i < of.parameters.count)
            one = of.parameters[i];
        OwnedArray<uint32_t> made;
        for (uint32_t region : one.regions) {
            uint32_t n = 0;
            while (n < bound.size() && bound[n] != region)
                n++;
            const bool is_own =
                (region & bound_region) && is_bound_by(region, of.own_binder);
            if (is_own && n == bound.size()) {
                bound.push_back(region);
                own.push_back(fresh(kind));
            }
            if (is_own)
                region = own[n];
            made.push_back(region);
        }
        one.regions = unit.pool.list(made);
        all.push_back(one);
    }
    ClosureRegions made{.of = of.of, .result = all.back()};
    all.pop_back();
    made.parameters = unit.pool.list(all);
    return made;
}

CalledTypes RegionTable::called_types(const RegionType &of)
{
    Type *t = TypeTable::known(of.type);
    CalledTypes made;
    OwnedArray<uint32_t> all;
    if (const ClosureRegions *its = known_closure(*t)) {
        for (const RegionType &parameter : its->parameters)
            append(parameter, all);
        append(its->result, all);
        all.push_back(its->binder);
        made.parameters = t->closure->parameters;
        made.result = t->closure->result;
        made.is_unsure = its->is_unsure;
    } else if (t->is(Type::Kind::Definition) && !t->function->is_variadic) {
        const RegionSignature own = signature(t, false, called_at);
        pointer_to(*t->function, own, all);
        OwnedArray<Type *> parameters;
        for (const RegionType &parameter : own.parameters)
            parameters.push_back(parameter.type);
        made.parameters = unit.pool.list(parameters);
        made.result = own.result.type;
    } else if (t->is(Type::Kind::Function)) {
        append(of, all);
        made.parameters = t->arguments;
        made.result = t->element;
    } else if (t->is(Type::Kind::Parameter)) {
        return called_parameter(*t);
    } else if (t->is(Type::Kind::Object) &&
               t->trait->marker == Marker::Callable &&
               t->arguments.count == 2) {
        const Type *takes = TypeTable::known(t->arguments[0]);
        if (!takes->is(Type::Kind::Tuple))
            return made;
        /* (the first is how long it is there) */
        for (uint32_t i = 1; i < of.regions.count; i++)
            all.push_back(of.regions[i]);
        made.parameters = takes->arguments;
        made.result = t->arguments[1];
    }
    made.regions = unit.pool.list(all);
    return made;
}

/* F: Fn(A) -> B, in the one bound that the body has of it */
CalledTypes RegionTable::called_parameter(const Type &t)
{
    if (!body || t.parameter->from)
        return {};
    const Path *found = nullptr;
    const Predicate *of = nullptr;
    uint32_t count = 0;
    for (const Generics *all : {&body->in.outer, &body->in.inner}) {
        for (const Generic &g : *all)
            for (const Path *bound : g.bounds)
                if (g.name == t.parameter->name &&
                    bound->last().is_parenthesized) {
                    found = bound;
                    count++;
                }
        for (const Predicate &p : all->predicates)
            for (const Path *bound : p.bounds)
                if (p.type && p.type->kind == TypeSyntax::Kind::Path &&
                    !p.type->path->of && p.type->path->segments.count == 1 &&
                    p.type->path->last().name == t.parameter->name &&
                    bound->last().is_parenthesized) {
                    found = bound;
                    of = &p;
                    count++;
                }
    }
    if (count != 1)
        return {};
    const Trait *trait = unit.trait_of_path(*found);
    if (!trait || trait->marker != Marker::Callable)
        return {};
    RegionScope in{.in = body->in,
                   .arguments = body->arguments,
                   .self = body->self,
                   .outer = body};
    OwnedArray<RegionName> names;
    const uint32_t binder = new_binder();
    if (of)
        add_binder(of->binder, binder, names);
    add_binder(found->binder, binder, names);
    in.names = {.items = names.data(), .count = names.size()};
    const PathSegment &last = found->last();
    const List<TypeSyntax *> &takes = last.arguments[0]->elements;
    CalledTypes made;
    OwnedArray<Type *> parameters;
    OwnedArray<uint32_t> all;
    unit.quiet++;
    for (const TypeSyntax *one : takes)
        parameters.push_back(program.convert(*one, in.in));
    made.parameters = unit.pool.list(parameters);
    made.result = program.convert(*last.bindings[0].type, in.in);
    fill_signature(takes, made.parameters, last.bindings[0].type, made.result,
                   in, binder, all);
    unit.quiet--;
    all.push_back(binder);
    made.regions = unit.pool.list(all);
    return made;
}

CalledTypes RegionTable::called(const RegionType &of)
{
    CalledTypes made = called_types(of);
    if (made.result)
        made.regions = instance(RegionType{.regions = made.regions}).regions;
    return made;
}

/* t is called by one that asks for `bound` of it */
void RegionTable::call_as(const RegionType &t, const Path &bound,
                          const RegionScope &in)
{
    asked_count++;
    const PathSegment &last = bound.last();
    if (!last.is_parenthesized)
        return;
    const CalledTypes its = called_types(t);
    if (!its.result ||
        last.arguments[0]->elements.count != its.parameters.count)
        return;
    RegionScope inner{
        .in = in.in, .arguments = in.arguments, .self = in.self, .outer = &in};
    OwnedArray<RegionName> names;
    const uint32_t binder = new_binder();
    add_binder(bound.binder, binder, names);
    inner.names = {.items = names.data(), .count = names.size()};
    OwnedArray<uint32_t> given;
    fill_signature(last.arguments[0]->elements, its.parameters,
                   last.bindings[0].type, its.result, inner, binder, given);
    given.push_back(binder);
    call_with(its, {.items = given.data(), .count = given.size()},
              *unit.trait_of_path(bound));
}

void RegionTable::call_with(const CalledTypes &its, const List<uint32_t> &given,
                            const Trait &of)
{
    if (given.count != its.regions.count)
        return;
    if (its.is_unsure) {
        become(its.regions.items, given.items, given.count);
        return;
    }
    const Trait *const around = std::exchange(proved, &of);
    const List<uint32_t> any =
        opened(given.items, given.count, Region::Kind::Placeholder);
    proved = around;
    OwnedArray<uint32_t> has;
    for (const uint32_t region : its.regions)
        has.push_back(known_as(region));
    if (!(has.back() & bound_region)) {
        /* (all that are bound are its own) */
        const uint32_t binder = new_binder();
        for (const uint32_t region : has)
            if (region & bound_region)
                binders[region & ~bound_region] = binder;
        has[has.size() - 1] = binder;
    }
    const List<uint32_t> some =
        opened(has.data(), has.size(), Region::Kind::Found);
    uint32_t first = 0;
    for (Type *parameter : its.parameters) {
        const uint32_t own = count_of(parameter);
        if (own)
            relate(parameter, some.items + first, any.items + first,
                   variance::Invariant, called_at, Cause::Other);
        first += own;
    }
    if (count_of(its.result))
        relate(its.result, some.items + first, any.items + first,
               variance::Covariant, called_at, Cause::Other);
}

void RegionTable::prove_coerced(uint32_t from)
{
    unit.quiet++;
    called_for = Cause::Usage;
    for (uint32_t i = from; i < coerced.size(); i++) {
        const RegionType of = coerced[i].of, to = coerced[i].to;
        const Type *t = TypeTable::known(to.type);
        const List<uint32_t> own{.items = to.regions.items + 1,
                                 .count = to.regions.count - 1};
        called_at = coerced[i].at;
        const Type *from_type = TypeTable::known(of.type);
        if (from_type->is(Type::Kind::Object) && from_type->trait == t->trait) {
            relate(of, to, called_at, Cause::Usage);
            continue;
        }
        if (t->trait->marker == Marker::Callable) {
            const CalledTypes its = called_types(of);
            if (its.result)
                call_with(its, own, *t->trait);
            continue;
        }
        proved = t->trait;
        const List<uint32_t> any =
            opened(own.items, own.count, Region::Kind::Placeholder);
        RegionTrait asked{.of = t->trait};
        uint32_t first = t->trait->generics.lifetimes.count;
        asked.lifetimes = {.items = any.items, .count = first};
        OwnedArray<RegionType> all;
        OwnedArray<Type *> types_of;
        types_of.push_back(of.type);
        for (uint32_t n = 0; n < t->trait->generics.count; n++) {
            Type *argument = t->arguments[n];
            const uint32_t count = count_of(argument);
            types_of.push_back(argument);
            all.push_back(
                {.type = argument,
                 .regions = {.items = any.items + first, .count = count}});
            first += count;
        }
        asked.arguments = {.items = all.data(), .count = all.size()};
        prove_asked(of, asked,
                    {.trait = t->trait, .arguments = unit.pool.list(types_of)});
        proved = nullptr;
    }
    called_for = Cause::Other;
    coerced.resize(from);
    unit.quiet--;
}

void RegionTable::items(const RegionType &of, const RegionType &item,
                        Location at)
{
    if (!of.type || item.regions.empty())
        return;
    const Name name = unit.intern("Item");
    TraitRef from = program.standard_ref(*program.iterator_trait,
                                         TypeTable::known(of.type));
    OwnedArray<uint32_t> found;
    next_object = 0;
    if (!fill_associated(of, from, name, item.type, found) ||
        found.size() != item.regions.count)
        return;
    relate({.type = item.type,
            .regions = {.items = found.data(), .count = found.size()}},
           item, at, Cause::Other);
}

/* ---- parts ---- */

RegionType RegionTable::argument(const RegionType &of, uint32_t i)
{
    const Type *t = TypeTable::known(of.type);
    uint32_t first = 0;
    if (t->is(Type::Kind::Adt))
        first = t->adt->generics.lifetimes.count;
    if (t->is(Type::Kind::Object))
        first = 1 + t->trait->generics.lifetimes.count;
    for (uint32_t n = 0; n < i; n++)
        first += count_of(t->arguments[n]);
    return of.part(first, t->arguments[i], count_of(t->arguments[i]));
}

RegionType RegionTable::element(const RegionType &of)
{
    Type *to = TypeTable::known(of.type)->element;
    return of.part(0, to, count_of(to));
}

RegionType RegionTable::target(const RegionType &of, Type *t)
{
    const Type *from = TypeTable::known(of.type);
    RegionType found;
    if (from->is(Type::Kind::Reference))
        found = of.part(1, t, count_of(from->element));
    else if (from->is(Type::Kind::Pointer))
        found = {.type = t, .regions = of.regions};
    else if (program.is_box(*from))
        found = argument(of, 0);
    if (!found.type || found.regions.count != count_of(t))
        return fresh(t);
    found.type = t;
    return found;
}

RegionType RegionTable::field(const RegionType &of, const Variant &v,
                              uint32_t i, Type *t)
{
    Type *whole = TypeTable::known(of.type);
    if (!count_of(t))
        return {.type = t};
    if (whole->is(Type::Kind::Tuple))
        return argument(of, i);
    if (!whole->is(Type::Kind::Adt))
        return fresh(t);
    RegionScope in{.in = Program::environment_of_adt(whole), .self = of};
    OwnedArray<RegionName> names;
    const Generics &all = whole->adt->generics;
    for (uint32_t n = 0; n < all.lifetimes.count; n++)
        names.push_back(
            {.name = all.lifetimes[n].name, .region = of.regions[n]});
    OwnedArray<RegionType> arguments;
    for (uint32_t n = 0; n < whole->arguments.count; n++)
        arguments.push_back(argument(of, n));
    in.names = {.items = names.data(), .count = names.size()};
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    return convert(*v.fields[i].type, t, in);
}

/* ---- from syntax ---- */

uint32_t RegionTable::left_out(const RegionScope &in)
{
    if (in.left_out_by)
        return bound_by(in.left_out_by);
    if (in.left_out)
        return in.left_out;
    return fresh(made_kind);
}

uint32_t RegionTable::lifetime(const Lifetime &one, const RegionScope &in)
{
    uint32_t found = 0;
    if (!one.name || unit.is_named(one.name, "_"))
        found = left_out(in);
    else if (unit.is_named(one.name, "static"))
        return static_region;
    for (const RegionScope *at = &in; at && !found; at = at->outer)
        for (const RegionName &named : at->names)
            if (named.name == one.name)
                found = named.region;
    if (!found)
        found = fresh();
    if (seen && !(found & bound_region))
        seen->push_back(found);
    return found;
}

RegionType RegionTable::convert(const TypeSyntax &syntax, Type *actual,
                                const RegionScope &in)
{
    OwnedArray<uint32_t> made;
    next_object = in.object;
    fill(syntax, actual, in, made);
    return {.type = actual, .regions = unit.pool.list(made)};
}

RegionType RegionTable::convert_argument(const Trait &of, uint32_t which,
                                         const OwnedArray<uint32_t> &lifetimes,
                                         const TypeSyntax &syntax, Type *actual,
                                         const RegionScope &in)
{
    if (which >= of.generics.count)
        return convert(syntax, actual, in);
    OwnedArray<uint32_t> made;
    next_object = object_of(of.generics, which, lifetimes.data(), in);
    fill(syntax, actual, in, made);
    return {.type = actual, .regions = unit.pool.list(made)};
}

void RegionTable::fill(const TypeSyntax &s, Type *actual, const RegionScope &in,
                       OwnedArray<uint32_t> &out)
{
    constexpr uint32_t deepest = 50;
    actual = TypeTable::known(actual);
    const uint32_t before = out.size(), wanted = count_of(actual);
    if (!wanted)
        return;
    depth++;
    const bool is_filled = depth < deepest && filled(s, actual, in, out);
    depth--;
    next_object = in.object;
    if (is_filled && out.size() - before == wanted)
        return;
    out.resize(before);
    add_fresh(actual, out);
    if (!is_of_closure || s.kind != TypeSyntax::Kind::Path ||
        (!s.path->of && !s.path->as_trait && s.path->segments.count == 1))
        return;
    /* (<A as B<'a>>::C, where 'a is any: not known) */
    bool names_any = names_lifetime(*s.path, Name{});
    for (const RegionScope *from = &in; from; from = from->outer)
        for (const RegionName &one : from->names)
            names_any = names_any || names_lifetime(*s.path, one.name);
    if (names_any)
        for (uint32_t i = before; i < out.size(); i++)
            out[i] = 0;
}

bool RegionTable::filled(const TypeSyntax &s, Type *actual,
                         const RegionScope &in, OwnedArray<uint32_t> &out)
{
    const uint32_t object = next_object;
    next_object = in.object;
    switch (s.kind) {
    case TypeSyntax::Kind::Reference: {
        if (!actual->is(Type::Kind::Reference))
            return false;
        const uint32_t region = lifetime(s.lifetime, in);
        out.push_back(region);
        /* (in a body the one of `&dyn A` is found, but for a closure's of any
           lifetime) */
        next_object = region;
        if (in.is_body && !(region & bound_region) &&
            (!s.lifetime.name || unit.is_named(s.lifetime.name, "_")))
            next_object = 0;
        fill(*s.element, actual->element, in, out);
        return true;
    }
    case TypeSyntax::Kind::Pointer:
    case TypeSyntax::Kind::Array:
    case TypeSyntax::Kind::Slice:
        if (!actual->element || actual->is(Type::Kind::Reference))
            return false;
        fill(*s.element, actual->element, in, out);
        return true;
    case TypeSyntax::Kind::Tuple:
        if (!actual->is(Type::Kind::Tuple) ||
            actual->arguments.count != s.elements.count)
            return false;
        for (uint32_t i = 0; i < s.elements.count; i++)
            fill(*s.elements[i], actual->arguments[i], in, out);
        return true;
    case TypeSyntax::Kind::Path:
        next_object = object;
        return fill_path(s, actual, in, out);
    case TypeSyntax::Kind::Function:
        return fill_function(s, actual, in, out);
    case TypeSyntax::Kind::Object:
        next_object = object;
        return fill_object(s, actual, in, out);
    case TypeSyntax::Kind::Opaque:
        return fill_opaque(s, actual, in, out);
    default:
        return false;
    }
}

/* the lifetimes that s gives, or as many as are left out */
void RegionTable::fill_lifetimes(const PathSegment &s, uint32_t count,
                                 const RegionScope &in,
                                 OwnedArray<uint32_t> &out)
{
    for (uint32_t i = 0; i < count; i++) {
        Lifetime one{.at = s.at};
        if (i < s.lifetimes.count)
            one = s.lifetimes[i];
        out.push_back(lifetime(one, in));
    }
}

void RegionTable::fill_arguments(const PathSegment &s, const Type &actual,
                                 const RegionScope &in,
                                 OwnedArray<uint32_t> &out)
{
    for (uint32_t i = 0; i < actual.arguments.count; i++) {
        if (i < s.arguments.count)
            fill(*s.arguments[i], actual.arguments[i], in, out);
        else
            add_fresh(actual.arguments[i], out);
    }
}

/* reference.lifetime-elision.trait-object.containing-type: how long a `dyn A` is
   there as the argument for which `T: 'a` is said.  own: the type's lifetimes */
uint32_t RegionTable::object_of(const Generics &all, uint32_t which,
                                const uint32_t *own,
                                const RegionScope &in) const
{
    OwnedArray<Name> bounds;
    for (const Lifetime &one : all[which].outlives)
        bounds.push_back(one.name);
    for (const Predicate &p : all.predicates)
        if (p.type && p.type->kind == TypeSyntax::Kind::Path &&
            !p.type->path->of && p.type->path->segments.count == 1 &&
            p.type->path->last().name == all[which].name)
            for (const Lifetime &one : p.outlives)
                bounds.push_back(one.name);
    if (bounds.empty())
        return in.object;
    if (bounds.size() > 1)
        return 0;
    if (unit.is_named(bounds[0], "static"))
        return static_region;
    for (uint32_t i = 0; i < all.lifetimes.count; i++)
        if (all.lifetimes[i].name == bounds[0])
            return own[i];
    return 0;
}

bool RegionTable::fill_path(const TypeSyntax &s, Type *actual,
                            const RegionScope &in, OwnedArray<uint32_t> &out)
{
    const Path &p = *s.path;
    const uint32_t object = next_object;
    next_object = in.object;
    /* (a `self` has no scope) */
    if (p.of || p.as_trait ||
        (!p.scope && !unit.is_named(p.last().name, "Self")))
        return fill_projection(p, actual, in, out);
    if (p.segments.count == 1 && !p.is_global) {
        const Name name = p.segments[0].name;
        if (unit.is_named(name, "Self")) {
            append(in.self, out);
            return true;
        }
        uint32_t which = UINT32_MAX;
        for (uint32_t i = 0; i < in.in.outer.count; i++)
            if (in.in.outer[i].name == name)
                which = i;
        for (uint32_t i = 0; i < in.in.inner.count; i++)
            if (in.in.inner[i].name == name)
                which = in.in.outer.count + i;
        if (which < in.arguments.count) {
            append(in.arguments[which], out);
            return true;
        }
    }
    const Resolved r =
        unit.resolve(p, p.segments.count, Namespace::Type, false);
    if (!r.found || r.next != p.segments.count)
        return fill_projection(p, actual, in, out);
    const PathSegment &last = p.last();
    if (r.found->adt) {
        if (!actual->is(Type::Kind::Adt) || actual->adt != r.found->adt)
            return false;
        const Generics &all = actual->adt->generics;
        const uint32_t first = out.size();
        fill_lifetimes(last, all.lifetimes.count, in, out);
        for (uint32_t i = 0; i < actual->arguments.count; i++) {
            if (i >= last.arguments.count) {
                if (last.arguments.empty() || !all[i].standard) {
                    add_fresh(actual->arguments[i], out);
                    continue;
                }
                /* struct A<T, U = B<T>> */
                RegionScope own{.in = Program::environment_of_adt(actual)};
                OwnedArray<RegionName> named;
                for (uint32_t n = 0; n < all.lifetimes.count; n++)
                    named.push_back({.name = all.lifetimes[n].name,
                                     .region = out[first + n]});
                own.names = {.items = named.data(), .count = named.size()};
                fill(*all[i].standard, actual->arguments[i], own, out);
                continue;
            }
            if (i < all.count)
                next_object = object_of(all, i, out.data() + first, in);
            fill(*last.arguments[i], actual->arguments[i], in, out);
        }
        return true;
    }
    /* (a `dyn A` as it was once written) */
    if (r.found->trait && actual->is(Type::Kind::Object)) {
        next_object = object;
        OwnedArray<Path *> bounds;
        bounds.push_back(s.path);
        return fill_object({.kind = TypeSyntax::Kind::Object,
                            .at = s.at,
                            .bounds = unit.pool.list(bounds)},
                           actual, in, out);
    }
    if (!r.found->alias || !r.found->alias->type)
        return false;
    /* type A<'a, T> = ..., with what it is given here */
    const Alias &a = *r.found->alias;
    RegionScope of{.in = {.inner = a.generics, .module = a.module},
                   .is_body = in.is_body,
                   .is_alias = true};
    OwnedArray<uint32_t> given;
    fill_lifetimes(last, a.generics.lifetimes.count, in, given);
    OwnedArray<RegionName> names;
    for (uint32_t i = 0; i < given.size(); i++)
        names.push_back(
            {.name = a.generics.lifetimes[i].name, .region = given[i]});
    of.names = {.items = names.data(), .count = names.size()};
    if (last.arguments.count > a.generics.count)
        return false;
    OwnedArray<RegionType> arguments;
    OwnedArray<Type *> erased;
    for (uint32_t i = 0; i < a.generics.count; i++) {
        /* type A<'a, T = u8> = ..: given as A<'_> */
        if (i >= last.arguments.count) {
            const TypeSyntax *standard = a.generics[i].standard;
            if (a.generics[i].constant || !standard)
                return false;
            of.arguments = {.items = arguments.data(),
                            .count = arguments.size()};
            of.in.arguments = {.items = erased.data(), .count = erased.size()};
            Type *t = program.convert(*standard, of.in);
            OwnedArray<uint32_t> own;
            fill(*standard, t, of, own);
            arguments.push_back({.type = t, .regions = unit.pool.list(own)});
            erased.push_back(t);
            continue;
        }
        if (a.generics[i].constant) {
            arguments.push_back({});
            erased.push_back(types.unknown());
            continue;
        }
        Type *t = program.convert(*last.arguments[i], in.in);
        OwnedArray<uint32_t> own;
        fill(*last.arguments[i], t, in, own);
        arguments.push_back({.type = t, .regions = unit.pool.list(own)});
        erased.push_back(t);
    }
    of.arguments = {.items = arguments.data(), .count = arguments.size()};
    of.in.arguments = unit.pool.list(erased);
    OwnedArray<uint32_t> *const outer_seen = seen;
    seen = nullptr;
    fill(*a.type, actual, of, out);
    seen = outer_seen;
    return true;
}

/* fn(&u8) -> &u8: what is left out in the parameters is the binder's, and in
   the result the one of the parameters', if that is one */
void RegionTable::fill_signature(const List<TypeSyntax *> &parameters,
                                 const List<Type *> &given,
                                 const TypeSyntax *result, Type *result_type,
                                 const RegionScope &in, uint32_t binder,
                                 OwnedArray<uint32_t> &out)
{
    OwnedArray<uint32_t> *const outer_seen = seen;
    seen = nullptr;
    RegionScope inner{.in = in.in,
                      .arguments = in.arguments,
                      .self = in.self,
                      .outer = &in,
                      .left_out_by = binder};
    const uint32_t first = out.size(), before = binders.size();
    for (uint32_t i = 0; i < parameters.count; i++)
        fill(*parameters[i], given[i], inner, out);
    inner.left_out_by = 0;
    uint32_t count = 0;
    for (uint32_t i = before; i < binders.size(); i++)
        if (binders[i] == binder) {
            count++;
            inner.left_out = bound_region | i;
        }
    if (count > 1)
        inner.left_out = 0;
    else if (!count && out.size() == first + 1)
        inner.left_out = out[first];
    if (result)
        fill(*result, result_type, inner, out);
    seen = outer_seen;
}

/* the names of a `for<'a>` */
void RegionTable::add_binder(const List<LifetimeParameter> &names,
                             uint32_t binder, OwnedArray<RegionName> &out)
{
    for (const LifetimeParameter &p : names)
        out.push_back({.name = p.name, .region = bound_by(binder)});
}

void RegionTable::add_placeholders(const List<LifetimeParameter> &names,
                                   OwnedArray<RegionName> &out)
{
    for (const LifetimeParameter &p : names) {
        const uint32_t made = fresh(Region::Kind::Placeholder);
        regions[made].of = proved;
        out.push_back({.name = p.name, .region = made});
    }
}

bool RegionTable::fill_function(const TypeSyntax &s, Type *actual,
                                const RegionScope &in,
                                OwnedArray<uint32_t> &out)
{
    if (!actual->is(Type::Kind::Function) ||
        actual->arguments.count != s.elements.count)
        return false;
    RegionScope inner{
        .in = in.in, .arguments = in.arguments, .self = in.self, .outer = &in};
    OwnedArray<RegionName> names;
    const uint32_t binder = new_binder();
    add_binder(s.binder, binder, names);
    inner.names = {.items = names.data(), .count = names.size()};
    /* (the result's are first in count_of(), but the order is only this) */
    fill_signature(s.elements, actual->arguments, s.element, actual->element,
                   inner, binder, out);
    out.push_back(binder);
    return true;
}

/* trait A<'a>: 'a: how long a `dyn A<'b>` is there that does not say so */
/* whether what implements it outlives 'static: `trait A: Any` */
bool RegionTable::is_endless(const Trait &of, uint32_t nested) const
{
    constexpr uint32_t deepest = 20;
    for (const Lifetime &one : of.outlives)
        if (unit.is_named(one.name, "static"))
            return true;
    if (nested == deepest)
        return false;
    for (const Path *super : of.supertraits)
        if (const Trait *t = unit.trait_of_path(*super))
            if (is_endless(*t, nested + 1))
                return true;
    return false;
}

uint32_t RegionTable::bound_of_trait(const Trait &of, const TypeSyntax &s,
                                     const RegionScope &in)
{
    const Name name = of.outlives[0].name;
    const List<LifetimeParameter> &all = of.generics.lifetimes;
    for (const Path *bound : s.bounds)
        for (uint32_t i = 0; i < bound->last().lifetimes.count; i++)
            if (i < all.count && all[i].name == name &&
                unit.trait_of_path(*bound) == &of)
                return lifetime(bound->last().lifetimes[i], in);
    return fresh();
}

bool RegionTable::fill_object(const TypeSyntax &s, Type *actual,
                              const RegionScope &in, OwnedArray<uint32_t> &out)
{
    const uint32_t standard = next_object;
    next_object = in.object;
    if (!actual->is(Type::Kind::Object))
        return false;
    if (!s.outlives.empty())
        out.push_back(lifetime(s.outlives[0], in));
    else if (actual->trait && is_endless(*actual->trait, 0))
        out.push_back(static_region);
    else if (actual->trait && !actual->trait->outlives.empty())
        out.push_back(bound_of_trait(*actual->trait, s, in));
    else if (standard)
        out.push_back(standard);
    else
        out.push_back(fresh());
    if (!actual->trait)
        return true;
    const Path *principal = nullptr;
    for (const Path *bound : s.bounds)
        if (unit.trait_of_path(*bound) == actual->trait)
            principal = bound;
    if (!principal)
        return false;
    const PathSegment &last = principal->last();
    RegionScope inner{.in = in.in,
                      .arguments = in.arguments,
                      .self = in.self,
                      .outer = &in,
                      .left_out = in.left_out,
                      .left_out_by = in.left_out_by};
    OwnedArray<RegionName> names;
    const uint32_t binder = new_binder();
    add_binder(principal->binder, binder, names);
    inner.names = {.items = names.data(), .count = names.size()};
    const Trait &t = *actual->trait;
    const uint32_t first = out.size();
    fill_lifetimes(last, t.generics.lifetimes.count, inner, out);
    /* dyn Fn(A) -> B */
    if (last.is_parenthesized && actual->arguments.count == 2 &&
        TypeTable::known(actual->arguments[0])->is(Type::Kind::Tuple)) {
        const Type *given = TypeTable::known(actual->arguments[0]);
        if (given->arguments.count != last.arguments[0]->elements.count)
            return false;
        fill_signature(last.arguments[0]->elements, given->arguments,
                       last.bindings[0].type, actual->arguments[1], inner,
                       binder, out);
        out.push_back(binder);
        return true;
    }
    const List<ObjectType> all = program.object_types(t);
    for (uint32_t i = 0; i < actual->arguments.count; i++) {
        const TypeSyntax *found = nullptr;
        if (i < t.generics.count && i < last.arguments.count)
            found = last.arguments[i];
        if (found)
            next_object = object_of(t.generics, i, out.data() + first, inner);
        for (const TypeBinding &b : last.bindings)
            if (i >= t.generics.count &&
                all[i - t.generics.count].name == b.name)
                found = b.type;
        if (found)
            fill(*found, actual->arguments[i], inner, out);
        else
            add_fresh(actual->arguments[i], out);
    }
    out.push_back(binder);
    return true;
}

/* impl A: those of its function's arguments, then one that all it may capture
   outlives */
bool RegionTable::fill_opaque(const TypeSyntax &s, Type *actual,
                              const RegionScope &in, OwnedArray<uint32_t> &out)
{
    if (!actual->is(Type::Kind::Opaque) || !s.function)
        return false;
    /* (impl A + 'a: whatever it has is there as long as 'a) */
    if (!s.outlives.empty()) {
        const uint32_t region = lifetime(s.outlives[0], in);
        for (uint32_t i = count_of(actual); i > 0; i--)
            out.push_back(region);
        return true;
    }
    if (s.function->trait)
        append(in.self, out);
    for (const RegionType &argument : in.arguments)
        append(argument, out);
    Region::Kind kind = Region::Kind::Found;
    if (made_kind == Region::Kind::Named)
        kind = Region::Kind::Result;
    const uint32_t captured = fresh(kind);
    out.push_back(captured);
    const bool has_all =
        in.is_alias || s.function->coroutine != Coroutine::None ||
        s.function->trait || (s.function->impl && s.function->impl->trait) ||
        unit.edition_at(s.at, *s.function->module) >= 2024;
    for (const RegionScope *at = &in; at; at = at->outer)
        for (const RegionName &named : at->names) {
            bool is_captured = has_all && !s.has_captures;
            for (const Lifetime &one : s.captures)
                is_captured = is_captured || one.name == named.name;
            if (!s.has_captures)
                is_captured = is_captured || names_lifetime(s, named.name);
            if (is_captured)
                require(named.region, captured, s.at);
        }
    for (const Lifetime &one : s.captures)
        if (in.left_out && unit.is_named(one.name, "_"))
            require(in.left_out, captured, s.at);
    /* (what is left out in the parameters has no name that says so) */
    if (seen_before && !s.has_captures && !in.is_alias)
        for (const uint32_t region : *seen_before)
            if (has_all || (in.left_out == region &&
                            (names_lifetime(s, unit.intern("_")) ||
                             names_lifetime(s, {}) || leaves_out(s))))
                require(region, captured, s.at);
    return true;
}

/* whether a path in t has fewer lifetimes than what it names */
bool RegionTable::leaves_out(const TypeSyntax &t) const
{
    bool found = false;
    if (t.element)
        found = leaves_out(*t.element);
    for (const TypeSyntax *element : t.elements)
        found = found || leaves_out(*element);
    if (t.kind == TypeSyntax::Kind::Path && t.path->scope && !t.path->of &&
        !t.path->as_trait) {
        const Resolved r = unit.resolve(*t.path, t.path->segments.count,
                                        Namespace::Type, false);
        found = found ||
                (r.found && r.found->adt && r.next == t.path->segments.count &&
                 t.path->last().lifetimes.count <
                     r.found->adt->generics.lifetimes.count) ||
                leaves_out(t.path->last());
    }
    for (const Path *bound : t.bounds) {
        const Trait *of = unit.trait_of_path(*bound);
        /* (Fn(&A) -> &B has its own) */
        if (bound->last().is_parenthesized)
            continue;
        found = found ||
                (of && bound->last().lifetimes.count <
                           of->generics.lifetimes.count) ||
                leaves_out(bound->last());
    }
    return found;
}

/* whether a result leaves out a lifetime that nothing gives */
bool RegionTable::is_unknown(const TypeSyntax &t, const RegionScope &in) const
{
    return !in.left_out &&
           (names_lifetime(t, {}) || names_lifetime(t, unit.intern("_")) ||
            leaves_out(t));
}

bool RegionTable::leaves_out(const PathSegment &s) const
{
    bool found = false;
    for (const TypeSyntax *argument : s.arguments)
        found = found || leaves_out(*argument);
    for (const TypeBinding &b : s.bindings)
        found = found || (b.type && leaves_out(*b.type));
    return found;
}

bool names_lifetime(const TypeSyntax &t, Name name, bool only_given)
{
    /* (no name: `&A`) */
    bool found = t.lifetime.name == name &&
                 (name || t.kind == TypeSyntax::Kind::Reference);
    for (const Lifetime &one : t.outlives)
        found = found || one.name == name;
    if (t.element)
        found = found || names_lifetime(*t.element, name, only_given);
    for (const TypeSyntax *element : t.elements)
        found = found || names_lifetime(*element, name, only_given);
    if (t.path && !(only_given && t.path->of))
        found = found || names_lifetime(*t.path, name, only_given);
    for (const Path *bound : t.bounds)
        found = found || names_lifetime(*bound, name, only_given);
    return found;
}

bool names_lifetime(const Path &p, Name name, bool only_given)
{
    bool found = p.of && names_lifetime(*p.of, name, only_given);
    if (p.as_trait)
        found = found || names_lifetime(*p.as_trait, name, only_given);
    for (const PathSegment &s : p.segments) {
        for (const Lifetime &one : s.lifetimes)
            found = found || one.name == name;
        for (const TypeSyntax *argument : s.arguments)
            found = found || names_lifetime(*argument, name, only_given);
        for (const TypeBinding &b : s.bindings)
            found =
                found || (b.type && names_lifetime(*b.type, name, only_given));
    }
    return found;
}

/* ---- associated types ---- */

/* the bound of the parameter `name` that says it has the trait */
static const Path *bound_named(Unit &unit, const Generics &all, Name name,
                               const Trait &of)
{
    for (const Generic &g : all)
        for (const Path *bound : g.bounds)
            if (g.name == name && unit.trait_of_path(*bound) == &of)
                return bound;
    for (const Predicate &p : all.predicates) {
        if (!p.type || p.type->kind != TypeSyntax::Kind::Path ||
            p.type->path->of || p.type->path->segments.count != 1 ||
            p.type->path->last().name != name)
            continue;
        for (const Path *bound : p.bounds)
            if (unit.trait_of_path(*bound) == &of)
                return bound;
    }
    return nullptr;
}

/* T::Name, Self::Name, <T as A>::Name */
bool RegionTable::fill_projection(const Path &p, Type *actual,
                                  const RegionScope &in,
                                  OwnedArray<uint32_t> &out)
{
    RegionType self;
    TraitRef from;
    if (p.as_trait) {
        if (!p.of || p.segments.count != 1)
            return false;
        Type *t = program.convert(*p.of, in.in);
        OwnedArray<uint32_t> own;
        fill(*p.of, t, in, own);
        self = {.type = t, .regions = unit.pool.list(own)};
        from = program.convert_trait(*p.as_trait, t, in.in, false);
        if (!from)
            return false;
        const RegionTrait as = trait_as(self, p.as_trait->last(), from, in);
        return fill_associated(self, from, p.last().name, actual, out, &as,
                               &p.last(), &in);
    }
    if (p.of || p.segments.count != 2 || p.is_global)
        return false;
    const PathSegment &of = p.segments[0];
    if (unit.is_named(of.name, "Self"))
        self = in.self;
    for (uint32_t i = 0; i < in.in.outer.count + in.in.inner.count; i++) {
        const Generic *g = nullptr;
        if (i < in.in.outer.count)
            g = &in.in.outer[i];
        else
            g = &in.in.inner[i - in.in.outer.count];
        if (g->name == of.name && i < in.arguments.count)
            self = in.arguments[i];
    }
    if (!self.type)
        return false;
    from = program.trait_declaring(of, p.last().name, in.in);
    if (!from)
        return false;
    const Path *bound = nullptr;
    for (const Generics *all : {&in.in.outer, &in.in.inner})
        if (const Path *one = bound_named(unit, *all, of.name, *from.trait))
            bound = one;
    if (!bound)
        return fill_associated(self, from, p.last().name, actual, out, nullptr,
                               &p.last(), &in);
    const RegionTrait as = trait_as(self, bound->last(), from, in);
    return fill_associated(self, from, p.last().name, actual, out, &as,
                           &p.last(), &in);
}

/* T: A<B<'a> = C>, in the one bound that the body has: a C */
bool RegionTable::fill_binding(const Type &parameter, const Trait &of,
                               Name name, Type *actual, const PathSegment *last,
                               const RegionScope *at, OwnedArray<uint32_t> &out)
{
    const Path *found = nullptr;
    if (!body || !of.generics.empty() || !of.generics.lifetimes.empty() ||
        bounds_of(parameter, of, found) != 1)
        return false;
    const TypeBinding *binding = nullptr;
    for (const TypeBinding &b : found->last().bindings)
        if (b.name == name && b.type && b.arguments.empty())
            binding = &b;
    if (!binding || (!binding->lifetimes.empty() && !last))
        return false;
    OwnedArray<uint32_t> given;
    if (last)
        fill_lifetimes(*last, binding->lifetimes.count, *at, given);
    OwnedArray<RegionName> names;
    for (const LifetimeParameter &p : found->binder) {
        RegionName one{.name = p.name};
        for (uint32_t i = 0; i < given.size(); i++)
            if (binding->lifetimes[i].name == p.name)
                one.region = given[i];
        if (!one.region)
            one.region = fresh();
        names.push_back(one);
    }
    const RegionScope in{.in = body->in,
                         .names = unit.pool.list(names),
                         .arguments = body->arguments,
                         .self = body->self,
                         .outer = body};
    fill(*binding->type, actual, in, out);
    return true;
}

bool RegionTable::fill_associated(const RegionType &self, const TraitRef &of,
                                  Name name, Type *actual,
                                  OwnedArray<uint32_t> &out,
                                  const RegionTrait *as,
                                  const PathSegment *last,
                                  const RegionScope *at)
{
    Type *t = TypeTable::known(self.type);
    if (of.trait->marker == Marker::Callable) {
        while (t->is(Type::Kind::Reference))
            t = TypeTable::known(t->element);
        if (!t->is(Type::Kind::Definition))
            return false;
        const RegionSignature made = signature(t, false);
        append(made.result, out);
        return true;
    }
    if (t->is(Type::Kind::Unknown))
        return false;
    const TraitRef own = program.declaring(of, name);
    if (!own)
        return false;
    if (t->is(Type::Kind::Parameter) &&
        fill_binding(*t, *own.trait, name, actual, last, at, out))
        return true;
    FoundImpl found;
    if (program.find_impl(own, false, found) != Match::One || !found.impl)
        return false;
    const Impl &i = *found.impl;
    const Alias *alias = nullptr;
    for (const Alias *a : i.types)
        if (a->name == name)
            alias = a;
    if (!alias || !alias->type || !alias->generics.empty() ||
        (!alias->generics.lifetimes.empty() && !last) || !i.self_type ||
        !i.trait_path)
        return false;
    OwnedArray<uint32_t> given;
    if (last)
        fill_lifetimes(*last, alias->generics.lifetimes.count, *at, given);
    RegionTrait asked{.of = own.trait};
    if (as && of.trait == own.trait)
        asked = *as;
    const RegionScope of_impl = scope_of(self, asked, own, found);
    RegionScope in = of_impl;
    OwnedArray<RegionName> names;
    for (uint32_t n = 0; n < given.size(); n++)
        names.push_back(
            {.name = alias->generics.lifetimes[n].name, .region = given[n]});
    in.names = {.items = names.data(), .count = names.size()};
    in.outer = &of_impl;
    fill(*alias->type, actual, in, out);
    return true;
}

void RegionTable::match_bound(const RegionType &of, const Path &bound,
                              RegionScope &in)
{
    constexpr uint32_t deepest = 20;
    if (!of.type || depth > deepest)
        return;
    const Trait *trait = unit.trait_of_path(bound);
    if (trait && trait->marker == Marker::Callable &&
        bound.last().is_parenthesized) {
        /* (F: Fn(A) -> B: a B that what is called gives) */
        const TypeSyntax &result = *bound.last().bindings[0].type;
        const RegionType any = fresh(program.convert(result, in.in));
        if (any.regions.empty())
            return;
        match(result, any, in);
        depth++;
        call_as(of, bound, in);
        depth--;
        return;
    }
    if (of.regions.empty())
        return;
    for (const TypeBinding &b : bound.last().bindings) {
        if (!b.type)
            continue;
        const TraitRef from =
            program.convert_trait(bound, of.type, in.in, false);
        Type *t = program.convert(*b.type, in.in);
        if (!from)
            continue;
        OwnedArray<uint32_t> own;
        depth++;
        const RegionTrait as = trait_as(of, bound.last(), from, in);
        if (fill_associated(of, from, b.name, t, own, &as) &&
            own.size() == count_of(t))
            match(*b.type, {.type = t, .regions = unit.pool.list(own)}, in);
        depth--;
    }
}

void RegionTable::match(const TypeSyntax &s, const RegionType &of,
                        RegionScope &in)
{
    if (!of.type || of.regions.empty())
        return;
    const Type *t = TypeTable::known(of.type);
    if (s.kind == TypeSyntax::Kind::Reference && t->is(Type::Kind::Reference)) {
        for (RegionName &one : in.names)
            if (one.name == s.lifetime.name && !one.region)
                one.region = of.regions[0];
        match(*s.element, target(of, TypeTable::known(t->element)), in);
        return;
    }
    if ((s.kind == TypeSyntax::Kind::Slice && t->is(Type::Kind::Slice)) ||
        (s.kind == TypeSyntax::Kind::Array && t->is(Type::Kind::Array))) {
        match(*s.element, element(of), in);
        return;
    }
    if (s.kind == TypeSyntax::Kind::Tuple && t->is(Type::Kind::Tuple)) {
        for (uint32_t i = 0; i < s.elements.count; i++)
            match(*s.elements[i], argument(of, i), in);
        return;
    }
    if (s.kind != TypeSyntax::Kind::Path || s.path->of || s.path->as_trait)
        return;
    const PathSegment &last = s.path->last();
    if (s.path->segments.count == 1)
        for (uint32_t i = 0; i < in.in.outer.count; i++)
            if (in.in.outer[i].name == last.name) {
                if (!in.arguments[i].type &&
                    count_of(in.in.arguments[i]) == of.regions.count)
                    in.arguments[i] = of;
                return;
            }
    if (!t->is(Type::Kind::Adt) || !s.path->scope)
        return;
    const Resolved r =
        unit.resolve(*s.path, s.path->segments.count, Namespace::Type, false);
    if (!r.found || r.found->adt != t->adt)
        return;
    for (uint32_t i = 0; i < last.lifetimes.count; i++)
        for (RegionName &one : in.names)
            if (one.name == last.lifetimes[i].name && !one.region &&
                i < t->adt->generics.lifetimes.count)
                one.region = of.regions[i];
    for (uint32_t i = 0; i < last.arguments.count && i < t->arguments.count;
         i++)
        match(*last.arguments[i], argument(of, i), in);
}

/* ---- functions ---- */

void RegionTable::open(RegionScope &in, const Generics &all)
{
    OwnedArray<RegionName> names;
    for (const LifetimeParameter &p : all.lifetimes)
        names.push_back(
            {.name = p.name, .region = fresh(Region::Kind::Named, p.name)});
    in.names = unit.pool.list(names);
    OwnedArray<RegionType> arguments;
    for (Type *argument : in.in.arguments)
        arguments.push_back(fresh(argument));
    in.arguments = unit.pool.list(arguments);
    know(all, in);
}

void RegionTable::know(const Generics &all, const RegionScope &in)
{
    const bool was_known = std::exchange(is_known, true);
    made_kind = Region::Kind::Named;
    bounds(all, in);
    made_kind = Region::Kind::Found;
    is_known = was_known;
}

void RegionTable::require_known(const Generics &all, const RegionScope &in)
{
    for (const List<LifetimeParameter> *of : {&all.lifetimes, &all.orders})
        for (const LifetimeParameter &p : *of)
            for (const Lifetime &shorter : p.bounds)
                outlives(lifetime({.name = p.name}, in), lifetime(shorter, in),
                         shorter.at, Cause::Other);
    const uint32_t before = in.arguments.count - all.count;
    for (uint32_t i = 0; i < all.count; i++)
        for (const Lifetime &shorter : all[i].outlives)
            outlives(in.arguments[before + i], lifetime(shorter, in),
                     shorter.at, Cause::Other);
    for (const Predicate &p : all.predicates) {
        if (p.outlives.empty() || p.has_binder)
            continue;
        const RegionType t =
            convert(*p.type, program.convert(*p.type, in.in), in);
        for (const Lifetime &shorter : p.outlives)
            outlives(t, lifetime(shorter, in), shorter.at, Cause::Other);
    }
}

void RegionTable::open_type(RegionScope &in, const Alias &a)
{
    OwnedArray<RegionName> names;
    for (const RegionName &one : in.names)
        names.push_back(one);
    for (const LifetimeParameter &p : a.generics.lifetimes)
        names.push_back(
            {.name = p.name, .region = fresh(Region::Kind::Named, p.name)});
    in.names = unit.pool.list(names);
    const bool was_known = std::exchange(is_known, true);
    bounds(a.generics, in);
    is_known = was_known;
}

void RegionTable::require_bounds(const RegionType &t, const List<Lifetime> &all,
                                 const RegionScope &in, Location at)
{
    for (const Lifetime &one : all)
        require_outlives(t, lifetime(one, in), at);
}

RegionSignature RegionTable::signature(Type *definition, bool is_own,
                                       Location at)
{
    called_at = at;
    const Function &f = *definition->function;
    RegionSignature made;
    RegionScope &in = made.scope;
    made.of = &f;
    unit.quiet++;
    in.in = program.environment_of(definition);
    const Region::Kind outer_kind = made_kind;
    const bool was_known = is_known;
    is_known = is_own;
    made_kind = Region::Kind::Found;
    if (is_own)
        made_kind = Region::Kind::Named;
    OwnedArray<RegionName> names;
    OwnedArray<const Generics *> all;
    if (f.impl)
        all.push_back(&f.impl->generics);
    if (f.trait)
        all.push_back(&f.trait->generics);
    all.push_back(&f.generics);
    for (const Generics *of : all)
        for (const LifetimeParameter &p : of->lifetimes)
            names.push_back(
                {.name = p.name, .region = fresh(made_kind, p.name)});
    in.names = unit.pool.list(names);
    if (f.constant)
        in.left_out = static_region;
    OwnedArray<RegionType> arguments;
    for (Type *argument : in.in.arguments)
        arguments.push_back(fresh(argument));
    in.arguments = unit.pool.list(arguments);
    if (f.impl && in.in.self)
        in.self = convert(*f.impl->self_type, in.in.self, in);
    else if (in.in.self)
        in.self = fresh(in.in.self);
    if (!is_own && f.trait && body)
        bind_trait(f, in);
    if (is_own && f.trait && in.self.type)
        outlive_trait(in.self, *f.trait, in, 0);
    const SignatureTypes types_of = program.signature_of(definition);
    OwnedArray<uint32_t> given;
    OwnedArray<uint32_t> *const outer_seen = seen;
    seen = &given;
    OwnedArray<RegionType> parameters;
    uint32_t of_self = 0, of_others = 0;
    for (uint32_t i = 0; i < f.parameters.count; i++) {
        parameters.push_back(
            convert(*f.parameters[i].type, types_of.parameters[i], in));
        if (!i && f.has_self)
            of_self = self_region(*f.parameters[0].type, parameters[0], f.impl);
        /* (what a `self` that is no reference has does not count) */
        if (!i && f.has_self)
            of_others = given.size();
    }
    made.parameters = unit.pool.list(parameters);
    seen = nullptr;
    /* reference.lifetime-elision.function */
    if (!f.constant)
        in.left_out = of_self;
    for (uint32_t i = of_others; i < given.size(); i++)
        if (!of_self && (!in.left_out || in.left_out == given[i]))
            in.left_out = given[i];
        else if (!of_self)
            of_self = UINT32_MAX;
    if (of_self == UINT32_MAX)
        in.left_out = 0;
    seen_before = &given;
    made.result = {.type = types_of.result};
    if (f.result) {
        /* (E0106: it is any) */
        const Region::Kind kind = made_kind;
        if (is_own && is_unknown(*f.result, in))
            made_kind = Region::Kind::Found;
        made.result = convert(*f.result, types_of.result, in);
        made_kind = kind;
    }
    if (is_own && f.coroutine == Coroutine::Async && f.body && f.body->tail) {
        output_by = f.body->tail;
        output = output_of(f, in);
    }
    seen_before = nullptr;
    seen = outer_seen;
    in.left_out = 0;
    if (is_own) {
        for (const Generics *of : all)
            bounds(*of, in);
        for (uint32_t i = 0; i < made.parameters.count; i++)
            for (const uint32_t region : made.parameters[i].regions)
                if (!(region & bound_region) && !regions[region].parameter)
                    regions[region].parameter = i + 1;
        for (const uint32_t region : made.result.regions)
            if (!(region & bound_region))
                regions[region].is_in_result = true;
        for (const RegionType &t : made.parameters)
            signed_types.push_back(t);
        signed_types.push_back(made.result);
        signed_types.push_back(in.self);
        /* (impl A for <B as C>::D: B is there too) */
        if (f.impl && f.impl->self_type->kind == TypeSyntax::Kind::Path &&
            f.impl->self_type->path->of) {
            const TypeSyntax &of = *f.impl->self_type->path->of;
            signed_types.push_back(convert(of, program.convert(of, in.in), in));
        }
    }
    unit.quiet--;
    made_kind = outer_kind;
    is_known = was_known;
    return made;
}

/* in is that of a function of the trait: Self has it */
void RegionTable::prove_self(const Trait &of, const RegionScope &in)
{
    if (!in.self.type || !in.in.trait)
        return;
    const Trait *const around = std::exchange(proved, &of);
    OwnedArray<uint32_t> lifetimes;
    for (uint32_t i = 0; i < of.generics.lifetimes.count; i++)
        lifetimes.push_back(in.names[i].region);
    prove_asked(
        in.self,
        {.of = &of,
         .lifetimes = {.items = lifetimes.data(), .count = lifetimes.size()},
         .arguments = {.items = in.arguments.items,
                       .count = of.generics.count}},
        in.in.trait);
    proved = around;
}

/* <T as A>::B in s: T is an A */
void RegionTable::require_written(const TypeSyntax &s, const RegionScope &in)
{
    if (s.element)
        require_written(*s.element, in);
    for (const TypeSyntax *element : s.elements)
        require_written(*element, in);
    if (s.kind != TypeSyntax::Kind::Path)
        return;
    const Path &p = *s.path;
    for (const PathSegment &segment : p.segments)
        for (const TypeSyntax *argument : segment.arguments)
            require_written(*argument, in);
    if (!p.of || !p.as_trait)
        return;
    require_written(*p.of, in);
    const RegionType self = convert(*p.of, program.convert(*p.of, in.in), in);
    const Trait *of = unit.trait_of_path(*p.as_trait);
    if (self.regions.empty() || !of)
        return;
    formed_count = 0;
    formed(self, 0);
    prove(self, *of, *p.as_trait, in);
}

void RegionTable::require_written(const TypeSyntax &s, const RegionScope &in,
                                  Location at)
{
    called_at = at;
    called_for = Cause::Usage;
    unit.quiet++;
    require_written(s, in);
    unit.quiet--;
    called_for = Cause::Other;
}

/* a value of the type is copied */
void RegionTable::require_copy(const RegionType &of, Location at)
{
    Type *t = TypeTable::known(of.type);
    if (!t->is(Type::Kind::Adt) || of.regions.empty())
        return;
    const TraitRef wanted = program.standard_ref(*program.copy_trait, t);
    FoundImpl found;
    unit.quiet++;
    if (program.find_impl(wanted, false, found) == Match::One && found.impl &&
        !found.impl->is_derived && found.impl->self_type &&
        found.impl->trait_path) {
        called_at = at;
        called_for = Cause::Usage;
        const Trait *const around = std::exchange(proved, program.copy_trait);
        prove_impl(of, {.of = program.copy_trait}, wanted, found);
        proved = around;
        called_for = Cause::Other;
    }
    unit.quiet--;
}

void RegionTable::require_bounds(const RegionSignature &of, Location at)
{
    const Function &f = *of.of;
    const RegionScope &in = of.scope;
    called_at = at;
    unit.quiet++;
    for (const Parameter &p : f.parameters)
        require_written(*p.type, in);
    if (f.result)
        require_written(*f.result, in);
    if (f.impl)
        bounds(f.impl->generics, in);
    if (f.trait) {
        bounds(f.trait->generics, in);
        /* (not before the arguments have said which binders are in Self) */
        if (in.self.type)
            outlive_trait(in.self, *f.trait, in, 0);
        prove_self(*f.trait, in);
    }
    bounds(f.generics, in);
    /* (its value was checked with all that the header implies) */
    if (f.constant && f.impl) {
        require_formed(in.self, at);
        if (f.impl->trait_path && in.in.trait)
            for (uint32_t i = 0;
                 i < f.impl->trait_path->last().arguments.count &&
                 i + 1 < in.in.trait.arguments.count;
                 i++)
                require_formed(convert(*f.impl->trait_path->last().arguments[i],
                                       in.in.trait.arguments[i + 1], in),
                               at);
    }
    unit.quiet--;
}

/* what the body of f, an async function, has to give */
RegionType RegionTable::output_of(const Function &f, const RegionScope &in)
{
    const Type *body_of = TypeTable::known(f.body->tail->type);
    if (!body_of->is(Type::Kind::Closure))
        return {};
    const TypeSyntax &t = *f.result->bounds[0]->last().bindings[0].type;
    /* (E0106) */
    if (is_unknown(t, in))
        return {};
    return convert(t, body_of->closure->result, in);
}

/* reference.items.generics.lifetime and rustc's early and late bound ones: 'a
   is a call's own unless a bound names it */
bool is_late(const Function &f, const LifetimeParameter &p)
{
    if (!p.bounds.empty())
        return false;
    for (const List<LifetimeParameter> *all :
         {&f.generics.lifetimes, &f.generics.orders})
        for (const LifetimeParameter &other : *all) {
            if (other.name == p.name && !other.bounds.empty())
                return false;
            for (const Lifetime &shorter : other.bounds)
                if (shorter.name == p.name)
                    return false;
        }
    for (const Generic &g : f.generics) {
        for (const Lifetime &one : g.outlives)
            if (one.name == p.name)
                return false;
        if (names_lifetime(
                {.kind = TypeSyntax::Kind::Tuple, .bounds = g.bounds}, p.name))
            return false;
    }
    for (const Predicate &one : f.generics.predicates) {
        for (const Lifetime &shorter : one.outlives)
            if (shorter.name == p.name)
                return false;
        const TypeSyntax all{.kind = TypeSyntax::Kind::Tuple,
                             .bounds = one.bounds};
        if (names_lifetime(all, p.name) ||
            (one.type && names_lifetime(*one.type, p.name)))
            return false;
    }
    /* (which nothing that is given says) */
    bool is_given = false;
    for (const Parameter &given : f.parameters)
        is_given = is_given || names_lifetime(*given.type, p.name);
    /* (an `async fn` returns something that has all of them) */
    return is_given || (f.coroutine == Coroutine::None &&
                        (!f.result || !names_lifetime(*f.result, p.name)));
}

uint32_t early_lifetimes(const Function &f)
{
    uint32_t count = 0;
    for (const LifetimeParameter &p : f.generics.lifetimes)
        if (!is_late(f, p))
            count++;
    return count;
}

void RegionTable::pointer_to(const Function &f, const RegionSignature &of,
                             OwnedArray<uint32_t> &out)
{
    OwnedArray<uint32_t> kept;
    kept.push_back(static_region);
    const List<LifetimeParameter> &own = f.generics.lifetimes;
    const uint32_t others = of.scope.names.count - own.count;
    for (uint32_t i = 0; i < of.scope.names.count; i++)
        if (i < others || !is_late(f, own[i - others]))
            kept.push_back(of.scope.names[i].region);
    for (const RegionType &argument : of.scope.arguments)
        append(argument, kept);
    append(of.scope.self, kept);
    const uint32_t binder = new_binder();
    OwnedArray<uint32_t> bound, opens, all;
    for (const RegionType &parameter : of.parameters)
        append(parameter, all);
    append(of.result, all);
    for (uint32_t region : all) {
        bool is_kept = !region || (region & bound_region);
        for (const uint32_t one : kept)
            is_kept = is_kept || one == region;
        uint32_t n = 0;
        while (n < bound.size() && bound[n] != region)
            n++;
        if (!is_kept && n == bound.size()) {
            bound.push_back(region);
            opens.push_back(bound_by(binder));
        }
        if (!is_kept)
            region = opens[n];
        out.push_back(region);
    }
    out.push_back(binder);
}

/* the lifetimes that s gives are those of `own`, a list as long or longer */
void RegionTable::name_lifetimes(const PathSegment &s,
                                 const List<uint32_t> &own,
                                 const RegionScope &in, Location at)
{
    for (uint32_t i = 0; i < s.lifetimes.count && i < own.count; i++) {
        const uint32_t given = lifetime(s.lifetimes[i], in);
        outlives(given, own[i], at, Cause::Other);
        outlives(own[i], given, at, Cause::Other);
    }
}

void RegionTable::name_arguments(const RegionSignature &of,
                                 const PathSegment &last, const RegionScope &in,
                                 Location at)
{
    const RegionScope &scope = of.scope;
    OwnedArray<uint32_t> own_lifetimes;
    for (uint32_t i = scope.names.count - of.of->generics.lifetimes.count;
         i < scope.names.count; i++)
        own_lifetimes.push_back(scope.names[i].region);
    name_lifetimes(last, unit.pool.list(own_lifetimes), in, at);
    const uint32_t before = scope.in.arguments.count - scope.in.inner.count;
    for (uint32_t i = 0;
         i < last.arguments.count && before + i < scope.arguments.count; i++) {
        const RegionType &own = scope.arguments[before + i];
        const RegionType given = convert(*last.arguments[i], own.type, in);
        require_formed(given, at);
        require_written(*last.arguments[i], in, at);
        relate(given, own, at, Cause::Other);
        relate(own, given, at, Cause::Other);
    }
}

void RegionTable::name_arguments(const RegionSignature &of, const Path &p,
                                 const RegionScope &in, Location at)
{
    const RegionScope &scope = of.scope;
    if (p.segments.empty())
        return;
    name_arguments(of, p.last(), in, at);
    const Function &f = *of.of;
    if (p.as_trait) {
        OwnedArray<uint32_t> own_lifetimes;
        const uint32_t others = scope.names.count - f.generics.lifetimes.count;
        if (f.trait)
            for (uint32_t i = 0; i < others; i++)
                own_lifetimes.push_back(scope.names[i].region);
        else if (f.impl && f.impl->trait_path)
            for (const Lifetime &one : f.impl->trait_path->last().lifetimes)
                own_lifetimes.push_back(lifetime(one, scope));
        name_lifetimes(p.as_trait->last(), unit.pool.list(own_lifetimes), in,
                       at);
    }
    if (!scope.self.type)
        return;
    RegionType self;
    if (p.of) {
        self = convert(*p.of, scope.self.type, in);
    } else if (p.segments.count > 1) {
        Path whole = p;
        whole.segments.count--;
        const TypeSyntax syntax{
            .kind = TypeSyntax::Kind::Path, .at = p.at, .path = &whole};
        self = convert(syntax, scope.self.type, in);
    }
    require_formed(self, at);
    relate(self, scope.self, at, Cause::Other);
    relate(scope.self, self, at, Cause::Other);
}

RegionType RegionTable::written(const Path &p, Type *t, const RegionScope &in)
{
    t = TypeTable::known(t);
    if (!t->is(Type::Kind::Adt) || p.segments.empty())
        return fresh(t);
    Path whole = p;
    /* (E::A::<T>: the arguments are the enum's) */
    const Resolved r =
        unit.resolve(p, p.segments.count, Namespace::Type, false);
    OwnedArray<PathSegment> segments;
    if (t->adt->is_enum && p.segments.count > 1 &&
        !(r.found && r.next == p.segments.count && r.found->adt == t->adt)) {
        for (uint32_t i = 0; i + 1 < p.segments.count; i++)
            segments.push_back(p.segments[i]);
        const PathSegment &last = p.last();
        if (!last.arguments.empty() || !last.lifetimes.empty()) {
            segments.back().arguments = last.arguments;
            segments.back().lifetimes = last.lifetimes;
        }
        whole.segments = {.items = segments.data(), .count = segments.size()};
    } else if (t->adt->is_enum && !(r.found && r.found->adt == t->adt)) {
        /* (None::<T>) */
        OwnedArray<uint32_t> all;
        unit.quiet++;
        fill_lifetimes(p.last(), t->adt->generics.lifetimes.count, in, all);
        fill_arguments(p.last(), *t, in, all);
        unit.quiet--;
        if (all.size() != count_of(t))
            return fresh(t);
        return {.type = t, .regions = unit.pool.list(all)};
    }
    const TypeSyntax syntax{
        .kind = TypeSyntax::Kind::Path, .at = p.at, .path = &whole};
    return convert(syntax, t, in);
}

/* Self, or the struct that the impl is for by its name (but no alias's) */
bool RegionTable::names_self(const TypeSyntax &t, const Impl *in) const
{
    if (t.element && names_self(*t.element, in))
        return true;
    if (t.kind != TypeSyntax::Kind::Path)
        return false;
    if (t.path->of)
        return names_self(*t.path->of, in);
    const Path &p = *t.path;
    if (p.segments.count == 1 && unit.is_named(p.last().name, "Self"))
        return true;
    for (const TypeSyntax *argument : p.last().arguments)
        if (names_self(*argument, in))
            return true;
    if (!in || !p.scope || !in->self_type ||
        in->self_type->kind != TypeSyntax::Kind::Path ||
        !in->self_type->path->scope)
        return false;
    const Path &own = *in->self_type->path;
    const Resolved a = unit.resolve(p, p.segments.count, Namespace::Type,
                                    false),
                   b = unit.resolve(own, own.segments.count, Namespace::Type,
                                    false);
    return a.found && b.found && a.found->adt && a.found->adt == b.found->adt;
}

/* the lifetime of the reference in a `self`, or 0 */
uint32_t RegionTable::self_region(const TypeSyntax &t, const RegionType &of,
                                  const Impl *in)
{
    const Type *whole = TypeTable::known(of.type);
    if (of.regions.empty())
        return 0;
    if (t.kind == TypeSyntax::Kind::Reference) {
        if (names_self(*t.element, in))
            return of.regions[0];
        return 0;
    }
    /* (self: Pin<&mut Self>) */
    if (t.kind != TypeSyntax::Kind::Path || !whole->is(Type::Kind::Adt))
        return 0;
    const List<TypeSyntax *> &all = t.path->last().arguments;
    for (uint32_t i = 0; i < all.count && i < whole->arguments.count; i++)
        if (const uint32_t found = self_region(*all[i], argument(of, i), in))
            return found;
    return 0;
}

/* 'a: 'b and T: 'a */
void RegionTable::bounds(const Generics &all, const RegionScope &in)
{
    for (const List<LifetimeParameter> *of : {&all.lifetimes, &all.orders})
        for (const LifetimeParameter &p : *of)
            for (const Lifetime &shorter : p.bounds)
                require(lifetime({.name = p.name}, in), lifetime(shorter, in),
                        p.at);
    const uint32_t before = in.in.arguments.count - all.count;
    uint32_t first = 0;
    if (all.items == in.in.inner.items && all.count)
        first = before;
    for (uint32_t i = 0; i < all.count; i++) {
        for (const Lifetime &shorter : all[i].outlives)
            require(in.arguments[first + i], lifetime(shorter, in), all[i].at);
        for (const Path *bound : all[i].bounds)
            outlive_bound(in.arguments[first + i], *bound, in, 0);
    }
    for (const Predicate &p : all.predicates) {
        if (p.outlives.empty() && p.bounds.empty())
            continue;
        const RegionType t =
            convert(*p.type, program.convert(*p.type, in.in), in);
        for (const Lifetime &shorter : p.outlives) {
            uint32_t to = lifetime(shorter, in);
            /* (for<'a> T: 'a) */
            for (const LifetimeParameter &bound : p.binder)
                if (bound.name == shorter.name)
                    to = static_region;
            require(t, to, p.type->at);
        }
        RegionScope inner{.in = in.in,
                          .arguments = in.arguments,
                          .self = in.self,
                          .outer = &in};
        OwnedArray<RegionName> names;
        const Trait *const around = proved;
        if (!p.bounds.empty())
            proved = unit.trait_of_path(*p.bounds[0]);
        if (is_known || is_item)
            add_binder(p.binder, new_binder(), names);
        else
            add_placeholders(p.binder, names);
        proved = around;
        inner.names = {.items = names.data(), .count = names.size()};
        RegionType of = t;
        if (p.has_binder)
            of = convert(*p.type, t.type, inner);
        for (const Path *bound : p.bounds)
            outlive_bound(of, *bound, inner, 0);
    }
}

/* the names of the bound's own `for<'a>`, each a new region */
List<RegionName> RegionTable::binder_of(const List<LifetimeParameter> &binder)
{
    OwnedArray<RegionName> names;
    for (const LifetimeParameter &p : binder)
        names.push_back({.name = p.name, .region = fresh()});
    return unit.pool.list(names);
}

void RegionTable::bind_trait(const Function &f, const RegionScope &in)
{
    const Type *t = TypeTable::known(in.self.type);
    if (!t->is(Type::Kind::Parameter))
        return;
    const Path *found = nullptr;
    const uint32_t lifetimes = f.trait->generics.lifetimes.count;
    const bool is_own =
        t->parameter->is_self && body->in.trait.trait == f.trait;
    if (!is_own && (bounds_of(*t, *f.trait, found) != 1 ||
                    found->last().lifetimes.count != lifetimes))
        return;
    RegionScope of_bound{.in = body->in, .outer = body};
    if (found)
        of_bound.names = binder_of(found->binder);
    for (uint32_t i = 0; i < lifetimes; i++) {
        Lifetime one{.name = f.trait->generics.lifetimes[i].name};
        if (!is_own)
            one = found->last().lifetimes[i];
        const uint32_t own = in.names[i].region,
                       given = lifetime(one, of_bound);
        outlives(own, given, called_at, Cause::Other);
        outlives(given, own, called_at, Cause::Other);
    }
}

void RegionTable::outlive_trait(const RegionType &t, const Trait &of,
                                const RegionScope &in, uint32_t nested)
{
    /* (trait A<'a, 'b> where 'a: 'b) */
    for (const List<LifetimeParameter> *all :
         {&of.generics.lifetimes, &of.generics.orders})
        for (const LifetimeParameter &p : *all)
            for (const Lifetime &shorter : p.bounds)
                if (is_known)
                    require(lifetime({.name = p.name}, in),
                            lifetime(shorter, in), of.at);
    for (const Lifetime &one : of.outlives)
        require(t, lifetime(one, in), of.at);
    for (const Path *super : of.supertraits)
        outlive_bound(t, *super, in, nested + 1);
}

/* t is a `bound`, which its types alone say: what that asks of the lifetimes
   in them */
void RegionTable::prove(const RegionType &t, const Trait &of, const Path &bound,
                        const RegionScope &in)
{
    asked_count++;
    const Trait *const around = proved;
    prove_bound(t, of, bound, in);
    proved = around;
}

void RegionTable::prove_bound(const RegionType &t, const Trait &of,
                              const Path &bound, const RegionScope &in)
{
    const TraitRef wanted = program.convert_trait(bound, t.type, in.in, false);
    if (!wanted || !wanted.arguments.count)
        return;
    const PathSegment &last = bound.last();
    RegionScope own{
        .in = in.in, .arguments = in.arguments, .self = in.self, .outer = &in};
    OwnedArray<RegionName> names;
    proved = &of;
    add_placeholders(bound.binder, names);
    own.names = {.items = names.data(), .count = names.size()};
    if (of.is_alias)
        return;
    const RegionTrait asked = trait_as(t, last, wanted, own);
    prove_asked(t, asked, wanted);
    /* T: A<B = C> */
    for (const TypeBinding &b : last.bindings) {
        if (!b.type)
            continue;
        const RegionType is =
            convert(*b.type, program.convert(*b.type, in.in), own);
        OwnedArray<uint32_t> found;
        if (!is.regions.empty() &&
            fill_associated(t, wanted, b.name, is.type, found, &asked))
            equate({.type = is.type,
                    .regions = {.items = found.data(), .count = found.size()}},
                   is);
    }
}

void RegionTable::prove_asked(const RegionType &t, const RegionTrait &asked,
                              const TraitRef &wanted)
{
    const Trait &of = *wanted.trait;
    bool has_any = !t.regions.empty() || !asked.lifetimes.empty();
    for (const RegionType &one : asked.arguments)
        has_any = has_any || !one.regions.empty();
    if (!has_any)
        return;
    const Type *self = TypeTable::known(t.type);
    const Path *found_bound = nullptr;
    const bool is_parameter = self->is(Type::Kind::Parameter);
    if (is_parameter && (!body || bounds_of(*self, of, found_bound))) {
        prove_parameter(*self, asked);
        return;
    }
    if (self->is(Type::Kind::Object) && self->trait == &of) {
        RegionTrait has{.of = &of};
        const List<uint32_t> its = opened(
            t.regions.items + 1, t.regions.count - 1, Region::Kind::Found);
        has.lifetimes = {.items = its.items,
                         .count = of.generics.lifetimes.count};
        OwnedArray<RegionType> all;
        uint32_t first = has.lifetimes.count;
        for (uint32_t i = 0; i < asked.arguments.count; i++) {
            const uint32_t count = count_of(self->arguments[i]);
            all.push_back(
                {.type = self->arguments[i],
                 .regions = {.items = its.items + first, .count = count}});
            first += count;
        }
        has.arguments = {.items = all.data(), .count = all.size()};
        equate(asked, has);
        return;
    }
    if (self->is(Type::Kind::Object)) {
        prove_super(t, asked);
        return;
    }
    if ((self->is_bounded() && !is_parameter) || self->is_open())
        return;
    /* (an impl may do as well) */
    if (is_given(of)) {
        if (!of.first_impl)
            prove_given(t, asked);
        return;
    }
    FoundImpl found;
    if (program.find_impl(wanted, false, found) != Match::One || !found.impl ||
        !found.impl->self_type || !found.impl->trait_path)
        return;
    prove_impl(t, asked, wanted, found);
}

/* t is a `dyn A`, and what is asked is a supertrait of A's: as A writes it */
void RegionTable::prove_super(const RegionType &t, const RegionTrait &asked)
{
    const Type &self = *TypeTable::known(t.type);
    /* (`dyn Send` has no supertraits) */
    if (!self.trait || self.arguments.count < self.trait->generics.count)
        return;
    const List<uint32_t> its =
        opened(t.regions.items + 1, t.regions.count - 1, Region::Kind::Found);
    RegionTrait its_own{.of = self.trait};
    uint32_t first = self.trait->generics.lifetimes.count;
    its_own.lifetimes = {.items = its.items, .count = first};
    OwnedArray<RegionType> arguments;
    for (uint32_t i = 0; i < self.trait->generics.count; i++) {
        const uint32_t count = count_of(self.arguments[i]);
        arguments.push_back(
            {.type = self.arguments[i],
             .regions = {.items = its.items + first, .count = count}});
        first += count;
    }
    its_own.arguments = {.items = arguments.data(), .count = arguments.size()};
    OwnedArray<RegionTrait> found;
    supers_as(t, its_own, *asked.of, found, 0);
    if (found.size() == 1)
        equate(asked, found[0]);
}

/* those of `has`'s supertraits, of t, that are a `wanted` */
void RegionTable::supers_as(const RegionType &t, const RegionTrait &has,
                            const Trait &wanted, OwnedArray<RegionTrait> &found,
                            uint32_t nested)
{
    constexpr uint32_t deepest = 8;
    if (nested > deepest)
        return;
    const Generics &all = has.of->generics;
    OwnedArray<Type *> types_of;
    for (const RegionType &one : has.arguments)
        types_of.push_back(one.type);
    RegionScope in{.in = {.inner = all,
                          .arguments = unit.pool.list(types_of),
                          .self = t.type,
                          .module = has.of->module},
                   .arguments = has.arguments,
                   .self = t};
    OwnedArray<RegionName> names;
    for (uint32_t i = 0; i < all.lifetimes.count; i++)
        names.push_back(
            {.name = all.lifetimes[i].name, .region = has.lifetimes[i]});
    in.names = {.items = names.data(), .count = names.size()};
    for (const Path *super : has.of->supertraits) {
        const Trait *of = unit.trait_of_path(*super);
        if (!of || of->is_alias)
            continue;
        const TraitRef as = program.convert_trait(*super, t.type, in.in, false);
        if (!as || as.arguments.empty())
            continue;
        RegionScope own{.in = in.in,
                        .names = binder_of(super->binder),
                        .arguments = in.arguments,
                        .self = in.self,
                        .outer = &in};
        const RegionTrait one = trait_as(t, super->last(), as, own);
        if (of == &wanted)
            found.push_back(one);
        else
            supers_as(t, one, wanted, found, nested + 1);
    }
}

/* impl<T> A for T, which may do as well for what a bound does not */
static bool has_general_impl(const Trait &of)
{
    for (const Impl *i = of.first_impl; i; i = i->next_of_trait)
        if (i->self_type && i->self_type->kind == TypeSyntax::Kind::Path &&
            i->self_type->path->segments.count == 1)
            for (const Generic &g : i->generics)
                if (g.name == i->self_type->path->last().name)
                    return true;
    return false;
}

/* where &'a T: A: the only one that the body has for the type */
void RegionTable::prove_given(const RegionType &t, const RegionTrait &asked)
{
    uint32_t count = 0;
    RegionType self;
    RegionTrait has{.of = asked.of};
    OwnedArray<uint32_t> lifetimes;
    OwnedArray<RegionType> arguments;
    for (const Generics *all : {&body->in.outer, &body->in.inner})
        for (const Predicate &p : all->predicates)
            for (const Path *bound : p.bounds) {
                if (unit.trait_of_path(*bound) != asked.of)
                    continue;
                if (!p.type || types.erase(program.convert(
                                   *p.type, body->in)) != types.erase(t.type)) {
                    /* (it may be one all the same) */
                    count = 2;
                    continue;
                }
                RegionScope of_type{.in = body->in,
                                    .arguments = body->arguments,
                                    .self = body->self,
                                    .outer = body};
                of_type.names = binder_of(p.binder);
                RegionScope of_bound = of_type;
                of_bound.names = binder_of(bound->binder);
                of_bound.outer = &of_type;
                count++;
                self = convert(*p.type, t.type, of_type);
                const PathSegment &last = bound->last();
                if (last.arguments.count != asked.arguments.count)
                    return;
                fill_lifetimes(last, asked.lifetimes.count, of_bound,
                               lifetimes);
                for (uint32_t i = 0; i < asked.arguments.count; i++)
                    arguments.push_back(convert(
                        *last.arguments[i], asked.arguments[i].type, of_bound));
            }
    if (count != 1)
        return;
    has.lifetimes = {.items = lifetimes.data(), .count = lifetimes.size()};
    has.arguments = {.items = arguments.data(), .count = arguments.size()};
    equate(t, self);
    equate(asked, has);
}

/* where (): A<'a>: the body has it of a type that is no parameter */
bool RegionTable::is_given(const Trait &of) const
{
    if (!body)
        return false;
    for (const Generics *all : {&body->in.outer, &body->in.inner})
        for (const Predicate &p : all->predicates)
            for (const Path *bound : p.bounds)
                if (unit.trait_of_path(*bound) == &of)
                    return true;
    return false;
}

/* ... by the one bound in the body that says so */
void RegionTable::prove_parameter(const Type &t, const RegionTrait &asked)
{
    if (!body)
        return;
    const Path *found = nullptr;
    if (bounds_of(t, *asked.of, found) != 1 ||
        found->last().arguments.count != asked.arguments.count)
        return;
    const PathSegment &last = found->last();
    /* (what is a `for<'a>`'s is any) */
    const RegionScope of_bound{.in = body->in,
                               .names = binder_of(found->binder),
                               .arguments = body->arguments,
                               .self = body->self,
                               .outer = body};
    RegionTrait has{.of = asked.of};
    OwnedArray<uint32_t> lifetimes;
    fill_lifetimes(last, asked.lifetimes.count, of_bound, lifetimes);
    has.lifetimes = {.items = lifetimes.data(), .count = lifetimes.size()};
    OwnedArray<RegionType> arguments;
    for (uint32_t i = 0; i < asked.arguments.count; i++)
        arguments.push_back(
            convert(*last.arguments[i], asked.arguments[i].type, of_bound));
    has.arguments = {.items = arguments.data(), .count = arguments.size()};
    if (has_general_impl(*asked.of) && has_placeholder(asked))
        return;
    equate(asked, has);
}

/* the names in the impl that is found for t, by what its header has where */
RegionScope RegionTable::scope_of(const RegionType &t, const RegionTrait &asked,
                                  const TraitRef &wanted,
                                  const FoundImpl &found)
{
    const Impl &i = *found.impl;
    const PathSegment &header = i.trait_path->last();
    OwnedArray<RegionName> names;
    for (const LifetimeParameter &one : i.generics.lifetimes)
        names.push_back({.name = one.name});
    OwnedArray<RegionType> arguments;
    for (uint32_t n = 0; n < found.arguments.count; n++)
        arguments.push_back({});
    RegionScope in{.in = {.outer = i.generics,
                          .arguments = found.arguments,
                          .self = t.type,
                          .trait = wanted,
                          .module = i.module},
                   .names = unit.pool.list(names),
                   .arguments = unit.pool.list(arguments),
                   .self = t};
    match(*i.self_type, t, in);
    for (uint32_t n = 0; n < header.lifetimes.count; n++)
        for (RegionName &one : in.names)
            if (one.name == header.lifetimes[n].name && !one.region &&
                n < asked.lifetimes.count)
                one.region = asked.lifetimes[n];
    for (uint32_t n = 0; n < header.arguments.count; n++)
        if (n < asked.arguments.count)
            match(*header.arguments[n], asked.arguments[n], in);
    for (uint32_t n = 0; n < in.arguments.count; n++)
        if (!in.arguments[n].type && !count_of(found.arguments[n]))
            in.arguments[n] = {.type = found.arguments[n]};
    for (uint32_t n = 0; n < i.generics.count; n++)
        for (const Path *bound : i.generics[n].bounds)
            match_bound(in.arguments[n], *bound, in);
    for (const Predicate &p : i.generics.predicates)
        if (p.type && p.type->kind == TypeSyntax::Kind::Path)
            for (const Path *bound : p.bounds)
                for (uint32_t n = 0; n < i.generics.count; n++)
                    if (p.type->path->segments.count == 1 &&
                        !p.type->path->of &&
                        p.type->path->last().name == i.generics[n].name)
                        match_bound(in.arguments[n], *bound, in);
    for (uint32_t n = 0; n < in.arguments.count; n++)
        if (!in.arguments[n].type)
            in.arguments[n] = fresh(found.arguments[n]);
    for (RegionName &one : in.names)
        if (!one.region)
            one.region = fresh();
    return in;
}

/* the argument after `before`, which is what the trait has for one that is not
   written, t for the Rhs of `trait Add<Rhs = Self>`.  is: its type */
RegionType RegionTable::argument_left_out(const RegionType &t, const Trait &of,
                                          Type *is,
                                          const OwnedArray<RegionType> &before)
{
    if (!count_of(is))
        return {.type = is};
    const uint32_t at = before.size();
    if (at >= of.generics.count || !of.generics[at].standard)
        return fresh(is);
    OwnedArray<Type *> types_before;
    for (const RegionType &one : before)
        types_before.push_back(one.type);
    const RegionScope in{.in = {.outer = of.generics,
                                .arguments = unit.pool.list(types_before),
                                .self = t.type,
                                .module = of.module},
                         .arguments = unit.pool.list(before),
                         .self = t};
    return convert(*of.generics[at].standard, is, in);
}

/* what is written for a trait, which is `wanted` for t */
RegionTrait RegionTable::trait_as(const RegionType &t, const PathSegment &s,
                                  const TraitRef &wanted, const RegionScope &in)
{
    RegionTrait made{.of = wanted.trait};
    OwnedArray<uint32_t> lifetimes;
    fill_lifetimes(s, wanted.trait->generics.lifetimes.count, in, lifetimes);
    made.lifetimes = unit.pool.list(lifetimes);
    OwnedArray<RegionType> arguments;
    for (uint32_t i = 0; i + 1 < wanted.arguments.count; i++) {
        if (i < s.arguments.count && !s.is_parenthesized)
            arguments.push_back(convert_argument(*wanted.trait, i, lifetimes,
                                                 *s.arguments[i],
                                                 wanted.arguments[i + 1], in));
        else
            arguments.push_back(argument_left_out(
                t, *wanted.trait, wanted.arguments[i + 1], arguments));
    }
    made.arguments = unit.pool.list(arguments);
    return made;
}

/* a lifetime that a proof is of: any one of a `for<'a>` is as good */
uint32_t RegionTable::any_of_binder(uint32_t region) const
{
    if (!(region & bound_region) &&
        regions[region].kind == Region::Kind::Placeholder)
        return UINT32_MAX;
    return region;
}

/* whether the same was asked already on the way to what is proved: it asks
   nothing new.  (An impl of A may ask for an A of the same type again, by a
   supertrait of A's, and so in as many ways as there are) */
bool RegionTable::is_proved(const RegionType &t, const RegionTrait &asked,
                            const TraitRef &wanted)
{
    OwnedArray<uint32_t> its;
    for (const uint32_t region : t.regions)
        its.push_back(any_of_binder(region));
    for (const uint32_t region : asked.lifetimes)
        its.push_back(any_of_binder(region));
    for (const RegionType &one : asked.arguments)
        for (const uint32_t region : one.regions)
            its.push_back(any_of_binder(region));
    for (const Proof &before : proofs) {
        bool is_same = before.wanted.trait == wanted.trait &&
                       before.regions.count == its.size() &&
                       before.wanted.arguments.count == wanted.arguments.count;
        for (uint32_t i = 0; is_same && i < its.size(); i++)
            is_same = before.regions[i] == its[i];
        for (uint32_t i = 0; is_same && i < wanted.arguments.count; i++) {
            const Type *a = TypeTable::known(before.wanted.arguments[i]);
            const Type *b = TypeTable::known(wanted.arguments[i]);
            /* (one that nothing said is as good as another) */
            const bool are_open =
                a->is(Type::Kind::Unknown) && b->is(Type::Kind::Unknown);
            is_same = are_open || TypeTable::is_same(a, b);
        }
        if (is_same)
            return true;
    }
    proofs.push_back({.wanted = wanted, .regions = unit.pool.list(its)});
    return false;
}

void RegionTable::prove_impl(const RegionType &t, const RegionTrait &asked,
                             const TraitRef &wanted, const FoundImpl &found)
{
    const Impl &i = *found.impl;
    const PathSegment &header = i.trait_path->last();
    const RegionScope in = scope_of(t, asked, wanted, found);
    equate(t, convert(*i.self_type, t.type, in));
    RegionTrait has{.of = asked.of};
    OwnedArray<uint32_t> lifetimes;
    fill_lifetimes(header, asked.lifetimes.count, in, lifetimes);
    has.lifetimes = {.items = lifetimes.data(), .count = lifetimes.size()};
    OwnedArray<RegionType> all;
    for (uint32_t n = 0; n < asked.arguments.count; n++) {
        if (n < header.arguments.count)
            all.push_back(convert_argument(*asked.of, n, lifetimes,
                                           *header.arguments[n],
                                           asked.arguments[n].type, in));
        else
            all.push_back(
                argument_left_out(t, *asked.of, asked.arguments[n].type, all));
    }
    has.arguments = {.items = all.data(), .count = all.size()};
    equate(asked, has);
    /* (an impl of A may ask for an A of the same type again, by a supertrait) */
    if (nested_proofs >= deepest_proof || is_proved(t, asked, wanted))
        return;
    nested_proofs++;
    bounds(i.generics, in);
    nested_proofs--;
    if (!nested_proofs)
        proofs.clear();
}

void RegionTable::equate(const RegionType &a, const RegionType &b)
{
    if (a.regions.count == b.regions.count && a.regions.count)
        relate(a.type, a.regions.items, b.regions.items, variance::Invariant,
               called_at, Cause::Other);
}

void RegionTable::equate(uint32_t a, uint32_t b)
{
    outlives(a, b, called_at, Cause::Other);
    outlives(b, a, called_at, Cause::Other);
}

void RegionTable::equate(const RegionTrait &asked, const RegionTrait &has)
{
    for (uint32_t i = 0; i < asked.lifetimes.count; i++)
        equate(asked.lifetimes[i], has.lifetimes[i]);
    for (uint32_t i = 0; i < asked.arguments.count; i++)
        equate(asked.arguments[i], has.arguments[i]);
}

bool RegionTable::has_placeholder(const RegionTrait &t) const
{
    bool found = false;
    for (const uint32_t region : t.lifetimes)
        found = found || (!(region & bound_region) &&
                          regions[region].kind == Region::Kind::Placeholder);
    for (const RegionType &one : t.arguments)
        for (const uint32_t region : one.regions)
            found =
                found || (!(region & bound_region) &&
                          regions[region].kind == Region::Kind::Placeholder);
    return found;
}

void RegionTable::outlive_bound(const RegionType &t, const Path &bound,
                                const RegionScope &in, uint32_t nested)
{
    constexpr uint32_t deepest = 8;
    asked_count += static_cast<uint32_t>(!is_known);
    const Trait *of = unit.trait_of_path(bound);
    if (!of || nested > deepest)
        return;
    const PathSegment &last = bound.last();
    if (of->marker == Marker::Callable && t.type && !is_known)
        call_as(t, bound, in);
    else if (t.type && !is_known && !is_item && !nested)
        /* (a supertrait is what the impl of the trait had to have) */
        prove(t, *of, bound, in);
    /* (no lifetime is in it: nor does what A's supertraits are ask any, whose
       impls may have an A of the same type again) */
    if (t.type && !is_known && t.regions.empty() &&
        of->generics.lifetimes.empty() && !of->generics.count)
        return;
    RegionScope inner{.in = {.module = of->module}};
    OwnedArray<RegionName> names;
    const List<LifetimeParameter> &all = of->generics.lifetimes;
    for (uint32_t i = 0; i < all.count; i++) {
        RegionName one{.name = all[i].name};
        if (i < last.lifetimes.count)
            one.region = lifetime(last.lifetimes[i], in);
        names.push_back(one);
    }
    inner.names = {.items = names.data(), .count = names.size()};
    outlive_trait(t, *of, inner, nested);
}

void RegionTable::imply(const RegionType &of)
{
    const bool was_known = std::exchange(is_known, true);
    formed_count = 0;
    unit.quiet++;
    formed(of, 0);
    unit.quiet--;
    is_known = was_known;
}

void RegionTable::require_formed(const RegionType &of, Location at)
{
    called_at = at;
    called_for = Cause::Usage;
    formed_count = 0;
    unit.quiet++;
    formed(of, 0);
    unit.quiet--;
    called_for = Cause::Other;
}

/* dyn A<'a, T>, where trait A<'a, T: 'a> */
void RegionTable::know_trait(const RegionType &of, RegionScope &in)
{
    const Type &t = *TypeTable::known(of.type);
    const Generics &all = t.trait->generics;
    if (t.arguments.count < all.count)
        return;
    OwnedArray<RegionType> arguments;
    for (uint32_t i = 0; i < all.count; i++)
        arguments.push_back(argument(of, i));
    in.in.inner = all;
    in.in.arguments = {.items = t.arguments.items, .count = all.count};
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    bounds(all, in);
}

void RegionTable::formed(const RegionType &of, uint32_t nested)
{
    constexpr uint32_t deepest_asked = 5, deepest_known = 10, most = 1000;
    uint32_t deepest = deepest_asked;
    if (is_known)
        deepest = deepest_known;
    if (!of.type || of.regions.empty())
        return;
    if (nested > deepest || formed_count > most) {
        formed_cut++;
        return;
    }
    Type *t = TypeTable::known(of.type);
    uint8_t &quietly = t->formed_quietly[static_cast<size_t>(is_known)];
    if (quietly <= nested)
        return;
    formed_count++;
    const uint32_t asked = asked_count, cut = formed_cut;
    formed_parts(of, t, nested);
    /* (while implied_by() looks, a type's answer is not whole) */
    if (asked == asked_count && cut == formed_cut && !t->has_unknown &&
        !program.is_finding_implied())
        quietly = static_cast<uint8_t>(nested);
}

void RegionTable::formed_parts(const RegionType &of, Type *t, uint32_t nested)
{
    if (t->is(Type::Kind::Reference)) {
        const RegionType to = target(of, TypeTable::known(t->element));
        const Cause why = called_for;
        if (is_item)
            called_for = Cause::Assignment;
        require(to, of.regions[0], called_at);
        called_for = why;
        formed(to, nested + 1);
    } else if (t->is(Type::Kind::Array) || t->is(Type::Kind::Slice)) {
        formed(element(of), nested + 1);
    } else if (t->is(Type::Kind::Tuple)) {
        for (uint32_t i = 0; i < t->arguments.count; i++)
            formed(argument(of, i), nested + 1);
    } else if (t->is(Type::Kind::Function)) {
        uint32_t first = 0;
        for (Type *part : t->arguments) {
            const uint32_t count = count_of(part);
            formed(of.part(first, part, count), nested + 1);
            first += count;
        }
        formed(of.part(first, t->element, count_of(t->element)), nested + 1);
    } else if (t->is(Type::Kind::Object) && t->trait) {
        RegionScope in{.in = {.module = t->trait->module}};
        OwnedArray<RegionName> names;
        const List<LifetimeParameter> &all = t->trait->generics.lifetimes;
        for (uint32_t i = 0; i < all.count; i++)
            names.push_back({.name = all[i].name, .region = of.regions[1 + i]});
        in.names = {.items = names.data(), .count = names.size()};
        /* (which is not taken from a field's type) */
        if (is_known)
            know_trait(of, in);
        else if (!fields_around)
            outlive_trait(of, *t->trait, in, 0);
        asked_count++;
        for (uint32_t i = 0; i < t->arguments.count; i++)
            formed(argument(of, i), nested + 1);
    } else if (t->is(Type::Kind::Adt)) {
        formed_adt(of, nested);
    }
}

void RegionTable::formed_adt(const RegionType &of, uint32_t nested)
{
    Type *t = TypeTable::known(of.type);
    RegionScope in{.in = Program::environment_of_adt(t), .self = of};
    OwnedArray<RegionName> names;
    const Generics &all = t->adt->generics;
    for (uint32_t i = 0; i < all.lifetimes.count; i++)
        names.push_back(
            {.name = all.lifetimes[i].name, .region = of.regions[i]});
    OwnedArray<RegionType> arguments;
    for (uint32_t i = 0; i < t->arguments.count; i++)
        arguments.push_back(argument(of, i));
    in.names = {.items = names.data(), .count = names.size()};
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    bounds(all, in);
    for (uint32_t i = 0; i < t->arguments.count; i++)
        formed(argument(of, i), nested + 1);
    for (const ImpliedOutlives &one : program.implied_by(*t->adt)) {
        const uint32_t shorter = of.regions[one.shorter];
        if (one.longer < all.lifetimes.count)
            require(of.regions[one.longer], shorter, called_at);
        else
            require(argument(of, one.longer - all.lifetimes.count), shorter,
                    called_at);
    }
    if (!t->adt->implies_more)
        return;
    fields_around++;
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++)
            formed(
                field(of, v, i, TypeTable::known(program.field_type(t, v, i))),
                nested + 1);
    fields_around--;
}

/* ---- what is asked of them ---- */

/* of the function's own signature: it is so; else it has to be */
void RegionTable::require(uint32_t longer, uint32_t shorter, Location at)
{
    asked_count++;
    if (((longer | shorter) & bound_region) || !longer || !shorter)
        return;
    if (is_known)
        known.push_back({.longer = longer, .shorter = shorter, .at = at});
    else
        outlives(longer, shorter, called_at, called_for);
}

void RegionTable::outlives(uint32_t longer, uint32_t shorter, Location at,
                           Cause cause)
{
    asked_count++;
    if (longer == shorter || !longer || !shorter ||
        ((longer | shorter) & bound_region) || longer == static_region)
        return;
    constraints.push_back(
        {.longer = longer, .shorter = shorter, .at = at, .cause = cause});
}

void RegionTable::outlives(const RegionType &of, uint32_t shorter, Location at,
                           Cause cause)
{
    OwnedArray<uint32_t> all;
    components(of, all);
    for (const uint32_t region : all)
        outlives(region, shorter, at, cause);
}

void RegionTable::components(const RegionType &of, OwnedArray<uint32_t> &out)
{
    if (!of.type || of.regions.empty())
        return;
    Type *t = TypeTable::known(of.type);
    uint32_t first = 0;
    if (t->is(Type::Kind::Object)) {
        out.push_back(of.regions[0]);
        if (!t->trait)
            return;
        for (uint32_t i = 0; i < t->trait->generics.lifetimes.count; i++)
            out.push_back(of.regions[1 + i]);
        for (uint32_t i = 0; i < t->arguments.count; i++)
            components(argument(of, i), out);
        return;
    }
    /* (impl A + 'a: no matter what it is of) */
    if (t->is(Type::Kind::Opaque) && !t->opaque_syntax().outlives.empty()) {
        out.push_back(of.regions[of.regions.count - 1]);
        return;
    }
    if (t->is(Type::Kind::Closure)) {
        for (const Capture &c : t->closure->captures) {
            const uint32_t count = count_of(c.type);
            components(of.part(first, c.type, count), out);
            first += count;
        }
        return;
    }
    if (t->is(Type::Kind::Reference))
        first = 1;
    if (t->is(Type::Kind::Adt))
        first = t->adt->generics.lifetimes.count;
    for (uint32_t i = 0; i < first; i++)
        out.push_back(of.regions[i]);
    if (t->is(Type::Kind::Adt) || t->is(Type::Kind::Tuple)) {
        for (uint32_t i = 0; i < t->arguments.count; i++)
            components(argument(of, i), out);
        return;
    }
    if (t->element && !t->is(Type::Kind::Function)) {
        components(of.part(first, t->element, count_of(t->element)), out);
        return;
    }
    for (uint32_t i = first; i < of.regions.count; i++)
        out.push_back(of.regions[i]);
}

void RegionTable::require(const RegionType &longer, uint32_t shorter,
                          Location at)
{
    OwnedArray<uint32_t> all;
    components(longer, all);
    for (const uint32_t region : all)
        require(region, shorter, at);
}

/* what is an `impl A` somewhere in `to` is another type there in `from` */
void RegionTable::relate_opaque(const RegionType &from, const RegionType &to,
                                Location at, Cause cause)
{
    const Type *a = TypeTable::known(from.type), *b = TypeTable::known(to.type);
    if (b->is(Type::Kind::Opaque)) {
        if (cause == Cause::Return)
            cause = Cause::Opaque;
        outlives(from, to.regions[to.regions.count - 1], at, cause);
        return;
    }
    if (a->kind != b->kind || a->arguments.count != b->arguments.count)
        return;
    if (a->is(Type::Kind::Tuple)) {
        for (uint32_t i = 0; i < a->arguments.count; i++)
            relate(argument(from, i), argument(to, i), at, cause);
    } else if (a->is(Type::Kind::Adt) && a->adt == b->adt) {
        const List<uint8_t> &how = variances_of(unit, *a->adt);
        const uint32_t lifetimes = a->adt->generics.lifetimes.count;
        for (uint32_t i = 0; i < lifetimes; i++) {
            if (how[i] & variance::Covariant)
                outlives(from.regions[i], to.regions[i], at, cause);
            if (how[i] & variance::Contravariant)
                outlives(to.regions[i], from.regions[i], at, cause);
        }
        for (uint32_t i = 0; i < a->arguments.count; i++)
            relate(argument(from, i), argument(to, i), at, cause);
    }
}

/* t is a reference to a struct whose last argument is a `dyn A + 'a`, which only
   its last field has: which of t's regions 'a is.  else 0 */
uint32_t RegionTable::region_of_tail(const Type &t)
{
    if (!t.is(Type::Kind::Reference))
        return 0;
    const Type &of = *TypeTable::known(t.element);
    if (!of.is(Type::Kind::Adt) || of.adt->is_enum || of.adt->is_union ||
        of.arguments.empty())
        return 0;
    const uint32_t last = of.arguments.count - 1;
    if (!TypeTable::known(of.arguments[last])->is(Type::Kind::Object) ||
        of.adt->variants[0].fields.empty() || !program.only_in_tail(of, last) ||
        !program.unsized_tail(TypeTable::known(t.element)))
        return 0;
    uint32_t which = 1 + of.adt->generics.lifetimes.count;
    for (uint32_t i = 0; i < last; i++)
        which += count_of(of.arguments[i]);
    return which;
}

void RegionTable::relate(const RegionType &from, const RegionType &to,
                         Location at, Cause cause)
{
    if (!from.type || !to.type || to.regions.empty() || from.regions.empty())
        return;
    const Type *t = TypeTable::known(to.type);
    if (from.regions.count != to.regions.count ||
        TypeTable::known(from.type)->kind != t->kind) {
        relate_opaque(from, to, at, cause);
        return;
    }
    /* (a `&mut (dyn A + 'a)` becomes one of `dyn A + 'b`: a coercion; and so
       does a `*mut`) */
    if (t->is(Type::Kind::Pointer) && t->is_mutable &&
        TypeTable::known(t->element)->is(Type::Kind::Object)) {
        relate(t->element, from.regions.items, to.regions.items,
               variance::Covariant, at, cause);
        return;
    }
    if (t->is(Type::Kind::Reference) && t->is_mutable &&
        TypeTable::known(t->element)->is(Type::Kind::Object)) {
        outlives(from.regions[0], to.regions[0], at, cause);
        relate(t->element, from.regions.items + 1, to.regions.items + 1,
               variance::Covariant, at, cause);
        return;
    }
    if (const uint32_t which = region_of_tail(*t)) {
        /* (... and so does a `&A<dyn B + 'a>`, of a struct that ends in it) */
        OwnedArray<uint32_t> own;
        for (const uint32_t region : from.regions)
            own.push_back(region);
        own[which] = to.regions[which];
        outlives(from.regions[which], to.regions[which], at, cause);
        relate(to.type, own.data(), to.regions.items, variance::Covariant, at,
               cause);
        return;
    }
    relate(to.type, from.regions.items, to.regions.items, variance::Covariant,
           at, cause);
}

/* how a part changes that is `inner` in what is `outer` */
static uint8_t composed(uint8_t outer, uint8_t inner)
{
    uint8_t made = 0;
    if (outer & variance::Covariant)
        made |= inner;
    if ((outer & variance::Contravariant) && (inner & variance::Covariant))
        made |= variance::Contravariant;
    if ((outer & variance::Contravariant) && (inner & variance::Contravariant))
        made |= variance::Covariant;
    return made;
}

void RegionTable::relate_parts(Type *t, const uint32_t *from,
                               const uint32_t *to, uint8_t how, Location at,
                               Cause cause)
{
    uint32_t first = 0;
    if (t->is(Type::Kind::Function)) {
        for (Type *argument : t->arguments) {
            relate(argument, from + first, to + first,
                   composed(how, variance::Contravariant), at, cause);
            first += count_of(argument);
        }
        relate(t->element, from + first, to + first, how, at, cause);
        return;
    }
    for (; first < t->trait->generics.lifetimes.count; first++) {
        outlives(from[first], to[first], at, cause);
        outlives(to[first], from[first], at, cause);
    }
    for (Type *argument : t->arguments) {
        relate(argument, from + first, to + first, variance::Invariant, at,
               cause);
        first += count_of(argument);
    }
}

void RegionTable::become(const uint32_t *all, const uint32_t *other,
                         uint32_t count)
{
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t region = known_as(all[i]), own = known_as(other[i]);
        if ((own & bound_region) && region && !(region & bound_region) &&
            regions[region].kind == Region::Kind::Found)
            regions[region].as = own;
    }
}

void RegionTable::relate_bound(Type *t, const uint32_t *from,
                               const uint32_t *to, uint32_t count, uint8_t how,
                               Location at, Cause cause)
{
    if (!count)
        return;
    bool is_same = true;
    for (uint32_t i = 0; i < count; i++)
        is_same = is_same && from[i] == to[i];
    if (is_same)
        return;
    /* (the type that is not known yet is the other one) */
    const bool has_binder = known_as(from[count - 1]) & bound_region,
               has_other = known_as(to[count - 1]) & bound_region;
    if (has_binder && !has_other)
        become(to, from, count);
    if (has_other && !has_binder)
        become(from, to, count);
    if (!(known_as(from[count - 1]) & bound_region) ||
        !(known_as(to[count - 1]) & bound_region)) {
        relate_parts(t, from, to, how, at, cause);
        return;
    }
    if (how & variance::Covariant) {
        const List<uint32_t> any = opened(to, count, Region::Kind::Placeholder),
                             some = opened(from, count, Region::Kind::Found);
        relate_parts(t, some.items, any.items, how, at, cause);
    }
    if (how & variance::Contravariant) {
        const List<uint32_t> any =
                                 opened(from, count, Region::Kind::Placeholder),
                             some = opened(to, count, Region::Kind::Found);
        relate_parts(t, any.items, some.items, how, at, cause);
    }
}

void RegionTable::relate(Type *t, const uint32_t *from, const uint32_t *to,
                         uint8_t how, Location at, Cause cause)
{
    t = TypeTable::known(t);
    uint32_t first = 0;
    uint32_t lifetimes = 0;
    const List<uint8_t> *own = nullptr;
    uint8_t others = variance::Invariant;
    switch (t->kind) {
    case Type::Kind::Reference:
        lifetimes = 1;
        break;
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::Slice:
    case Type::Kind::Function:
        break;
    case Type::Kind::Adt:
        lifetimes = t->adt->generics.lifetimes.count;
        own = &variances_of(unit, *t->adt);
        break;
    case Type::Kind::Object:
        lifetimes = 1;
        break;
    case Type::Kind::Opaque:
        break;
    case Type::Kind::Tuple:
        others = variance::Covariant;
        break;
    default:
        break;
    }
    for (; first < lifetimes; first++) {
        uint8_t one = how;
        if (own)
            one = composed(how, (*own)[first]);
        if (one & variance::Covariant)
            outlives(from[first], to[first], at, cause);
        if (one & variance::Contravariant)
            outlives(to[first], from[first], at, cause);
    }
    if (t->is(Type::Kind::Object)) {
        relate_bound(t, from + 1, to + 1, count_of(t) - 1, how, at, cause);
        return;
    }
    if (t->is(Type::Kind::Function)) {
        relate_bound(t, from, to, count_of(t), how, at, cause);
        return;
    }
    if (t->is(Type::Kind::Closure)) {
        for (const Capture &c : t->closure->captures) {
            relate(c.type, from + first, to + first, how, at, cause);
            first += count_of(c.type);
        }
        return;
    }
    if (t->element) {
        uint8_t inner = how;
        if (t->is_mutable)
            inner = composed(how, variance::Invariant);
        relate(t->element, from + first, to + first, inner, at, cause);
        return;
    }
    for (uint32_t i = 0; i < t->arguments.count; i++) {
        uint8_t inner = others;
        if (own)
            inner = (*own)[lifetimes + i];
        const uint32_t count = count_of(t->arguments[i]);
        if (count)
            relate(t->arguments[i], from + first, to + first,
                   composed(how, inner), at, cause);
        first += count;
    }
    if (t->is(Type::Kind::Opaque))
        outlives(from[first], to[first], at, cause);
}

/* ---- destructors (reference.destructors, core::ops::Drop's dropck) ---- */

void RegionTable::dropped(const RegionType &of, OwnedArray<uint32_t> &out)
{
    unit.quiet++;
    dropped(of, out, 0);
    unit.quiet--;
}

void RegionTable::dropped(const RegionType &of, OwnedArray<uint32_t> &out,
                          uint32_t nested)
{
    /* (a list's node is in itself) */
    constexpr uint32_t deepest = 12, most = 1000;
    Type *t = TypeTable::known(of.type);
    if (!nested)
        drop_count = 0;
    if (of.regions.empty() || nested > deepest || drop_count++ > most)
        return;
    if (!nested && !t->has_parameter && !t->has_closure &&
        !program.needs_drop(t))
        return;
    uint32_t first = 0;
    switch (t->kind) {
    case Type::Kind::Array:
        if (has_no_element(*t))
            return;
        dropped(element(of), out, nested + 1);
        return;
    case Type::Kind::Slice:
        dropped(element(of), out, nested + 1);
        return;
    case Type::Kind::Tuple:
        for (uint32_t i = 0; i < t->arguments.count; i++)
            dropped(argument(of, i), out, nested + 1);
        return;
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures) {
            const uint32_t count = count_of(c.type);
            dropped(of.part(first, c.type, count), out, nested + 1);
            first += count;
        }
        return;
    case Type::Kind::Object:
    case Type::Kind::Opaque:
        append(of, out);
        return;
    case Type::Kind::Adt:
        break;
    default:
        return;
    }
    if (program.is_lang(*t, "manually_drop"))
        return;
    /* (which is as if it had one) */
    if (program.is_lang(*t, "phantom_data")) {
        dropped(argument(of, 0), out, nested + 1);
        return;
    }
    const Impl *own = nullptr;
    FoundImpl found;
    if (program.drop_trait &&
        program.find_impl(program.standard_ref(*program.drop_trait, t), false,
                          found) == Match::One)
        own = found.impl;
    if (own) {
        const PathSegment *header = nullptr;
        if (own->self_type && own->self_type->path)
            header = &own->self_type->path->last();
        for (uint32_t i = 0; i < t->adt->generics.lifetimes.count; i++) {
            bool may_dangle = false;
            for (const LifetimeParameter &p : own->generics.lifetimes)
                may_dangle =
                    may_dangle ||
                    (p.may_dangle && header && i < header->lifetimes.count &&
                     header->lifetimes[i].name == p.name);
            if (!may_dangle)
                out.push_back(of.regions[i]);
        }
        for (uint32_t i = 0; i < t->arguments.count; i++) {
            bool may_dangle = false;
            for (const Generic &g : own->generics)
                may_dangle =
                    may_dangle ||
                    (g.may_dangle && header && i < header->arguments.count &&
                     header->arguments[i]->path &&
                     header->arguments[i]->path->last().name == g.name);
            if (!may_dangle)
                append(argument(of, i), out);
        }
    }
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++)
            dropped(
                field(of, v, i, TypeTable::known(program.field_type(t, v, i))),
                out, nested + 1);
}

} // namespace rust

} // extern "C++"
