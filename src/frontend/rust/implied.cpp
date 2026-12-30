/*
 * implied.cpp: which of a struct's, enum's or union's generics outlive one of
 * its lifetimes, because its fields' types ask for that (Rust's RFC 2093): of
 * `struct A<'a, T> { b: &'a T }` it is known that T: 'a.  A type's fields need
 * not be looked at where the type is used, however deep they are.  What a field
 * asks for through the type itself is known only when that is, so the walk is
 * done again until nothing changes.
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

namespace
{

/* what `region` is among a's own; count of both: none of them */
uint32_t place_of(const RegionScope &own, uint32_t region)
{
    for (uint32_t i = 0; i < own.names.count; i++)
        if (own.names[i].region == region)
            return i;
    for (uint32_t i = 0; i < own.arguments.count; i++)
        if (own.arguments[i].regions.count == 1 &&
            own.arguments[i].regions[0] == region)
            return own.names.count + i;
    return own.names.count + own.arguments.count;
}

} // namespace

/* one walk of the fields; true: it has found more */
bool Program::find_implied(Adt &a)
{
    GenericScope *const asker = scope;
    Environment in{.adt = &a, .module = a.module};
    unit.quiet++;
    open_generics(a.generics, in);
    in.self = types.adt(&a, in.arguments);
    RegionTable table(*this);
    table.is_item = true;
    RegionScope own{.in = in};
    table.body = &own;
    table.open(own, a.generics);
    own.self = table.fresh(in.self);
    const uint32_t declared = table.known.size();
    for (const Variant &v : a.variants)
        for (const FieldSyntax &f : v.fields)
            table.imply(table.convert(*f.type, convert(*f.type, in), own));
    unit.quiet--;
    scope = asker;
    OwnedArray<ImpliedOutlives> all;
    for (const ImpliedOutlives &one : a.implied)
        all.push_back(one);
    const uint32_t before = all.size(),
                   none = own.names.count + own.arguments.count;
    bool is_more = false;
    for (uint32_t i = declared; i < table.known.size(); i++) {
        const RegionConstraint &c = table.known[i];
        /* (no field says T: 'static: that is written) */
        if (c.shorter == static_region || c.longer == static_region ||
            c.longer == c.shorter)
            continue;
        const ImpliedOutlives found{.longer = place_of(own, c.longer),
                                    .shorter = place_of(own, c.shorter)};
        /* (<T as A>::B: 'a: that is seen in the fields) */
        if (found.longer == none || found.shorter >= own.names.count) {
            is_more = is_more || found.longer == none;
            continue;
        }
        bool is_new = true;
        for (const ImpliedOutlives &one : all)
            is_new = is_new && (one.longer != found.longer ||
                                one.shorter != found.shorter);
        if (is_new)
            all.push_back(found);
    }
    const bool is_changed =
        all.size() != before || (is_more && !a.implies_more);
    a.implies_more = a.implies_more || is_more;
    if (is_changed)
        a.implied = unit.pool.list(all);
    return is_changed;
}

const List<ImpliedOutlives> &Program::implied_by(Adt &a)
{
    if (a.has_implied)
        return a.implied;
    if (is_finding_implied()) {
        if (a.implied_round == implied_round)
            return a.implied;
        a.implied_round = implied_round;
        implied_types.push_back(&a);
        implied_changed = find_implied(a) || implied_changed;
        return a.implied;
    }
    do {
        implied_types.clear();
        implied_changed = false;
        implied_round = ++implied_rounds;
        a.implied_round = implied_round;
        implied_types.push_back(&a);
        implied_changed = find_implied(a) || implied_changed;
    } while (implied_changed);
    implied_round = 0;
    for (Adt *one : implied_types)
        one->has_implied = true;
    implied_types.clear();
    return a.implied;
}

} // namespace rust

} // extern "C++"
