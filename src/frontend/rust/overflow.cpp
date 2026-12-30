/* overflow.cpp - a bound that does not hold because the question has no end: an
 * impl that asks for itself again, or for ever larger types (E0275). */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* the question `wanted` that has no answer is asked again: whether it has none
   because it never ends.  rustc follows an impl that is the only one whose
   header fits without a look at its bounds, and then finds a circle; of
   several it looks at each, for which a circle is a bound that does not hold.
   What grows until the limit of recursion is an overflow in both. */
bool Program::is_endless(const TraitRef &wanted)
{
    if (retraced || has_overflowed || coherent_in)
        return false;
    Retrace now;
    retraced = &now;
    unit.quiet++;
    const size_t mark = types.mark();
    static_cast<void>(satisfies(wanted, false));
    types.undo(mark);
    unit.quiet--;
    retraced = nullptr;
    return now.is_endless;
}

/* how many impls have a header that is for wanted, their bounds aside */
uint32_t Program::count_headers(const TraitRef &wanted)
{
    /* (a header names types of other traits, which are no steps on the way) */
    Retrace *const outer = std::exchange(retraced, nullptr);
    uint32_t count = 0;
    for (Impl *i = wanted.trait->first_impl; i; i = i->next_of_trait)
        if (is_header_of(*i, wanted))
            count++;
    retraced = outer;
    return count;
}

/* the impls for wanted are looked for: false if that is no use, because it is a
   circle, or because the end is known not to come */
bool Program::begin_step(const TraitRef &wanted)
{
    Retrace &now = *retraced;
    /* (nothing is kept of the answers on the way: what asks for this much is
       taken to have an end) */
    constexpr uint32_t most_asked = 1u << 12;
    if (now.is_endless || now.asked++ >= most_asked)
        return false;
    OwnedArray<Type *> arguments;
    for (Type *argument : wanted.arguments)
        arguments.push_back(types.resolve(argument, false));
    bool is_only = now.steps.empty() || now.steps[now.steps.size() - 1].is_only;
    is_only = is_only && count_headers(wanted) == 1;
    for (const Retrace::Step &step : now.steps) {
        bool is_same = step.wanted.trait == wanted.trait;
        for (uint32_t n = 0; is_same && n < arguments.size(); n++)
            is_same = step.wanted.arguments[n] == arguments[n];
        if (!is_same)
            continue;
        now.is_endless = is_only && !now.asks_growth;
        return false;
    }
    /* (match_impl() goes no deeper than that) */
    constexpr uint32_t most = 90;
    if (now.steps.size() >= std::min(most, unit.root->recursion_limit)) {
        now.is_endless = true;
        return false;
    }
    now.steps.push_back({.wanted = {.trait = wanted.trait,
                                    .arguments = unit.pool.list(arguments)},
                         .is_only = is_only});
    return true;
}

void Program::end_step()
{
    retraced->steps.pop_back();
}

/* wanted, a `where` of an impl, taken from the impls: whether each
   asks for a larger type than the one before */
bool Program::grows(const TraitRef &wanted)
{
    if (retraced || has_overflowed)
        return false;
    Retrace now;
    now.asks_growth = true;
    retraced = &now;
    unit.quiet++;
    const size_t mark = types.mark();
    FoundImpl found;
    static_cast<void>(search_impls(wanted, false, found));
    types.undo(mark);
    unit.quiet--;
    retraced = nullptr;
    return now.is_endless;
}

/* whether a `where` of what is looked at says wanted */
bool Program::is_bound(const TraitRef &wanted)
{
    const Bound *by = nullptr;
    const size_t mark = types.mark();
    const Match found = match_bounds(wanted, false, by);
    types.undo(mark);
    return found != Match::None;
}

/* rustc says nothing after it */
void Program::refuse_endless(Location at, std::string_view what)
{
    unit.error(at, "E0275", "overflow evaluating %.*s",
               static_cast<int>(what.size()), what.data());
    has_overflowed = true;
    unit.is_over = true;
}

namespace
{

/* whether an impl's associated type is defined in terms of itself, through the
   others of the impl and the trait's defaults (E0275) */
class TypeCircle
{
  public:
    TypeCircle(Program &the_program, const Impl &the_impl, Environment &around)
        : program(the_program), unit(the_program.unit), impl(the_impl),
          in(around)
    {
    }
    bool is_in_itself(const Alias &a)
    {
        sought = a.name;
        seen.clear();
        follow(*a.type);
        return is_found;
    }

