/*
 * stricter.cpp: an item of an impl asks for no more than the trait's does
 * (reference.items.impl.trait, E0276).
 *
 * The item's own parameters are made to have the bounds that the trait's item
 * gives to its, and each bound that the impl writes has to hold for them.
 */
module;

#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* the item's own parameters, with what the trait's says of them */
List<Type *> Checker::declared_parameters(const Generics &own,
                                          const Generics &declared)
{
    OwnedArray<Type *> made;
    for (uint32_t n = 0; n < own.count; n++) {
        TypeParameter p{.name = own[n].name,
                        .stands_for = program.some_argument(own[n]),
                        .may_be_unsized = declared[n].may_be_unsized,
                        .bounds = declared[n].bounds};
        if (own[n].constant)
            p.constant = program.constant_kind(own[n]);
        made.push_back(types.parameter(p));
    }
    return unit.pool.list(made);
}

void Checker::check_not_stricter(Impl &i, const Generics &own,
                                 const Generics &declared, const Function *f)
{
    bool asks = !own.predicates.empty() || !own.orders.empty();
    for (const LifetimeParameter &p : own.lifetimes)
        asks = asks || !p.bounds.empty();
    for (const Generic &g : own)
        asks = asks || !g.bounds.empty() || !g.outlives.empty();
    if (!asks || i.is_derived || own.count != declared.count)
        return;
    for (uint32_t n = 0; n < own.count; n++)
        if (!own[n].constant != !declared[n].constant)
            return;
    const uint32_t errors = unit.failures();
    Environment in{.module = i.module};
    program.open_generics(i.generics, in);
    in.self = program.self_of(i, in);
    program.scope->in.self = in.self;
    in.trait = program.convert_trait(*i.trait_path, in.self, in, false);
    program.scope->in.trait = in.trait;
    const List<Type *> parameters = declared_parameters(own, declared);
    if (!in.trait || unit.failures() != errors) {
        program.scope = nullptr;
        return;
    }
    const List<Type *> of_trait{.items = in.trait.arguments.items + 1,
                                .count = in.trait.arguments.count - 1};
    GenericScope *whole = program.scope;
    program.open_scope({.outer = i.trait->generics,
                        .inner = declared,
                        .arguments = program.joined(of_trait, parameters),
                        .self = in.self,
                        .trait = in.trait,
                        .module = i.trait->module});
    whole->also = program.scope;
    program.scope = whole;
    for (Type *p : parameters)
        if (p->is(Type::Kind::Parameter))
            p->parameter->bounds_in = &whole->also->in;
    in.arguments = program.joined(in.arguments, parameters);
    in.inner = own;
    for (uint32_t n = 0; n < own.count; n++)
        for (const Path *bound : own[n].bounds)
            require_declared(*bound, parameters[n], in);
    for (const Predicate &p : own.predicates) {
        Type *t = program.convert(*p.type, in);
        for (const Path *bound : p.bounds)
            require_declared(*bound, t, in);
    }
    if (unit.failures() == errors)
        rust::check_not_stricter(program, i, in, declared, f);
    program.scope = nullptr;
}

void Checker::require_declared(const Path &bound, Type *t,
                               const Environment &in)
{
    Unmet missing;
    const uint32_t errors = unit.failures();
    if ((program.bound_holds(bound, t, in, missing) &&
         program.condition_holds(bound, t, in, Constness::Maybe, missing)) ||
        unit.failures() != errors)
        return;
    /* (what an impl that is found asks is told as that) */
    if (missing.trait && !missing.wanted &&
        TypeTable::known(missing.trait.self()) != TypeTable::known(t))
        unsatisfied(bound.at, missing);
    else
        unit.error(bound.at, "E0276",
                   "impl has stricter requirements than trait");
}

} // namespace rust

} // extern "C++"
