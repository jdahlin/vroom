/*
 * traits.cpp: which types implement a trait (reference.items.impl.trait),
 * and the ones whose impls the compiler itself knows (Marker).
 */
#include "program.h"

namespace rust
{

/* t's parts all implement trait, and t, if a struct or enum, derives it */
bool Program::parts_satisfy(Type *t, const Trait &trait, uint32_t derive)
{
    switch (t->kind) {
    case Type::Kind::Tuple:
        break;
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
        all_do = all_do && satisfies(argument, trait);
    return all_do;
}

static bool is_primitive(const Type &t)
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

bool Program::satisfies(Type *t, const Trait &trait)
{
    t = TypeTable::known(t);
    bool is_open =
        t->is(Type::Kind::Unknown) && t->unknown == Type::Unknown::Any;
    FoundImpl found;
    switch (trait.marker) {
    case Marker::Always:
        return true;
    case Marker::Copy:
        if (is_primitive(*t))
            return true;
        if (t->is(Type::Kind::Reference))
            return !t->is_mutable;
        return parts_satisfy(t, trait, derive::Copy) ||
               find_impl(trait, t, false, found);
    case Marker::Eq:
        return !t->is(Type::Kind::Float) && satisfies(t, *equal_trait);
    case Marker::Integer:
        return is_open || t->is_integral();
    case Marker::Signed:
        return is_open || (t->is_integral() &&
                           (t->is_signed || t->is(Type::Kind::Unknown)));
    case Marker::Unsigned:
        return is_open || (t->is_integral() && !t->is_signed);
    case Marker::Float:
        return is_open || (t->is_number() && !t->is_integral());
    case Marker::Primitive:
        return is_primitive(*t);
    case Marker::EqualParts:
        return parts_satisfy(t, *equal_trait, derive::PartialEq);
    case Marker::CloneParts:
        return parts_satisfy(t, *clone_trait, derive::Clone);
    case Marker::DebugParts:
        return parts_satisfy(t, *debug_trait, derive::Debug);
    case Marker::None:
        return is_open || find_impl(trait, t, false, found);
    }
    return false;
}

const Trait *Program::unsatisfied(List<Generic> generics,
                                  List<Type *> arguments, Type *&by)
{
    for (uint32_t i = 0; i < generics.count; i++)
        for (const Path *bound : generics[i].bounds) {
            const Trait *trait = trait_named(bound->last().name);
            if (!trait) {
                const PathSegment &named = bound->last();
                unit.error(named.at, "E0405", "cannot find trait `%.*s`",
                           unit.length_of(named.name),
                           unit.text_of(named.name));
                return nullptr;
            }
            if (satisfies(arguments[i], *trait))
                continue;
            by = arguments[i];
            return trait;
        }
    return nullptr;
}

bool Program::match_self(const Impl &i, Type *t, List<Type *> &arguments)
{
    /* an impl of bounds on itself would be asked without end */
    constexpr uint32_t deepest = 100;
    if (depth > deepest)
        return false;
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.append(types.unknown());
    Environment in{
        .outer = i.generics,
        .arguments = {.items = unknown.data(), .count = i.generics.count}};
    depth++;
    size_t mark = types.mark();
    Type *by = nullptr;
    bool matches = types.unify(convert(*i.self_type, in), t) &&
                   !unsatisfied(i.generics, in.arguments, by);
    if (matches) {
        for (Type *&argument : unknown)
            argument = types.resolve(argument, false);
        arguments = unit.pool.list(unknown);
    } else {
        types.undo(mark);
    }
    depth--;
    return matches;
}

bool Program::find_impl(const Trait &trait, Type *t, bool commits,
                        FoundImpl &out)
{
    for (Impl *i = trait.first_impl; i; i = i->next_of_trait) {
        size_t mark = types.mark();
        List<Type *> arguments;
        if (!match_self(*i, t, arguments))
            continue;
        if (!commits)
            types.undo(mark);
        out = {.impl = i, .arguments = arguments};
        return true;
    }
    return false;
}

} // namespace rust
