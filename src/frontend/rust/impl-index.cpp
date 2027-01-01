/* impl-index.cpp - the impls that may be for a type.  Debug has one for each of
 * thousands of types, and as many have a function `new`; all but a few are for
 * another type, which their entry says: nothing else of them is looked at. */
module;

#include <algorithm>
#include <bit>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

static uint64_t head_of_kind(Type::Kind kind)
{
    return static_cast<uint64_t>(kind) + 1;
}

/* what t has in common with the types that an impl for it is for; 0: it may be
   any.  (a pointer is no number this small) */
uint64_t Program::head_of(const Type &t)
{
    if (t.is(Type::Kind::Unknown) || t.is(Type::Kind::Opaque))
        return 0;
    if (t.is(Type::Kind::Adt))
        return std::bit_cast<uintptr_t>(t.adt);
    if (t.is_number())
        return std::bit_cast<uintptr_t>(&t);
    return head_of_kind(t.kind);
}

/* ... an impl's; 0 as well while its form is not known */
uint64_t Program::head_of(const Impl &i)
{
    if (i.has_forms) {
        if (i.forms.empty() || !i.forms[0])
            return 0;
        return head_of(*i.forms[0]);
    }
    switch (i.self_type->kind) {
    case TypeSyntax::Kind::Reference:
        return head_of_kind(Type::Kind::Reference);
    case TypeSyntax::Kind::Pointer:
        return head_of_kind(Type::Kind::Pointer);
    case TypeSyntax::Kind::Array:
        return head_of_kind(Type::Kind::Array);
    case TypeSyntax::Kind::Slice:
        return head_of_kind(Type::Kind::Slice);
    case TypeSyntax::Kind::Tuple:
        return head_of_kind(Type::Kind::Tuple);
    case TypeSyntax::Kind::Never:
        return head_of_kind(Type::Kind::Never);
    default:
        return 0;
    }
}

/* `made`, the newest first, goes behind what is there, which is the oldest
   first.  (who goes through a list is in the entries that were there) */
void Program::add_entries(ImplEntries &to, const OwnedArray<ImplEntry> &made)
{
    const uint32_t more = made.size();
    if (to.count + more > to.room.count) {
        OwnedArray<ImplEntry> room;
        for (uint32_t n = 0; n < to.count; n++)
            room.push_back(to.room[n]);
        room.resize(std::max(to.count + more, 2 * to.count));
        to.room = unit.pool.list(room);
    }
    for (uint32_t n = more; n-- > 0;)
        to.room.items[to.count++] = made[n];
}

/* the impls of the trait, the last is the newest: Trait::first_impl's order
   from the end */
List<ImplEntry> Program::impls_of(const Trait &trait)
{
    TraitImpls &known = impls_by_trait[&trait];
    if (known.newest != trait.first_impl) {
        OwnedArray<ImplEntry> made;
        for (Impl *i = trait.first_impl; i != known.newest;
             i = i->next_of_trait)
            made.push_back({.head = head_of(*i), .impl = i});
        known.newest = trait.first_impl;
        add_entries(known.impls, made);
    }
    return known.impls.all();
}

/* (NameEntry::first_method's order from the end) */
const Program::Methods &Program::methods_named(Name name)
{
    Methods &known = methods_by_name[name.id];
    Function *const newest = unit.entry(name).first_method;
    if (known.newest == newest)
        return known;
    OwnedArray<ImplEntry> of_impls, of_traits;
    for (Function *f = newest; f != known.newest; f = f->same_name) {
        known.has_wrapped =
            known.has_wrapped || (f->has_self && is_wrapped(*f));
        if (f->impl)
            of_impls.push_back(
                {.head = head_of(*f->impl), .impl = f->impl, .function = f});
        if (f->trait)
            of_traits.push_back({.function = f});
    }
    known.newest = newest;
    add_entries(known.of_impls, of_impls);
    add_entries(known.of_traits, of_traits);
    return known;
}

/* whether the entry's impl may be for a type of the head.  (its own is known
   once the impl has been asked for) */
bool Program::may_be_for_head(ImplEntry &entry, uint64_t head)
{
    if (!entry.head)
        entry.head = head_of(*entry.impl);
    return !entry.head || !head || entry.head == head;
}

} // namespace rust

} // extern "C++"
