/*
 * auto-traits.cpp: which types have Send, Sync, Unpin and the other traits of
 * `auto trait` (reference.special-types-traits.auto-traits).
 *
 * What an impl says of a type, for or against, is so.  Any other type has the
 * trait if all it is made of have it; what is in itself has it if the rest
 * has.  The library's own bodies are taken to be right.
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

/* whether i's header is of wanted, whatever its bounds say */
bool Program::is_header_of(Impl &i, const TraitRef &wanted)
{
    if (i.names_missing || !may_be_header(i, wanted))
        return false;
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{
        .outer = i.generics,
        .arguments = {.items = unknown.data(), .count = i.generics.count},
        .module = i.module};
    const size_t mark = types.mark(), projected = projections.size();
    const bool missed = names_missing, were_open = has_open_constants;
    names_missing = false;
    /* (what the header names and is not there is noted only then) */
    matching++;
    const bool is = match_header(i, wanted, in) && !names_missing;
    matching--;
    /* (the arguments that i keeps are not those of its trait) */
    i.names_missing = names_missing;
    names_missing = missed;
    has_open_constants = were_open;
    projections.resize(projected);
    types.undo(mark);
    return is;
}

/* the type of v's i-th field in t, with its opaque types */
Type *Program::written_field_type(Type *t, const Variant &v, uint32_t i)
{
    return convert(*v.fields[i].type, environment_of_adt(t));
}

/* wanted is not so for the coroutine t: for what of it */
void Program::blame(const Trait &trait, const Type *t, Type *part,
                    bool is_whole)
{
    if (!t->is_coroutine())
        return;
    matches_cut++; /* (it is asked again, for the reason) */
    if (refused.coroutine)
        return;
    refused.trait = &trait;
    refused.coroutine = t;
    /* (a tuple is one of others) */
    refused.part = types.resolve(part, false);
    refused.is_whole = is_whole && !refused.part->is(Type::Kind::Tuple);
}

/* what the coroutine t has where it stops has the trait too.  (what is not
   known yet has, and is asked again: Checker::check_kept) */
bool Program::keeps_only(const TraitRef &wanted, Type *t)
{
    const Expression &e = *t->closure->expression;
    if (!e.more().is_held_known) {
        matches_cut++; /* (the answer is not to be kept) */
        kept_questions.push_back({.trait = with_self(wanted, t)});
        return true;
    }
    for (Type *held : e.more().held) {
        /* (of another instance of the function) */
        if (held->has_parameter) {
            const Type *in = t->closure->in;
            if (!t->closure->is_erased && scope)
                in = scope->in.function;
            if (!e.more().held_in || !in)
                continue;
            const List<Type *> &from = e.more().held_in->arguments;
            for (uint32_t i = 0; i < from.count && i < in->arguments.count; i++)
                held = types.replaced(held, from[i], in->arguments[i]);
        }
        if (satisfies(with_self(wanted, held), false) != Match::None)
            continue;
        blame(*wanted.trait, t, held, true);
        return false;
    }
    return true;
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
        for (const Capture &c : t->closure->captures) {
            if (satisfies(with_self(wanted, c.type), false) != Match::None)
                continue;
            /* (what is captured in a generic function was not of this type) */
            blame(*wanted.trait, t, c.type,
                  c.type->has_parameter || !t->closure->in ||
                      t->closure->in->arguments.empty());
            return false;
        }
        return !t->is_coroutine() || keeps_only(wanted, t);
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
        if (!hidden && t->function->trait) {
            /* (what is said of what a function returns is not known here) */
            if (unit.has_feature(*unit.root, "return_type_notation"))
                return Match::One;
            refused = {};
            return Match::None;
        }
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
    if (is_refused(wanted)) {
        refused = {};
        return Match::None;
    }
    const uint64_t head = head_of(*TypeTable::known(wanted.self()));
    const List<ImplEntry> all = impls_of(*wanted.trait);
    for (uint32_t n = all.count; n-- > 0;)
        if (may_be_for_head(all.items[n], head) &&
            is_header_of(*all.items[n].impl, wanted)) {
            FoundImpl found;
            return find_impl(wanted, commits, found);
        }
    if (made_of(wanted, t))
        return Match::One;
    return Match::None;
}

} // namespace rust

} // extern "C++"
