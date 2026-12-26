/*
 * auto-traits.cpp: which types have Send, Sync, Unpin and the other traits of
 * `auto trait` (reference.special-types-traits.auto-traits).
 *
 * What an impl says of a type, for or against, is so.  Any other type has the
 * trait if all it is made of have it; what is in itself has it if the rest
 * has.  The library's own bodies are taken to be right.
 */
#include "program.h"

#include "checker.h"

namespace rust
{

/* whether i's header is of wanted, whatever its bounds say */
bool Program::is_header_of(Impl &i, const TraitRef &wanted)
{
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{
        .outer = i.generics,
        .arguments = {.items = unknown.data(), .count = i.generics.count},
        .module = i.module};
    const size_t mark = types.mark();
    const bool missed = names_missing;
    names_missing = false;
    const bool is = match_header(i, wanted, in) && !names_missing;
    names_missing = missed;
    types.undo(mark);
    return is;
}

/* the type of v's i-th field in t, with its opaque types */
Type *Program::written_field_type(Type *t, const Variant &v, uint32_t i)
{
    return convert(*v.fields[i].type, environment_of_adt(t));
}

/* what t is made of has the trait */
bool Program::made_of(const TraitRef &wanted, Type *t)
{
    bool all = true;
    switch (t->kind) {
    case Type::Kind::Reference:
    case Type::Kind::Pointer:
    case Type::Kind::Array:
    case Type::Kind::Slice:
        return satisfies(with_self(wanted, t->element), false) != Match::None;
    case Type::Kind::Tuple:
        for (Type *part : t->arguments)
            all =
                all && satisfies(with_self(wanted, part), false) != Match::None;
        return all;
    case Type::Kind::Closure:
        for (const Capture &c : t->closure->captures)
            all = all &&
                  satisfies(with_self(wanted, c.type), false) != Match::None;
        return all;
    case Type::Kind::Adt:
        if (is_lang(*t, "phantom_data"))
            return satisfies(with_self(wanted, t->arguments[0]), false) !=
                   Match::None;
        if (t->adt->is_external)
            return false;
        for (const Variant &v : t->adt->variants)
            for (uint32_t i = 0; all && i < v.fields.count; i++)
                all = satisfies(with_self(wanted, written_field_type(t, v, i)),
                                false) != Match::None;
        return all;
    default:
        return true;
    }
}

/* t's hidden type; null: it is not known here */
Type *Program::seen_through(Type *t)
{
    if (Type *found = revealed_type(t))
        return found;
    const Type *of = types.definition(t->function, t->arguments);
    bool is_open = t->has_unknown;
    for (const Type *argument : t->arguments)
        is_open = is_open || argument->has_parameter;
    if (is_open || t->function->trait || t->function->is_alias ||
        !t->function->body || of->is_revealing ||
        (checker && checker->checks(*t->function)))
        return nullptr;
    return hidden_type(t);
}

/* dyn A + Send, or of a trait A: Send */
bool Program::object_has(const Type &object, const Trait &wanted)
{
    if (object.trait && extends(*object.trait, wanted))
        return true;
    for (const Trait *one : object.autos)
        if (one == &wanted)
            return true;
    return false;
}

Match Program::satisfies_auto(const TraitRef &wanted, bool commits)
{
    Type *t = types.resolve(TypeTable::known(wanted.self()), false);
    if (!wanted.trait->is_auto || t->is(Type::Kind::Unknown) ||
        (checker && checker->is_in_library()))
        return Match::One;
    if (t->is(Type::Kind::Parameter))
        return Match::None;
    if (t->is(Type::Kind::Object)) {
        if (object_has(*t, *wanted.trait))
            return Match::One;
        /* (impl Unpin for dyn A) */
        FoundImpl found;
        return find_impl(wanted, commits, found);
    }
    if (t->is_coroutine() && wanted.trait == unpin_trait) {
        const Coroutine kind = t->closure->coroutine;
        if (kind == Coroutine::Async || kind == Coroutine::AsyncGen ||
            t->closure->expression->is_static)
            return Match::None;
        return Match::One;
    }
    if (t->is(Type::Kind::Opaque)) {
        Type *hidden = seen_through(t);
        /* (each impl has its own: only the trait's bounds are known) */
        if (!hidden && t->function->trait)
            return Match::None;
        if (!hidden || hidden == t)
            return Match::One;
        return satisfies(with_self(wanted, hidden), commits);
    }
    for (const Asking &one : asking)
        if (one.trait == wanted.trait && one.type == t) {
            matches_cut++;
            return Match::One;
        }
    /* (what is true if t has it is kept until the first question is answered:
       a type may be a part of the others many times) */
    const size_t own = asking.size();
    asking.push_back({.trait = wanted.trait, .type = t});
    const Match found = search_auto(wanted, t, commits);
    if (!own || found != Match::One)
        asking.resize(own);
    return found;
}

Match Program::search_auto(const TraitRef &wanted, Type *t, bool commits)
{
    if (is_refused(wanted))
        return Match::None;
    for (Impl *i = wanted.trait->first_impl; i; i = i->next_of_trait)
        if (is_header_of(*i, wanted)) {
            FoundImpl found;
            return find_impl(wanted, commits, found);
        }
    if (made_of(wanted, t))
        return Match::One;
    return Match::None;
}

} // namespace rust