  private:
    Program &program;
    Unit &unit;
    const Impl &impl;
    Environment &in;
    Name sought{};
    OwnedArray<Name> seen;
    bool is_found = false;

    void follow(const TypeSyntax &t);
    void follow_path(const Path &p);
    void follow_name(Name name);
    bool follow_among(const List<Alias *> &all, Name name);
    bool is_own(const Path &p);
};

/* p is Self::A, <Self as Trait>::A or that of the type that the impl is for */
bool TypeCircle::is_own(const Path &p)
{
    if (!p.of)
        return p.segments.count == 2 &&
               unit.is_named(p.segments[0].name, "Self");
    if (!p.as_trait || p.segments.count != 1 ||
        unit.trait_of_path(*p.as_trait) != impl.trait)
        return false;
    Type *of = program.convert(*p.of, in);
    if (program.types.resolve(of, false) !=
        program.types.resolve(in.self, false))
        return false;
    const TraitRef as = program.convert_trait(*p.as_trait, of, in, false);
    for (uint32_t n = 1; n < as.arguments.count; n++)
        if (program.types.resolve(as.arguments[n], false) !=
            program.types.resolve(in.trait.arguments[n], false))
            return false;
    return true;
}

bool TypeCircle::follow_among(const List<Alias *> &all, Name name)
{
    for (const Alias *a : all)
        if (a->name == name) {
            if (a->type && a->generics.empty())
                follow(*a->type);
            return true;
        }
    return false;
}

void TypeCircle::follow_name(Name name)
{
    if (name == sought) {
        is_found = true;
        return;
    }
    for (const Name &one : seen)
        if (one == name)
            return;
    seen.push_back(name);
    if (follow_among(impl.types, name))
        return;
    static_cast<void>(follow_among(impl.trait->types, name));
}

void TypeCircle::follow_path(const Path &p)
{
    if (is_own(p)) {
        follow_name(p.last().name);
        return;
    }
    if (p.of)
        follow(*p.of);
    for (const PathSegment &s : p.segments)
        for (const TypeSyntax *argument : s.arguments)
            follow(*argument);
}

void TypeCircle::follow(const TypeSyntax &t)
{
    if (is_found)
        return;
    if (t.kind == TypeSyntax::Kind::Path) {
        follow_path(*t.path);
        return;
    }
    /* (a function's and an object's are names of the type, too, but no way to
       find it out: left to what uses them) */
    if (t.kind == TypeSyntax::Kind::Function ||
        t.kind == TypeSyntax::Kind::Object ||
        t.kind == TypeSyntax::Kind::Opaque)
        return;
    if (t.element)
        follow(*t.element);
    for (const TypeSyntax *element : t.elements)
        follow(*element);
}

} // namespace

/* rustc looks at every impl, and then ends.  false: nothing more is said of i */
bool Checker::check_endless(Impl &i)
{
    const uint32_t errors = unit.errors;
    i.was_followed = true;
    Environment in{.outer = i.generics, .module = i.module};
    unit.quiet++;
    program.open_generics(i.generics, in);
    in.self = program.self_of(i, in);
    in.trait = program.convert_trait(*i.trait_path, in.self, in, false);
    const bool is_given = program.is_bound(in.trait);
    unit.quiet--;
    for (const Alias *own : i.types) {
        /* (`where T: Trait`: its type is that bound's, not this one) */
        if (is_given || !own->type || !own->generics.empty())
            continue;
        unit.quiet++;
        const bool is_circle = TypeCircle(program, i, in).is_in_itself(*own);
        unit.quiet--;
        if (!is_circle)
            continue;
        const Spelled as(types, in.trait);
        unit.error(own->type->at, "E0275",
                   "overflow evaluating the type `%.*s` of `%s`",
                   unit.length_of(own->name), unit.text_of(own->name),
                   as.c_str());
        is_ending = true;
        program.scope = nullptr;
        return false;
    }
    for (const Predicate &p : i.generics.predicates)
        for (const Path *bound : p.bounds) {
            if (!p.type || !unit.trait_of_path(*bound))
                continue;
            unit.quiet++;
            Type *of = program.convert(*p.type, in);
            const TraitRef wanted =
                program.convert_trait(*bound, of, in, false);
            unit.quiet--;
            if (!program.grows(wanted))
                continue;
            const Spelled spelled(types, wanted);
            unit.error(p.type->at, "E0275",
                       "overflow evaluating the requirement `%s`",
                       spelled.c_str());
            is_ending = true;
        }
    program.scope = nullptr;
    return unit.errors == errors;
}

} // namespace rust

} // extern "C++"
