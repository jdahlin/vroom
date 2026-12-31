/*
 * unsize.cpp: which type is Unsize<another> (reference.coerce.unsize), for the
 * bounds that name the trait; Checker::unsizes is the coercion.
 */
module;

#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

bool Program::is_thin_pointer(const Type &t)
{
    if (t.is(Type::Kind::Function))
        return true;
    return (t.is(Type::Kind::Reference) || t.is(Type::Kind::Pointer)) &&
           !unsized_tail(t.element);
}

bool Program::only_in_tail(const Type &t, uint32_t i)
{
    OwnedArray<Type *> arguments;
    for (Type *argument : t.arguments)
        arguments.push_back(argument);
    Type *any = types.unknown();
    arguments[i] = any;
    Type *own = types.adt(t.adt, unit.pool.list(arguments));
    const Variant &v = t.adt->variants[0];
    bool is_only = true;
    for (uint32_t f = 0; f + 1 < v.fields.count; f++)
        is_only = is_only && !types.contains(field_type(own, v, f), any);
    return is_only;
}

/* a value of type `from` as the object `to`: it has the traits, with the types
   that `to` names */
static Match is_object_of(Program &program, Type *from, Type *to, bool commits)
{
    if (program.unsized_tail(from))
        return Match::None;
    Match found = Match::One;
    if (to->trait) {
        const TraitRef wanted = program.principal_of(*to, from);
        found = program.satisfies(wanted, commits);
        const List<ObjectType> names = program.object_types(*to->trait);
        for (uint32_t i = 0; i < names.count && found != Match::None; i++) {
            Type *got = program.associated_type(
                program.owner_of(wanted, names[i]), {.name = names[i].name});
            const size_t mark = program.types.mark();
            const bool fits =
                got && program.types.unify(
                           got, to->arguments[to->trait->generics.count + i]);
            if (!fits || !commits)
                program.types.undo(mark);
            if (!fits)
                found = Match::None;
        }
    }
    for (const Trait *one : to->autos)
        if (found != Match::None &&
            program.satisfies(program.standard_ref(*one, from), commits) ==
                Match::None)
            found = Match::None;
    return found;
}

/* dyn A as dyn B, where trait A: B, or with fewer auto traits */
static bool is_less_of(Program &program, Type *from, Type *to)
{
    TypeTable &types = program.types;
    for (const Trait *one : to->autos)
        if (!program.object_has(*from, *one))
            return false;
    if (!to->trait)
        return true;
    Type *const wanted = types.without_autos(to);
    const size_t mark = types.mark();
    if (types.unify(types.without_autos(from), wanted))
        return true;
    types.undo(mark);
    OwnedArray<TraitRef> supers;
    program.object_supers(from, supers);
    for (const TraitRef &super : supers) {
        if (super.trait != to->trait)
            continue;
        if (types.unify(program.object_of_super(*from, super), wanted))
            return true;
        types.undo(mark);
    }
    return false;
}

Match Program::unsizes(Type *from, Type *to, bool commits)
{
    from = types.resolve(TypeTable::known(from), false);
    to = types.resolve(TypeTable::known(to), false);
    if (from->is_open() || to->is_open())
        return Match::Several;
    const size_t mark = types.mark();
    bool fits = false;
    if (to->is(Type::Kind::Object)) {
        if (!from->is(Type::Kind::Object))
            return is_object_of(*this, from, to, commits);
        fits = is_less_of(*this, from, to);
    } else if (to->is(Type::Kind::Slice) && from->is(Type::Kind::Array)) {
        fits = types.unify(from->element, to->element);
    } else if (to->is(Type::Kind::Adt) && from->is(Type::Kind::Adt) &&
               from->adt == to->adt && unsized_tail(to)) {
        Match found = Match::One;
        for (uint32_t i = 0; i < from->arguments.count; i++) {
            const size_t before = types.mark();
            if (types.unify(from->arguments[i], to->arguments[i]))
                continue;
            types.undo(before);
            if (!only_in_tail(*from, i))
                found = Match::None;
        }
        const Variant &v = from->adt->variants[0];
        const uint32_t last = v.fields.count - 1;
        if (found != Match::None)
            found = unsizes(field_type(from, v, last), field_type(to, v, last),
                            commits);
        if (found == Match::None || !commits)
            types.undo(mark);
        return found;
    }
    if (!fits || !commits)
        types.undo(mark);
    if (fits)
        return Match::One;
    return Match::None;
}

} // namespace rust

} // extern "C++"
