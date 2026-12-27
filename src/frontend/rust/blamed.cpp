/*
 * blamed.cpp: where it is said that a bound of a function does not hold: at the
 * argument whose type has the parameter that the bound is of, as rustc's
 * adjust_fulfillment_error_for_expr_obligation finds it.
 */
#include <array>
#include <utility>

#include "checker.h"
#include "flow.h"
#include "program.h"
#include "syntax.h"
#include "types.h"
#include "unit.h"

namespace rust
{

/* the parameters that a bound is of, those of the function itself first */
static void find_blamed(Unit &unit, const Function &f, const Unmet &missing,
                        OwnedArray<Name> &out)
{
    if (missing.of) {
        out.push_back(missing.of);
        return;
    }
    /* (a trait's own function: Self is the parameter) */
    if (!missing.predicate) {
        out.push_back(unit.intern("Self"));
        return;
    }
    std::array<List<Generic>, 2> all = {f.generics, {}};
    if (f.impl)
        all[1] = f.impl->generics;
    else if (f.trait)
        all[1] = f.trait->generics;
    for (const List<Generic> &generics : all)
        for (const Generic &g : generics) {
            bool names = names_type(*missing.predicate->type, g.name);
            for (const TypeSyntax *t : missing.bound->last().arguments)
                names = names || names_type(*t, g.name);
            if (names) {
                out.push_back(g.name);
                break;
            }
        }
    if (f.trait && names_self(unit, *missing.predicate->type))
        out.push_back(unit.intern("Self"));
}

/* the argument that is written for the parameter: f::<A>, B::<A>::f */
static const TypeSyntax *written_for(const Path &path, const Function &f,
                                     Name name)
{
    const uint32_t last = path.segments.count - 1;
    List<Generic> owner;
    if (f.trait)
        owner = f.trait->generics;
    for (uint32_t own = 0; own < 2 && own <= last; own++) {
        List<Generic> generics = f.generics;
        if (own)
            generics = owner;
        const List<TypeSyntax *> given = path.segments[last - own].arguments;
        for (uint32_t i = 0; i < generics.count && i < given.count; i++)
            if (generics[i].name == name)
                return given[i];
    }
    return nullptr;
}

/* ... in an argument of a projection it says nothing of what is given */
static bool has_part(const TypeSyntax &syntax, Name name)
{
    bool found = false;
    if (const Path *path = syntax.path) {
        if (path->of)
            return false;
        found = path->segments.count == 1 && path->segments[0].name == name;
        for (const PathSegment &s : path->segments)
            for (const TypeSyntax *argument : s.arguments)
                found = found || has_part(*argument, name);
    }
    if (syntax.element)
        found = found || has_part(*syntax.element, name);
    for (const TypeSyntax *element : syntax.elements)
        found = found || has_part(*element, name);
    return found;
}

/* whether the function's parameter i has the generic one in its type */
static bool takes(Unit &unit, const Function &f, uint32_t i, Name name)
{
    const TypeSyntax &type = *f.parameters[i].type;
    return has_part(type, name) ||
           (f.impl && has_part(type, unit.intern("Self")) &&
            has_part(*f.impl->self_type, name));
}

/* ... for a closure that takes others */
static bool fits_call(const Type &closure, const TraitRef &wanted)
{
    const Type *given = TypeTable::known(wanted.arguments[1]);
    const List<Type *> takes = closure.closure->parameters;
    if (given->arguments.count != takes.count)
        return false;
    for (uint32_t i = 0; i < takes.count; i++)
        if (TypeTable::known(takes[i]) != TypeTable::known(given->arguments[i]))
            return false;
    return true;
}

/* e names the function, or calls it as a method */
Location Checker::blamed(const Expression &e, const Function &f,
                         const Unmet &missing) const
{
    const bool is_method = e.kind == Expression::Kind::MethodCall;
    const Type *self = TypeTable::known(missing.trait.self());
    if (self->is(Type::Kind::Closure) && self->closure->expression &&
        missing.trait.trait->marker == Marker::Callable &&
        !fits_call(*self, missing.trait))
        return e.at;
    const Expression *call = nullptr;
    if (is_method)
        call = &e;
    for (const Expression *other : expressions)
        if (other->kind == Expression::Kind::Call && other->left == &e)
            call = other;
    OwnedArray<Name> names;
    find_blamed(unit, f, missing, names);
    for (const Name name : names) {
        if (e.path)
            if (const TypeSyntax *t = written_for(*e.path, f, name))
                return t->at;
        if (e.path && e.path->of && name == unit.intern("Self"))
            return e.path->of->at;
        if (!call)
            continue;
        uint32_t count = 0, at = 0;
        for (uint32_t i = 0; i < f.parameters.count; i++)
            if (takes(unit, f, i, name)) {
                count++;
                at = i;
            }
        if (count != 1)
            continue;
        if (is_method && !at)
            return e.at;
        if (is_method)
            at--;
        if (at < call->items.count)
            return starts_at(*call->items[at]);
    }
    return e.at;
}

} // namespace rust
