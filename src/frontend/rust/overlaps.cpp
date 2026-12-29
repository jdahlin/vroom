/*
 * overlaps.cpp: what two impls may not both have.
 *
 * Those that are of a type alone may not have a name twice for any type
 * (reference.items.impl.inherent, E0592).  Of a trait's, one that is for a part
 * of what another is for replaces the items that the other says are `default`
 * (specialization, E0520).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* both are of a type alone, and may be of the same one */
bool Program::are_of_same(Impl &a, Impl &b)
{
    coherent_in = a.module->root();
    const size_t mark = types.mark();
    const std::array<Impl *, 2> impls{&a, &b};
    std::array<Environment, 2> of;
    for (uint32_t k = 0; k < impls.size(); k++) {
        Impl &i = *impls[k];
        OwnedArray<Type *> unknown;
        for (uint32_t n = 0; n < i.generics.count; n++)
            unknown.push_back(types.unknown());
        of[k] = {.outer = i.generics,
                 .arguments = unit.pool.list(unknown),
                 .module = i.module};
        of[k].self = self_of(i, of[k]);
    }
    bool both = types.unify(of[0].self, of[1].self);
    for (uint32_t k = 0; k < impls.size(); k++) {
        Unmet missing;
        both = both && !fails(impls[k]->generics, 0, of[k], missing);
    }
    types.undo(mark);
    coherent_in = nullptr;
    return both;
}

/* (types that only differ in lifetimes are not told apart: functions of the one
   may have an impl each) */
static bool has_function(const Type &t)
{
    if (t.is(Type::Kind::Function))
        return true;
    bool has = t.element && has_function(*TypeTable::known(t.element));
    for (Type *argument : t.arguments)
        has = has || has_function(*TypeTable::known(argument));
    return has;
}

/* a later impl of the same type has the name too (those of a `macro` are not
   the names that others write) */
void Checker::require_unique(Impl &i, Name name, Location at)
{
    if (at.expansion && unit.expansions[at.expansion].is_opaque)
        return;
    bool is_shared = false;
    const NameEntry &entry = unit.entry(name);
    for (const Function *f = entry.first_method; f; f = f->same_name)
        is_shared = is_shared || is_later_twin(i, f->impl, f->at);
    for (const Constant *c = entry.first_constant; c; c = c->same_name)
        is_shared = is_shared || is_later_twin(i, c->function->impl, c->at);
    if (is_shared)
        unit.error(at, "E0592", "duplicate definitions with name `%.*s`",
                   unit.length_of(name), unit.text_of(name));
}

bool Checker::is_later_twin(Impl &i, Impl *other, Location at)
{
    return other && !other->trait_path && i.at.at < other->at.at &&
           other->module->root() == i.module->root() &&
           !(at.expansion && unit.expansions[at.expansion].is_opaque) &&
           program.are_of_same(i, *other);
}

void Checker::check_duplicates(Impl &i)
{
    Environment in{.module = i.module};
    program.open_generics(i.generics, in);
    const bool has = has_function(*TypeTable::known(program.self_of(i, in)));
    program.scope = nullptr;
    if (has)
        return;
    for (const Function *f : i.functions)
        require_unique(i, f->name, f->at);
    for (const Constant *c : i.constants) {
        require_unique(i, c->name, c->at);
        for (const Function *f : i.functions)
            if (f->name == c->name)
                unit.error(f->at, "E0592",
                           "duplicate definitions with name `%.*s`",
                           unit.length_of(f->name), unit.text_of(f->name));
    }
}

/* ---- specialization ---- */

enum class Replaceable : uint8_t { Absent, Never, Always };

template <class T>
static void find_item(const List<T *> &items, Name name, Replaceable &found)
{
    for (const T *item : items) {
        if (item->name != name)
            continue;
        found = Replaceable::Never;
        if (item->is_default)
            found = Replaceable::Always;
    }
}

static Replaceable item_of(const Impl &i, Name name)
{
    auto found = Replaceable::Absent;
    find_item(i.functions, name, found);
    find_item(i.constants, name, found);
    find_item(i.types, name, found);
    /* (an impl without the item has the trait's) */
    if (found == Replaceable::Absent && !i.is_partial)
        found = Replaceable::Never;
    if (found == Replaceable::Never && i.is_partial)
        found = Replaceable::Always;
    return found;
}

void Checker::require_replaceable(Impl &i, Name name, Location at)
{
    Impl *nearest = nullptr;
    auto found = Replaceable::Always;
    /* (what is wrong with the headers has been said) */
    unit.quiet++;
    for (Impl *other = i.trait->first_impl; other;
         other = other->next_of_trait) {
        const Replaceable item = item_of(*other, name);
        if (other == &i || other->is_wrong || item == Replaceable::Absent ||
            !program.is_part_of(i, *other) || program.is_part_of(*other, i) ||
            (nearest && !program.is_part_of(*other, *nearest)))
            continue;
        nearest = other;
        found = item;
    }
    unit.quiet--;
    if (found == Replaceable::Always)
        return;
    unit.error(at, "E0520",
               "`%.*s` specializes an item from a parent `impl`, but that item "
               "is not marked `default`",
               unit.length_of(name), unit.text_of(name));
}

void Checker::check_replaced(Impl &i)
{
    if (i.is_wrong || i.is_negative || !i.module->root()->may_specialize)
        return;
    for (const Function *f : i.functions)
        require_replaceable(i, f->name, f->at);
    for (const Constant *c : i.constants)
        require_replaceable(i, c->name, c->at);
    for (const Alias *a : i.types)
        require_replaceable(i, a->name, a->at);
}

} // namespace rust

} // extern "C++"
