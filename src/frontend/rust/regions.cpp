/*
 * regions.cpp: the regions of a type (regions.h), from its syntax and from
 * those of what it is a part of, and what a use of one type as another asks of
 * them.
 */
#include "regions.h"
#include <utility>

namespace rust
{

RegionTable::RegionTable(Program &of)
    : program(of), unit(of.unit), types(of.types)
{
    regions.append({});
    regions.append({.kind = Region::Kind::Static});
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
        found = count_of(t->element);
        break;
    case Type::Kind::Adt:
        found = t->adt->generics.lifetimes.count;
        break;
    case Type::Kind::Object:
        found = 1;
        if (t->trait)
            found += t->trait->generics.lifetimes.count;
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
    regions.append({.kind = kind, .name = name});
    return regions.size() - 1;
}

uint32_t RegionTable::region_of(Type *parameter)
{
    for (const uint32_t region : of_parameters)
        if (regions[region].type == parameter)
            return region;
    regions.append({.kind = Region::Kind::Parameter, .type = parameter});
    const uint32_t made = regions.size() - 1;
    of_parameters.append(made);
    /* (trait A<'a> { type B: 'a; }) */
    const TraitRef &from = parameter->parameter->from;
    if (from)
        for (const Alias *a : from.trait->types)
            if (a->name == parameter->parameter->name)
                for (const Lifetime &one : a->outlives)
                    know_bound(made, one, from);
    return made;
}

/* the associated type outlives `one`, if that is 'static or there is one bound of
   the type parameter that says which it is */
void RegionTable::know_bound(uint32_t type, const Lifetime &one,
                             const TraitRef &from)
{
    if (unit.is_named(one.name, "static")) {
        known.append({.longer = type, .shorter = static_region});
        return;
    }
    if (!body)
        return;
    const Type *self = TypeTable::known(from.self());
    if (!self->is(Type::Kind::Parameter))
        return;
    /* (Self::B in the trait itself) */
    if (self->parameter->is_self && body->in.trait.trait == from.trait) {
        known.append({.longer = type, .shorter = lifetime(one, *body)});
        return;
    }
    const PathSegment *found = nullptr;
    if (bounds_of(*self, *from.trait, found) != 1)
        return;
    const List<LifetimeParameter> &all = from.trait->generics.lifetimes;
    for (uint32_t i = 0; i < all.count && i < found->lifetimes.count; i++)
        if (all[i].name == one.name)
            known.append({.longer = type,
                          .shorter = lifetime(found->lifetimes[i], *body)});
}

/* how often the parameter t is said to have the trait */
uint32_t RegionTable::bounds_of(const Type &t, const Trait &of,
                                const PathSegment *&found) const
{
    uint32_t count = 0;
    if (t.parameter->from)
        return 0;
    for (const Generics *all : {&body->in.outer, &body->in.inner}) {
        for (const Generic &g : *all)
            for (const Path *bound : g.bounds)
                if (g.name == t.parameter->name &&
                    unit.trait_of_path(*bound) == &of) {
                    found = &bound->last();
                    count++;
                }
        for (const Predicate &p : all->predicates)
            for (const Path *bound : p.bounds)
                if (p.type && p.type->kind == TypeSyntax::Kind::Path &&
                    !p.type->path->of && p.type->path->segments.count == 1 &&
                    p.type->path->last().name == t.parameter->name &&
                    unit.trait_of_path(*bound) == &of) {
                    found = &bound->last();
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
            out.append(region_of(t));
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
            out.append(own_or(one));
        add(t->element, one, out);
        return;
    }
    for (uint32_t i = 0; i < own; i++)
        out.append(own_or(one));
    for (Type *argument : t->arguments)
        add(argument, one, out);
    if (t->is(Type::Kind::Function))
        add(t->element, one, out);
    if (opaque)
        out.append(own_or(one));
}

RegionType RegionTable::fresh(Type *t)
{
    OwnedArray<uint32_t> made;
    add_fresh(t, made);
    return {.type = t, .regions = unit.pool.list(made)};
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

RegionType RegionTable::instance(const RegionType &of)
{
    OwnedArray<uint32_t> made, bound;
    for (const uint32_t region : of.regions) {
        uint32_t own = region;
        for (uint32_t i = 0; i < made.size(); i++)
            if ((region & bound_region) && bound[i] == region)
                own = made[i];
        if (own & bound_region)
            own = fresh();
        bound.append(region);
        made.append(own);
    }
    return {.type = of.type, .regions = unit.pool.list(made)};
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
        names.append({.name = all.lifetimes[n].name, .region = of.regions[n]});
    OwnedArray<RegionType> arguments;
    for (uint32_t n = 0; n < whole->arguments.count; n++)
        arguments.append(argument(of, n));
    in.names = {.items = names.data(), .count = names.size()};
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    return convert(*v.fields[i].type, t, in);
}

/* ---- from syntax ---- */

uint32_t RegionTable::left_out(const RegionScope &in)
{
    if (in.binds_left_out)
        return bound_region | ++bound_count;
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
        seen->append(found);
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
        out.append(region);
        /* (in a body the one of `&dyn A` is found) */
        next_object = region;
        if (in.is_body &&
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
        out.append(lifetime(one, in));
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
        bounds.append(one.name);
    for (const Predicate &p : all.predicates)
        if (p.type && p.type->kind == TypeSyntax::Kind::Path &&
            !p.type->path->of && p.type->path->segments.count == 1 &&
            p.type->path->last().name == all[which].name)
            for (const Lifetime &one : p.outlives)
                bounds.append(one.name);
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
                add_fresh(actual->arguments[i], out);
                continue;
            }
            if (i < all.count)
                next_object = object_of(all, i, out.data() + first, in);
            fill(*last.arguments[i], actual->arguments[i], in, out);
        }
        return true;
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
        names.append(
            {.name = a.generics.lifetimes[i].name, .region = given[i]});
    of.names = {.items = names.data(), .count = names.size()};
    if (last.arguments.count != a.generics.count)
        return false;
    OwnedArray<RegionType> arguments;
    OwnedArray<Type *> erased;
    for (uint32_t i = 0; i < last.arguments.count; i++) {
        if (a.generics[i].constant) {
            arguments.append({});
            erased.append(types.unknown());
            continue;
        }
        Type *t = program.convert(*last.arguments[i], in.in);
        OwnedArray<uint32_t> own;
        fill(*last.arguments[i], t, in, own);
        arguments.append({.type = t, .regions = unit.pool.list(own)});
        erased.append(t);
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
                                 const RegionScope &in,
                                 OwnedArray<uint32_t> &out)
{
    OwnedArray<uint32_t> *const outer_seen = seen;
    seen = nullptr;
    RegionScope inner{.in = in.in,
                      .arguments = in.arguments,
                      .self = in.self,
                      .outer = &in,
                      .binds_left_out = true};
    const uint32_t first = out.size(), before = bound_count;
    for (uint32_t i = 0; i < parameters.count; i++)
        fill(*parameters[i], given[i], inner, out);
    inner.binds_left_out = false;
    if (bound_count == before + 1)
        inner.left_out = bound_region | bound_count;
    else if (out.size() == first + 1)
        inner.left_out = out[first];
    if (result)
        fill(*result, result_type, inner, out);
    seen = outer_seen;
}

/* the names of a `for<'a>` */
static void add_binder(const List<LifetimeParameter> &binder, uint32_t &count,
                       OwnedArray<RegionName> &out)
{
    for (const LifetimeParameter &p : binder)
        out.append({.name = p.name, .region = bound_region | ++count});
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
    add_binder(s.binder, bound_count, names);
    inner.names = {.items = names.data(), .count = names.size()};
    /* (the result's are first in count_of(), but the order is only this) */
    fill_signature(s.elements, actual->arguments, s.element, actual->element,
                   inner, out);
    return true;
}

/* trait A<'a>: 'a: how long a `dyn A<'b>` is there that does not say so */
uint32_t RegionTable::bound_of_trait(const Trait &of, const TypeSyntax &s,
                                     const RegionScope &in)
{
    const Name name = of.outlives[0].name;
    if (unit.is_named(name, "static"))
        return static_region;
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
        out.append(lifetime(s.outlives[0], in));
    else if (actual->trait && !actual->trait->outlives.empty())
        out.append(bound_of_trait(*actual->trait, s, in));
    else if (standard)
        out.append(standard);
    else
        out.append(fresh());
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
                      .binds_left_out = in.binds_left_out};
    OwnedArray<RegionName> names;
    add_binder(principal->binder, bound_count, names);
    inner.names = {.items = names.data(), .count = names.size()};
    const Trait &t = *actual->trait;
    fill_lifetimes(last, t.generics.lifetimes.count, inner, out);
    /* dyn Fn(A) -> B */
    if (last.is_parenthesized && actual->arguments.count == 2 &&
        TypeTable::known(actual->arguments[0])->is(Type::Kind::Tuple)) {
        const Type *given = TypeTable::known(actual->arguments[0]);
        if (given->arguments.count != last.arguments[0]->elements.count)
            return false;
        fill_signature(last.arguments[0]->elements, given->arguments,
                       last.bindings[0].type, actual->arguments[1], inner, out);
        return true;
    }
    const List<ObjectType> all = program.object_types(t);
    for (uint32_t i = 0; i < actual->arguments.count; i++) {
        const TypeSyntax *found = nullptr;
        if (i < t.generics.count && i < last.arguments.count)
            found = last.arguments[i];
        for (const TypeBinding &b : last.bindings)
            if (i >= t.generics.count &&
                all[i - t.generics.count].name == b.name)
                found = b.type;
        if (found)
            fill(*found, actual->arguments[i], inner, out);
        else
            add_fresh(actual->arguments[i], out);
    }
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
            out.append(region);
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
    out.append(captured);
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

bool RegionTable::leaves_out(const PathSegment &s) const
{
    bool found = false;
    for (const TypeSyntax *argument : s.arguments)
        found = found || leaves_out(*argument);
    for (const TypeBinding &b : s.bindings)
        found = found || (b.type && leaves_out(*b.type));
    return found;
}

bool names_lifetime(const TypeSyntax &t, Name name)
{
    /* (no name: `&A`) */
    bool found = t.lifetime.name == name &&
                 (name || t.kind == TypeSyntax::Kind::Reference);
    for (const Lifetime &one : t.outlives)
        found = found || one.name == name;
    if (t.element)
        found = found || names_lifetime(*t.element, name);
    for (const TypeSyntax *element : t.elements)
        found = found || names_lifetime(*element, name);
    if (t.path && t.path->of)
        found = found || names_lifetime(*t.path->of, name);
    OwnedArray<const Path *> paths;
    if (t.path)
        paths.append(t.path);
    if (t.path && t.path->as_trait)
        paths.append(t.path->as_trait);
    for (const Path *bound : t.bounds)
        paths.append(bound);
    for (const Path *path : paths)
        for (const PathSegment &s : path->segments) {
            for (const Lifetime &one : s.lifetimes)
                found = found || one.name == name;
            for (const TypeSyntax *argument : s.arguments)
                found = found || names_lifetime(*argument, name);
            for (const TypeBinding &b : s.bindings)
                found = found || (b.type && names_lifetime(*b.type, name));
        }
    return found;
}

/* ---- associated types ---- */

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
        return from && fill_associated(self, from, p.last().name, actual, out);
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
    return from && fill_associated(self, from, p.last().name, actual, out);
}

bool RegionTable::fill_associated(const RegionType &self, const TraitRef &of,
                                  Name name, Type *actual,
                                  OwnedArray<uint32_t> &out)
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
    if (t->is_bounded() || t->is(Type::Kind::Unknown))
        return false;
    const TraitRef own = program.declaring(of, name);
    if (!own)
        return false;
    FoundImpl found;
    if (program.find_impl(own, false, found) != Match::One || !found.impl)
        return false;
    const Impl &i = *found.impl;
    const Alias *alias = nullptr;
    for (const Alias *a : i.types)
        if (a->name == name)
            alias = a;
    if (!alias || !alias->type || !alias->generics.empty() ||
        !alias->generics.lifetimes.empty() || !i.self_type)
        return false;
    RegionScope in{.in = {.outer = i.generics,
                          .arguments = found.arguments,
                          .self = t,
                          .trait = own,
                          .module = i.module},
                   .self = self};
    OwnedArray<RegionName> names;
    for (const LifetimeParameter &one : i.generics.lifetimes)
        names.append({.name = one.name});
    OwnedArray<RegionType> arguments;
    for (uint32_t n = 0; n < found.arguments.count; n++)
        arguments.append({});
    in.names = {.items = names.data(), .count = names.size()};
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    match(*i.self_type, self, in);
    for (uint32_t n = 0; n < i.generics.count; n++)
        for (const Path *bound : i.generics[n].bounds)
            match_bound(arguments[n], *bound, in);
    for (const Predicate &p : i.generics.predicates)
        if (p.type && p.type->kind == TypeSyntax::Kind::Path)
            for (const Path *bound : p.bounds)
                for (uint32_t n = 0; n < i.generics.count; n++)
                    if (p.type->path->segments.count == 1 &&
                        !p.type->path->of &&
                        p.type->path->last().name == i.generics[n].name)
                        match_bound(arguments[n], *bound, in);
    for (uint32_t n = 0; n < arguments.size(); n++)
        if (!arguments[n].type)
            arguments[n] = fresh(found.arguments[n]);
    for (RegionName &one : names)
        if (!one.region)
            one.region = fresh();
    fill(*alias->type, actual, in, out);
    return true;
}

void RegionTable::match_bound(const RegionType &of, const Path &bound,
                              RegionScope &in)
{
    constexpr uint32_t deepest = 20;
    if (!of.type || of.regions.empty() || depth > deepest)
        return;
    for (const TypeBinding &b : bound.last().bindings) {
        if (!b.type)
            continue;
        const TraitRef from =
            program.convert_trait(bound, of.type, in.in, false);
        Type *t = program.convert(*b.type, in.in);
        OwnedArray<uint32_t> own;
        depth++;
        if (from && fill_associated(of, from, b.name, t, own) &&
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
        names.append(
            {.name = p.name, .region = fresh(Region::Kind::Named, p.name)});
    in.names = unit.pool.list(names);
    OwnedArray<RegionType> arguments;
    for (Type *argument : in.in.arguments)
        arguments.append(fresh(argument));
    in.arguments = unit.pool.list(arguments);
    const bool was_known = std::exchange(is_known, true);
    made_kind = Region::Kind::Named;
    bounds(all, in);
    made_kind = Region::Kind::Found;
    is_known = was_known;
}

void RegionTable::open_type(RegionScope &in, const Alias &a)
{
    OwnedArray<RegionName> names;
    for (const RegionName &one : in.names)
        names.append(one);
    for (const LifetimeParameter &p : a.generics.lifetimes)
        names.append(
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
        all.append(&f.impl->generics);
    if (f.trait)
        all.append(&f.trait->generics);
    all.append(&f.generics);
    for (const Generics *of : all)
        for (const LifetimeParameter &p : of->lifetimes)
            names.append({.name = p.name, .region = fresh(made_kind, p.name)});
    in.names = unit.pool.list(names);
    OwnedArray<RegionType> arguments;
    for (Type *argument : in.in.arguments)
        arguments.append(fresh(argument));
    in.arguments = unit.pool.list(arguments);
    if (f.impl && in.in.self)
        in.self = convert(*f.impl->self_type, in.in.self, in);
    else if (in.in.self)
        in.self = fresh(in.in.self);
    if (!is_own && f.trait && body)
        bind_trait(f, in);
    if (f.trait && in.self.type)
        outlive_trait(in.self, *f.trait, in, 0);
    const SignatureTypes types_of = program.signature_of(definition);
    OwnedArray<uint32_t> given;
    OwnedArray<uint32_t> *const outer_seen = seen;
    seen = &given;
    OwnedArray<RegionType> parameters;
    uint32_t of_self = 0, of_others = 0;
    for (uint32_t i = 0; i < f.parameters.count; i++) {
        parameters.append(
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
    if (f.result)
        made.result = convert(*f.result, types_of.result, in);
    seen_before = nullptr;
    seen = outer_seen;
    in.left_out = 0;
    for (const Generics *of : all)
        bounds(*of, in);
    if (is_own) {
        for (uint32_t i = 0; i < made.parameters.count; i++)
            for (const uint32_t region : made.parameters[i].regions)
                if (!(region & bound_region) && !regions[region].parameter)
                    regions[region].parameter = i + 1;
        for (const uint32_t region : made.result.regions)
            if (!(region & bound_region))
                regions[region].is_in_result = true;
        for (const RegionType &t : made.parameters)
            signed_types.append(t);
        signed_types.append(made.result);
        signed_types.append(in.self);
        /* (impl A for <B as C>::D: B is there too) */
        if (f.impl && f.impl->self_type->kind == TypeSyntax::Kind::Path &&
            f.impl->self_type->path->of) {
            const TypeSyntax &of = *f.impl->self_type->path->of;
            signed_types.append(convert(of, program.convert(of, in.in), in));
        }
    }
    unit.quiet--;
    made_kind = outer_kind;
    is_known = was_known;
    return made;
}

void RegionTable::name_arguments(const RegionSignature &of, const Path &p,
                                 const RegionScope &in, Location at)
{
    const RegionScope &scope = of.scope;
    if (p.segments.empty())
        return;
    const PathSegment &last = p.last();
    const uint32_t before = scope.in.arguments.count - scope.in.inner.count;
    for (uint32_t i = 0;
         i < last.arguments.count && before + i < scope.arguments.count; i++) {
        const RegionType &own = scope.arguments[before + i];
        const RegionType given = convert(*last.arguments[i], own.type, in);
        require_formed(given, at);
        relate(given, own, at, Cause::Other);
        relate(own, given, at, Cause::Other);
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
            segments.append(p.segments[i]);
        const PathSegment &last = p.last();
        if (!last.arguments.empty() || !last.lifetimes.empty()) {
            segments.back().arguments = last.arguments;
            segments.back().lifetimes = last.lifetimes;
        }
        whole.segments = {.items = segments.data(), .count = segments.size()};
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
        for (const Path *bound : p.bounds)
            outlive_bound(t, *bound, in, 0);
    }
}

void RegionTable::bind_trait(const Function &f, const RegionScope &in)
{
    const Type *t = TypeTable::known(in.self.type);
    if (!t->is(Type::Kind::Parameter))
        return;
    const PathSegment *found = nullptr;
    const uint32_t lifetimes = f.trait->generics.lifetimes.count;
    const bool is_own =
        t->parameter->is_self && body->in.trait.trait == f.trait;
    if (!is_own && (bounds_of(*t, *f.trait, found) != 1 ||
                    found->lifetimes.count != lifetimes))
        return;
    for (uint32_t i = 0; i < lifetimes; i++) {
        Lifetime one{.name = f.trait->generics.lifetimes[i].name};
        if (!is_own)
            one = found->lifetimes[i];
        const uint32_t own = in.names[i].region, given = lifetime(one, *body);
        outlives(own, given, called_at, Cause::Other);
        outlives(given, own, called_at, Cause::Other);
    }
}

void RegionTable::outlive_trait(const RegionType &t, const Trait &of,
                                const RegionScope &in, uint32_t nested)
{
    for (const Lifetime &one : of.outlives)
        require(t, lifetime(one, in), of.at);
    for (const Path *super : of.supertraits)
        outlive_bound(t, *super, in, nested + 1);
}

void RegionTable::outlive_bound(const RegionType &t, const Path &bound,
                                const RegionScope &in, uint32_t nested)
{
    constexpr uint32_t deepest = 8;
    const Trait *of = unit.trait_of_path(bound);
    if (!of || nested > deepest)
        return;
    const PathSegment &last = bound.last();
    RegionScope inner{.in = {.module = of->module}};
    OwnedArray<RegionName> names;
    const List<LifetimeParameter> &all = of->generics.lifetimes;
    for (uint32_t i = 0; i < all.count; i++) {
        RegionName one{.name = all[i].name};
        if (i < last.lifetimes.count)
            one.region = lifetime(last.lifetimes[i], in);
        names.append(one);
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

void RegionTable::formed(const RegionType &of, uint32_t nested)
{
    constexpr uint32_t deepest = 5, most = 1000;
    if (!of.type || of.regions.empty() || nested > deepest ||
        formed_count++ > most)
        return;
    Type *t = TypeTable::known(of.type);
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
            names.append({.name = all[i].name, .region = of.regions[1 + i]});
        in.names = {.items = names.data(), .count = names.size()};
        /* (which is not taken from a field's type) */
        if (!is_known)
            outlive_trait(of, *t->trait, in, 0);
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
        names.append({.name = all.lifetimes[i].name, .region = of.regions[i]});
    OwnedArray<RegionType> arguments;
    for (uint32_t i = 0; i < t->arguments.count; i++)
        arguments.append(argument(of, i));
    in.names = {.items = names.data(), .count = names.size()};
    in.arguments = {.items = arguments.data(), .count = arguments.size()};
    bounds(all, in);
    for (uint32_t i = 0; i < t->arguments.count; i++)
        formed(argument(of, i), nested + 1);
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++)
            formed(
                field(of, v, i, TypeTable::known(program.field_type(t, v, i))),
                nested + 1);
}

/* ---- what is asked of them ---- */

/* of the function's own signature: it is so; else it has to be */
void RegionTable::require(uint32_t longer, uint32_t shorter, Location at)
{
    if ((longer | shorter) & bound_region)
        return;
    if (is_known)
        known.append({.longer = longer, .shorter = shorter, .at = at});
    else
        outlives(longer, shorter, called_at, called_for);
}

void RegionTable::outlives(uint32_t longer, uint32_t shorter, Location at,
                           Cause cause)
{
    if (longer == shorter || !longer || !shorter ||
        ((longer | shorter) & bound_region) || longer == static_region)
        return;
    constraints.append(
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
        out.append(of.regions[0]);
        return;
    }
    /* (impl A + 'a: no matter what it is of) */
    if (t->is(Type::Kind::Opaque) && !t->opaque_syntax().outlives.empty()) {
        out.append(of.regions[of.regions.count - 1]);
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
        out.append(of.regions[i]);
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
        out.append(of.regions[i]);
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
    /* (a `&mut (dyn A + 'a)` becomes one of `dyn A + 'b`: a coercion) */
    if (t->is(Type::Kind::Reference) && t->is_mutable &&
        TypeTable::known(t->element)->is(Type::Kind::Object)) {
        outlives(from.regions[0], to.regions[0], at, cause);
        relate(t->element, from.regions.items + 1, to.regions.items + 1,
               variance::Covariant, at, cause);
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
    if (t->is(Type::Kind::Object) && t->trait)
        for (uint32_t i = 0; i < t->trait->generics.lifetimes.count; i++) {
            outlives(from[first], to[first], at, cause);
            outlives(to[first], from[first], at, cause);
            first++;
        }
    if (t->is(Type::Kind::Closure)) {
        for (const Capture &c : t->closure->captures) {
            relate(c.type, from + first, to + first, how, at, cause);
            first += count_of(c.type);
        }
        return;
    }
    if (t->is(Type::Kind::Function)) {
        for (Type *argument : t->arguments) {
            relate(argument, from + first, to + first,
                   composed(how, variance::Contravariant), at, cause);
            first += count_of(argument);
        }
        relate(t->element, from + first, to + first, how, at, cause);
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
                out.append(of.regions[i]);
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
