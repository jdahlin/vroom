/*
 * lifetimes.cpp: the lifetimes a crate names and leaves out
 * (reference.lifetime-elision, .items.generics): each named one is declared,
 * and one is left out only where it is clear which is meant.
 *
 * A pass over the syntax, before any type is made: E0106, E0261, E0262, E0403,
 * E0496, E0581, E0582, E0637, E0726, and how many a path has (E0107).
 */
module;

#include <stdint.h>
#include <stdio.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

/* what a lifetime that is left out is */
enum class LeftOut : uint8_t {
    Any,      /* one of its own, or known otherwise */
    AnyButIn, /* ... but not in a path: Foo for Foo<'_> */
    Missing,  /* an error: nothing says which */
    Refused,  /* an error: only a named one can be meant */
    Given,    /* the same, for an impl's associated type */
    Implicit, /* asks for a feature: a parameter's `impl A<'_>` */
};

/* the lifetimes declared around a type, the inner ones first */
struct Declared {
    List<LifetimeParameter> names;
    const Declared *outer = nullptr;
    bool is_binder = false; /* for<'a> */
    /* no names, but an `impl A` that can name no binder's around it */
    bool is_opaque = false;
    /* those of a body's closures, which need not be around it */
    bool is_loose = false;
    const Function *of = nullptr; /* they are its own */
};

/* a lifetime that a function's result may take over: a name, or, if it has
   none, one of its own */
struct Candidate {
    Name name;
    uint32_t number = 0;
    /* `'a`, `&` or `'_`, and Foo for Foo<'_> */
    enum class Written : uint8_t { Named, Elided, Hidden };
    Written as = Written::Named;
    Location at;

    bool is_same(const Candidate &other) const
    {
        return name == other.name && number == other.number;
    }
};

class LifetimeCheck
{
  public:
    LifetimeCheck(Unit &of, bool is_body) : unit(of)
    {
        in_body = is_body;
    }

    void function(const Function &f, const Declared *outer);
    void body(const FlowBody &of, const OwnedArray<Expression *> &all);
    void implementation(const Impl &i);
    void trait(const Trait &t);
    void adt(const Adt &a);
    void alias(const Alias &a, const Declared *outer, LeftOut missing);
    void constant(const Constant &c, const Declared *outer);
    /* the lints single_use_lifetimes and unused_lifetimes */
    void report_uses(const List<LifetimeParameter> &all);

  private:
    void use(const LifetimeParameter &p);
    void given_back(Location at, Candidate::Written as);
    void report_mismatch(const OwnedArray<Candidate> &taken,
                         const OwnedArray<Candidate> &given);
    void unused(const LifetimeParameter &p);
    void declare(const List<LifetimeParameter> &all, const Declared *outer);
    void declare_types(const List<Generic> &all, const List<Generic> &outer);
    void generics(const Generics &all, const Declared &in);
    void named(const Lifetime &one, const Declared *in);
    void outlived(const List<Lifetime> &all, const Declared *in);
    void left_out(Location at, const char *how_written);
    void implicit(Location at);
    void in_path(const PathSegment &s, uint32_t missing);
    void type(const TypeSyntax &t, const Declared *in);
    void path(const Path &p, const Declared *in, bool is_trait);
    void segment(const PathSegment &s, const Declared *in,
                 const Generics *declared, const char *what);
    void bound(const Path &p, const Declared *in);
    void bounds(const List<Path *> &all, const Declared *in);
    /* the parameters and result of fn() -> A and Fn() -> A */
    void signature(const List<TypeSyntax *> &parameters,
                   const TypeSyntax *result, const Declared *in);
    void result_of(const TypeSyntax &t, const Declared *in,
                   const OwnedArray<Candidate> &found);
    void require_bound(const List<LifetimeParameter> &binder,
                       const List<TypeSyntax *> &arguments,
                       const List<Lifetime> &also, const TypeSyntax &result,
                       const char *code, Name binding);
    void statements(const Block &b, const Declared *in);
    void missing_type(Location at);
    /* what a type's constant names, which is a body of its own */
    void in_constant(const Expression &e, const Declared *in);
    void in_discriminants(const Adt &a);
    void expression(const Expression &e, const Declared *in);

    static bool names(const TypeSyntax &t, Name lifetime);
    static bool names(const Path &p, Name lifetime);

    Unit &unit;
    LeftOut how = LeftOut::Any;
    bool in_body = false;
    /* a type's constant: in_constant() has said all of its names */
    bool is_constant = false;
    const Module *feature_of = nullptr;
    const Module *module = nullptr; /* where what is looked at is */
    /* where a result may take its lifetime from; null: not looked for */
    OwnedArray<Candidate> *candidates = nullptr;
    /* ... whose names are these: a binder's within a parameter is none */
    const Declared *candidates_in = nullptr;
    uint32_t own = 0;
    /* a result's errors are one */
    bool is_result = false;
    bool is_bound = false; /* in the bounds of what is generic */
    /* a function's result: what it has, and the one that it takes */
    OwnedArray<Candidate> *returned = nullptr;
    Candidate result_takes;
    Name result_is; /* the name of the one that it takes, if it leaves it out */
    uint32_t missing_count = 0;
    Location missing_at;
};

/* ---- names ---- */

void LifetimeCheck::declare(const List<LifetimeParameter> &all,
                            const Declared *outer)
{
    for (uint32_t i = 0; i < all.count; i++) {
        const LifetimeParameter &p = all[i];
        const int length = unit.length_of(p.name);
        const char *text = unit.text_of(p.name);
        if (unit.is_named(p.name, "_")) {
            unit.error(p.at, "E0637", "`'_` cannot be used here");
            continue;
        }
        if (unit.is_named(p.name, "static")) {
            unit.error(p.at, "E0262",
                       "invalid lifetime parameter name: `'static`");
            continue;
        }
        bool is_reported = false;
        for (uint32_t k = 0; k < i && !is_reported; k++)
            if (all[k].name == p.name &&
                unit.site(all[k].at.expansion) == unit.site(p.at.expansion)) {
                is_reported = true;
                unit.error(p.at, "E0403",
                           "the name `'%.*s` is already used for a generic "
                           "parameter in this item's generic parameters",
                           length, text);
            }
        for (const Declared *around = outer; around; around = around->outer)
            for (const LifetimeParameter &other : around->names)
                if (other.name == p.name && !is_reported && !around->is_loose &&
                    unit.site(other.at.expansion) ==
                        unit.site(p.at.expansion)) {
                    is_reported = true;
                    unit.error(p.at, "E0496",
                               "lifetime name `'%.*s` shadows a lifetime name "
                               "that is already in scope",
                               length, text);
                }
    }
}

void LifetimeCheck::use(const LifetimeParameter &p)
{
    bool may_be_left_out = false;
    if (is_result)
        may_be_left_out = result_is == p.name;
    else if (is_bound)
        may_be_left_out = false;
    else
        may_be_left_out = candidates || (how == LeftOut::AnyButIn && !in_body);
    if (p.uses || !may_be_left_out)
        p.uses = 2;
    else
        p.uses = 1;
}

void LifetimeCheck::unused(const LifetimeParameter &p)
{
    unit.lint(Lint::UnusedLifetimes, p.at,
              "lifetime parameter `'%.*s` never used", unit.length_of(p.name),
              unit.text_of(p.name));
}

void LifetimeCheck::report_uses(const List<LifetimeParameter> &all)
{
    for (const LifetimeParameter &p : all) {
        const int length = unit.length_of(p.name);
        const char *text = unit.text_of(p.name);
        if (!p.uses)
            unused(p);
        else if (p.uses == 1 && p.bounds.empty())
            unit.lint(Lint::SingleUseLifetimes, p.at,
                      "lifetime parameter `'%.*s` only used once", length,
                      text);
    }
}

void LifetimeCheck::named(const Lifetime &one, const Declared *in)
{
    if (unit.is_named(one.name, "static")) {
        if (candidates)
            candidates->push_back({.name = one.name, .at = one.at});
        else if (returned)
            returned->push_back({.name = one.name, .at = one.at});
        return;
    }
    bool is_beyond = false, is_inside = candidates_in != nullptr;
    for (const Declared *around = in; around; around = around->outer) {
        is_inside = is_inside && around != candidates_in;
        is_beyond = is_beyond || around->is_opaque;
        for (const LifetimeParameter &p : around->names) {
            if (p.name != one.name)
                continue;
            use(p);
            if (is_beyond && around->is_binder)
                unit.error(one.at, "E0657",
                           "`impl Trait` cannot capture higher-ranked "
                           "lifetime from outer `impl Trait`");
            if (candidates && !(is_inside && around->is_binder))
                candidates->push_back({.name = one.name, .at = one.at});
            if (!candidates && returned)
                returned->push_back({.name = one.name, .at = one.at});
            return;
        }
    }
    if (is_constant)
        return;
    unit.error(one.at, "E0261", "use of undeclared lifetime name `'%.*s`",
               unit.length_of(one.name), unit.text_of(one.name));
}

/* a result's, that is left out: it is the one that it takes */
void LifetimeCheck::given_back(Location at, Candidate::Written as)
{
    if (candidates || !returned || !is_result)
        return;
    Candidate made = result_takes;
    made.as = as;
    made.at = at;
    returned->push_back(made);
}

/* the lint mismatched_lifetime_syntaxes: one lifetime of a result, and those
   of what it may be made of */
void LifetimeCheck::report_mismatch(const OwnedArray<Candidate> &taken,
                                    const OwnedArray<Candidate> &given)
{
    using Written = Candidate::Written;
    for (uint32_t i = 0; i < given.size(); i++) {
        bool is_first = true, is_taken = false;
        bool is_named = false, is_elided = false, is_hidden = false;
        for (uint32_t k = 0; k < i; k++)
            is_first = is_first && !given[k].is_same(given[i]);
        if (!is_first)
            continue;
        const Candidate *left_out = nullptr;
        for (const OwnedArray<Candidate> *all : {&taken, &given})
            for (const Candidate &c : *all) {
                if (!c.is_same(given[i]))
                    continue;
                is_taken = is_taken || all == &taken;
                is_named = is_named || c.as == Written::Named;
                is_elided = is_elided || c.as == Written::Elided;
                is_hidden = is_hidden || c.as == Written::Hidden;
                if (!left_out && c.as != Written::Named)
                    left_out = &c;
            }
        if (!is_taken || !left_out || is_named + is_elided + is_hidden < 2)
            continue;
        const char *how_written = "eliding", *elsewhere = "named";
        if (is_hidden && is_elided && is_named)
            how_written = "hiding or eliding";
        else if (is_hidden)
            how_written = "hiding";
        if (!is_named)
            elsewhere = "elided";
        unit.lint(Lint::MismatchedLifetimes, left_out->at,
                  "%s a lifetime that's %s elsewhere is confusing", how_written,
                  elsewhere);
    }
}

void LifetimeCheck::left_out(Location at, const char *how_written)
{
    switch (how) {
    case LeftOut::Any:
    case LeftOut::AnyButIn:
        if (candidates)
            candidates->push_back(
                {.number = ++own, .as = Candidate::Written::Elided, .at = at});
        else
            given_back(at, Candidate::Written::Elided);
        break;
    case LeftOut::Missing:
        if (is_result) {
            if (!missing_count++)
                missing_at = at;
            break;
        }
        unit.error(at, "E0106", "missing lifetime specifier");
        break;
    case LeftOut::Refused:
        if (*how_written == '&')
            unit.error(at, "E0637",
                       "`&` without an explicit lifetime name cannot be used "
                       "here");
        else
            unit.error(at, "E0637", "`'_` cannot be used here");
        break;
    case LeftOut::Implicit:
        implicit(at);
        break;
    case LeftOut::Given:
        if (*how_written == '&')
            unit.error(at, nullptr, "missing lifetime in associated type");
        else
            unit.error(at, "E0637", "`'_` cannot be used here");
        break;
    }
}

/* a parameter's impl A<'_>, impl A<B = &u8> */
void LifetimeCheck::implicit(Location at)
{
    if (feature_of && !unit.has_feature(*feature_of->root(),
                                        "anonymous_lifetime_in_impl_trait"))
        unit.error(at, "E0658",
                   "anonymous lifetimes in `impl Trait` are unstable");
}

/* Foo for Foo<'_, '_> */
void LifetimeCheck::in_path(const PathSegment &s, uint32_t missing)
{
    switch (how) {
    case LeftOut::Any:
        for (uint32_t i = 0; i < missing && candidates; i++)
            candidates->push_back({.number = ++own,
                                   .as = Candidate::Written::Hidden,
                                   .at = s.at});
        given_back(s.at, Candidate::Written::Hidden);
        break;
    case LeftOut::Implicit:
        implicit(s.at);
        break;
    case LeftOut::Refused:
    case LeftOut::Given:
    case LeftOut::Missing:
        if (is_result) {
            if (!missing_count)
                missing_at = s.at;
            missing_count += missing;
            break;
        }
        if (missing > 1)
            unit.error(s.at, "E0106", "missing lifetime specifiers");
        else
            unit.error(s.at, "E0106", "missing lifetime specifier");
        break;
    case LeftOut::AnyButIn:
        unit.error(s.at, "E0726", "implicit elided lifetime not allowed here");
        break;
    }
}

void LifetimeCheck::outlived(const List<Lifetime> &all, const Declared *in)
{
    for (const Lifetime &one : all) {
        if (!unit.is_named(one.name, "_"))
            named(one, in);
        else if (!in_body)
            left_out(one.at, "'_");
    }
}

/* ---- types ---- */

bool LifetimeCheck::names(const Path &p, Name lifetime)
{
    bool found = p.of && names(*p.of, lifetime);
    if (p.as_trait)
        found = found || names(*p.as_trait, lifetime);
    for (const PathSegment &s : p.segments) {
        for (const Lifetime &one : s.lifetimes)
            found = found || one.name == lifetime;
        for (const TypeSyntax *argument : s.arguments)
            found = found || names(*argument, lifetime);
        for (const TypeBinding &b : s.bindings)
            found = found || (b.type && names(*b.type, lifetime));
    }
    return found;
}

bool LifetimeCheck::names(const TypeSyntax &t, Name lifetime)
{
    bool found = t.lifetime.name == lifetime;
    for (const Lifetime &one : t.outlives)
        found = found || one.name == lifetime;
    if (t.path && t.kind == TypeSyntax::Kind::Path)
        found = found || names(*t.path, lifetime);
    if (t.element)
        found = found || names(*t.element, lifetime);
    for (const TypeSyntax *element : t.elements)
        found = found || names(*element, lifetime);
    for (const Path *bound : t.bounds)
        found = found || names(*bound, lifetime);
    return found;
}

void LifetimeCheck::segment(const PathSegment &s, const Declared *in,
                            const Generics *declared, const char *what)
{
    for (const Lifetime &one : s.lifetimes) {
        if (unit.is_named(one.name, "_"))
            left_out(one.at, "'_");
        else
            named(one, in);
    }
    if (declared && s.lifetimes.empty() && !declared->lifetimes.empty() &&
        !s.is_parenthesized) {
        in_path(s, declared->lifetimes.count);
    } else if (declared && !s.lifetimes.empty() &&
               s.lifetimes.count != declared->lifetimes.count) {
        const char *ending = "s";
        if (declared->lifetimes.count == 1)
            ending = "";
        const char *given = "arguments were";
        if (s.lifetimes.count == 1)
            given = "argument was";
        unit.error(s.at, "E0107",
                   "%s takes %u lifetime argument%s but %u lifetime %s "
                   "supplied",
                   what, declared->lifetimes.count, ending, s.lifetimes.count,
                   given);
    }
    /* Fn(A) -> B */
    if (s.is_parenthesized) {
        signature(s.arguments[0]->elements, s.bindings[0].type, in);
        return;
    }
    for (const TypeSyntax *argument : s.arguments)
        type(*argument, in);
    for (const TypeBinding &b : s.bindings) {
        for (const TypeSyntax *argument : b.arguments)
            type(*argument, in);
        if (b.type)
            type(*b.type, in);
    }
}

/* a type of the library's that is written without its lifetimes */
static bool is_stand_in(const Unit &unit, const Definitions &d)
{
    return !unit.has_library && ((d.adt && d.adt->module->in_core) ||
                                 (d.alias && d.alias->module->in_core) ||
                                 (d.trait && d.trait->module->in_core));
}

void LifetimeCheck::path(const Path &p, const Declared *in, bool is_trait)
{
    if (p.of)
        type(*p.of, in);
    if (p.as_trait)
        path(*p.as_trait, in, true);
    if (p.is_made || !p.scope) {
        for (const PathSegment &s : p.segments)
            segment(s, in, nullptr, "");
        return;
    }
    /* (Holder<'a>::Item: its Holder<'a> is read as a type once more) */
    const bool outer = is_bound;
    for (uint32_t i = 0; i < p.segments.count; i++) {
        is_bound = outer || i + 1 < p.segments.count;
        const Generics *declared = nullptr;
        const char *what = "struct";
        /* (what a type's own name is behind is another's) */
        if (!p.of && !p.as_trait) {
            const Resolved r = unit.resolve(p, i + 1, Namespace::Type, false);
            /* (the stand-in's have none) */
            if (r.found && r.next == i + 1 && !is_stand_in(unit, *r.found)) {
                if (r.found->adt) {
                    declared = &r.found->adt->generics;
                    if (r.found->adt->is_enum)
                        what = "enum";
                    else if (r.found->adt->is_union)
                        what = "union";
                } else if (r.found->alias) {
                    declared = &r.found->alias->generics;
                    what = "type alias";
                } else if (r.found->trait && is_trait) {
                    declared = &r.found->trait->generics;
                    what = "trait";
                }
            }
        }
        segment(p.segments[i], in, declared, what);
    }
}

void LifetimeCheck::bound(const Path &p, const Declared *in)
{
    declare(p.binder, in);
    const Declared own_names{.names = p.binder, .outer = in, .is_binder = true};
    path(p, &own_names, true);
    const PathSegment &s = p.last();
    if (p.binder.empty())
        return;
    for (const TypeBinding &b : s.bindings) {
        if (!b.type)
            continue;
        OwnedArray<Lifetime> given;
        for (const List<Lifetime> *some : {&s.lifetimes, &b.lifetimes})
            for (const Lifetime &one : *some)
                given.push_back(one);
        require_bound(p.binder, s.arguments, unit.pool.list(given), *b.type,
                      "E0582", b.name);
    }
}

void LifetimeCheck::bounds(const List<Path *> &all, const Declared *in)
{
    for (const Path *one : all)
        bound(*one, in);
}

/* for<'a> fn() -> &'a u8: no argument says which 'a is */
void LifetimeCheck::require_bound(const List<LifetimeParameter> &binder,
                                  const List<TypeSyntax *> &arguments,
                                  const List<Lifetime> &also,
                                  const TypeSyntax &result, const char *code,
                                  Name binding)
{
    for (const LifetimeParameter &p : binder) {
        bool is_given = !names(result, p.name);
        for (const TypeSyntax *argument : arguments)
            is_given = is_given || names(*argument, p.name);
        for (const Lifetime &one : also)
            is_given = is_given || one.name == p.name;
        if (is_given)
            continue;
        if (binding)
            unit.error(result.at, code,
                       "binding for associated type `%.*s` references lifetime "
                       "`'%.*s`, which does not appear in the trait input "
                       "types",
                       unit.length_of(binding), unit.text_of(binding),
                       unit.length_of(p.name), unit.text_of(p.name));
        else
            unit.error(result.at, code,
                       "return type references lifetime `'%.*s`, which is not "
                       "constrained by the fn input types",
                       unit.length_of(p.name), unit.text_of(p.name));
    }
}

/* found: the lifetimes of what the result may be made of.  One: it is that */
void LifetimeCheck::result_of(const TypeSyntax &t, const Declared *in,
                              const OwnedArray<Candidate> &found)
{
    bool is_one = !found.empty();
    for (const Candidate &c : found)
        is_one = is_one && c.is_same(found[0]);
    const LeftOut outer = how;
    const bool was_result = is_result;
    const uint32_t outer_count = missing_count;
    const Location outer_at = missing_at;
    OwnedArray<Candidate> *const outer_candidates = candidates;
    candidates = nullptr;
    is_result = true;
    missing_count = 0;
    how = LeftOut::Missing;
    const Name outer_result = std::exchange(result_is, {});
    if (is_one) {
        how = LeftOut::Any;
        result_is = found[0].name;
        result_takes = found[0];
    }
    type(t, in);
    result_is = outer_result;
    if (missing_count > 1)
        unit.error(missing_at, "E0106", "missing lifetime specifiers");
    else if (missing_count)
        unit.error(missing_at, "E0106", "missing lifetime specifier");
    how = outer;
    is_result = was_result;
    missing_count = outer_count;
    missing_at = outer_at;
    candidates = outer_candidates;
}

void LifetimeCheck::signature(const List<TypeSyntax *> &parameters,
                              const TypeSyntax *result, const Declared *in)
{
    const LeftOut outer = how;
    OwnedArray<Candidate> *const outer_candidates = candidates;
    OwnedArray<Candidate> found;
    how = LeftOut::Any;
    candidates = &found;
    OwnedArray<Candidate> *const outer_returned =
        std::exchange(returned, nullptr);
    const Declared *const outer_in = std::exchange(candidates_in, in);
    for (const TypeSyntax *parameter : parameters)
        type(*parameter, in);
    candidates = nullptr;
    candidates_in = outer_in;
    if (result)
        result_of(*result, in, found);
    returned = outer_returned;
    how = outer;
    candidates = outer_candidates;
}

void LifetimeCheck::type(const TypeSyntax &t, const Declared *in)
{
    /* unsafe<'a> &'a T */
    const Declared unsafe{.names = t.binder, .outer = in, .is_binder = true};
    if (t.kind != TypeSyntax::Kind::Function && !t.binder.empty()) {
        declare(t.binder, in);
        for (const LifetimeParameter &p : t.binder)
            p.uses = 0;
        in = &unsafe;
    }
    switch (t.kind) {
    case TypeSyntax::Kind::Reference:
        if (!t.lifetime.name)
            left_out(t.at, "&");
        else if (unit.is_named(t.lifetime.name, "_"))
            left_out(t.lifetime.at, "'_");
        else
            named(t.lifetime, in);
        type(*t.element, in);
        break;
    case TypeSyntax::Kind::Pointer:
    case TypeSyntax::Kind::Slice:
        type(*t.element, in);
        break;
    case TypeSyntax::Kind::Array:
        type(*t.element, in);
        in_constant(*t.length, in);
        break;
    case TypeSyntax::Kind::Constant:
        in_constant(*t.length, in);
        break;
    case TypeSyntax::Kind::Tuple:
        for (const TypeSyntax *element : t.elements)
            type(*element, in);
        break;
    case TypeSyntax::Kind::Path:
        path(*t.path, in, false);
        break;
    case TypeSyntax::Kind::Function: {
        declare(t.binder, in);
        const Declared inner{.names = t.binder, .outer = in, .is_binder = true};
        for (const LifetimeParameter &p : t.binder)
            p.uses = 0;
        const bool was_result = std::exchange(is_result, false);
        signature(t.elements, t.element, &inner);
        is_result = was_result;
        report_uses(t.binder);
        if (t.element)
            require_bound(t.binder, t.elements, {}, *t.element, "E0581", {});
        break;
    }
    case TypeSyntax::Kind::Object:
        if (t.outlives.count > 1)
            unit.error(t.outlives[1].at, "E0226",
                       "only a single explicit lifetime bound is permitted");
        outlived(t.outlives, in);
        bounds(t.bounds, in);
        break;
    case TypeSyntax::Kind::Opaque: {
        const Declared inner{.names = {}, .outer = in, .is_opaque = true};
        outlived(t.outlives, &inner);
        for (const Lifetime &one : t.captures) {
            if (unit.is_named(one.name, "_") && how == LeftOut::Any)
                given_back(one.at, Candidate::Written::Elided);
            if (unit.is_named(one.name, "static"))
                unit.error(one.at, nullptr,
                           "expected lifetime parameter in `use<...>` precise "
                           "captures list, found `'static`");
            else if (!unit.is_named(one.name, "_"))
                named(one, &inner);
        }
        bounds(t.bounds, &inner);
        break;
    }
    case TypeSyntax::Kind::Field:
        type(*t.element, in);
        break;
    case TypeSyntax::Kind::Never:
    case TypeSyntax::Kind::Inferred:
    case TypeSyntax::Kind::Primitive:
        break;
    }
    if (in == &unsafe)
        for (const LifetimeParameter &p : t.binder)
            if (!p.uses)
                unused(p);
}

/* ---- items ---- */

/* the bounds of what a list of generics declares */
void LifetimeCheck::generics(const Generics &all, const Declared &in)
{
    const LeftOut outer = how;
    const bool was_bound = std::exchange(is_bound, true);
    how = LeftOut::Refused;
    for (const LifetimeParameter &p : all.lifetimes)
        outlived(p.bounds, &in);
    for (const LifetimeParameter &p : all.orders) {
        if (unit.is_named(p.name, "_"))
            left_out(p.at, "'_");
        else
            named({.name = p.name, .at = p.at}, &in);
        outlived(p.bounds, &in);
    }
    for (const Generic &g : all) {
        /* (a parameter's `impl A<'_>`) */
        how = LeftOut::Refused;
        if (g.is_implicit)
            how = LeftOut::Implicit;
        bounds(g.bounds, &in);
        outlived(g.outlives, &in);
        how = LeftOut::Refused;
        if (g.constant)
            type(*g.constant, &in);
        if (g.standard)
            type(*g.standard, &in);
    }
    for (const Predicate &p : all.predicates) {
        declare(p.binder, &in);
        const Declared inner{
            .names = p.binder, .outer = &in, .is_binder = true};
        /* (made of `impl A<B: C<'_>>`) */
        if (p.type->path && p.type->path->of)
            how = LeftOut::Any;
        else
            how = LeftOut::Refused;
        type(*p.type, &inner);
        bounds(p.bounds, &inner);
        outlived(p.outlives, &inner);
        /* (T: A<B: C<'a>> is a predicate of its own, too) */
        bool is_plain = !p.type->path || !p.type->path->of;
        for (const Predicate &other : all.predicates)
            is_plain = is_plain && (&other == &p || !other.type->path ||
                                    !other.type->path->of || p.binder.empty());
        if (is_plain)
            report_uses(p.binder);
    }
    is_bound = was_bound;
    how = outer;
}

/* the references in the type of a `self`, whose lifetime the result has
   whatever the other parameters are */
static void references_in(const TypeSyntax &t, OwnedArray<Lifetime> &out)
{
    if (t.kind == TypeSyntax::Kind::Reference)
        out.push_back(t.lifetime);
    if (t.element)
        references_in(*t.element, out);
    for (const TypeSyntax *element : t.elements)
        references_in(*element, out);
    if (t.kind == TypeSyntax::Kind::Path)
        for (const PathSegment &s : t.path->segments)
            for (const TypeSyntax *argument : s.arguments)
                references_in(*argument, out);
}

/* a parameter of the names of those around it */
void LifetimeCheck::declare_types(const List<Generic> &all,
                                  const List<Generic> &outer)
{
    for (const Generic &g : all)
        for (const Generic &other : outer)
            if (g.name == other.name && !g.is_implicit &&
                g.at.expansion == other.at.expansion)
                unit.error(g.at, "E0403",
                           "the name `%.*s` is already used for a generic "
                           "parameter in this item's generic parameters",
                           unit.length_of(g.name), unit.text_of(g.name));
}

void LifetimeCheck::function(const Function &f, const Declared *outer)
{
    module = f.module;
    feature_of = f.module;
    if (f.impl)
        declare_types(f.generics, f.impl->generics);
    else if (f.trait)
        declare_types(f.generics, f.trait->generics);
    declare(f.generics.lifetimes, outer);
    const Declared in{.names = f.generics.lifetimes, .outer = outer, .of = &f};
    generics(f.generics, in);
    OwnedArray<Candidate> found;
    candidates = &found;
    candidates_in = &in;
    how = LeftOut::Any;
    if (f.coroutine == Coroutine::Async)
        how = LeftOut::AnyButIn;
    OwnedArray<Lifetime> of_self;
    OwnedArray<Candidate> taken, given;
    for (uint32_t i = 0; i < f.parameters.count; i++) {
        type(*f.parameters[i].type, &in);
        /* (A::<'a>: patterns are not looked at) */
        if (f.parameters[i].pattern &&
            f.parameters[i].pattern->kind != Pattern::Kind::Binding &&
            f.parameters[i].pattern->kind != Pattern::Kind::Wildcard)
            for (const Declared *some = &in; some; some = some->outer)
                for (const LifetimeParameter &p : some->names)
                    p.uses = 2;
        if (i || !f.has_self)
            continue;
        for (const Candidate &c : found)
            taken.push_back(c);
        found.clear();
        references_in(*f.parameters[0].type, of_self);
    }
    candidates = nullptr;
    candidates_in = nullptr;
    how = LeftOut::Any;
    if (!f.result)
        return;
    /* (the first that it leaves out) */
    uint32_t number_of_self = 0;
    for (const Candidate &c : taken)
        if (!number_of_self)
            number_of_self = c.number;
    for (const Candidate &c : found)
        taken.push_back(c);
    if (!of_self.empty())
        found.clear();
    for (const Lifetime &one : of_self) {
        Candidate made{.name = one.name};
        if (!one.name || unit.is_named(one.name, "_"))
            made = {.number = ++own};
        if (made.number && of_self.size() == 1 && number_of_self)
            made.number = number_of_self;
        found.push_back(made);
    }
    returned = &given;
    result_of(*f.result, &in, found);
    returned = nullptr;
    report_mismatch(taken, given);
}

void LifetimeCheck::alias(const Alias &a, const Declared *outer,
                          LeftOut missing)
{
    module = a.module;
    declare(a.generics.lifetimes, outer);
    const Declared in{.names = a.generics.lifetimes, .outer = outer};
    generics(a.generics, in);
    how = LeftOut::Refused;
    bounds(a.bounds, &in);
    outlived(a.outlives, &in);
    how = missing;
    if (a.type)
        type(*a.type, &in);
    how = LeftOut::Any;
}

/* (one that is left out is 'static) */
void LifetimeCheck::constant(const Constant &c, const Declared *outer)
{
    module = c.module;
    Declared in{.names = {}, .outer = outer};
    if (c.function)
        in.names = c.function->generics.lifetimes;
    if (c.annotation)
        type(*c.annotation, &in);
}

void LifetimeCheck::implementation(const Impl &i)
{
    module = i.module;
    declare(i.generics.lifetimes, nullptr);
    const Declared in{.names = i.generics.lifetimes};
    generics(i.generics, in);
    how = LeftOut::AnyButIn;
    if (i.trait_path)
        path(*i.trait_path, &in, true);
    type(*i.self_type, &in);
    how = LeftOut::Any;
    for (const Function *f : i.functions)
        function(*f, &in);
    for (const Alias *a : i.types) {
        declare_types(a->generics, i.generics);
        alias(*a, &in, LeftOut::Given);
    }
    for (const Constant *c : i.constants)
        constant(*c, &in);
}

void LifetimeCheck::trait(const Trait &t)
{
    module = t.module;
    declare(t.generics.lifetimes, nullptr);
    const Declared in{.names = t.generics.lifetimes};
    generics(t.generics, in);
    how = LeftOut::Refused;
    bounds(t.supertraits, &in);
    outlived(t.outlives, &in);
    how = LeftOut::Any;
    for (const Function *f : t.functions)
        function(*f, &in);
    for (const Alias *a : t.types) {
        declare_types(a->generics, t.generics);
        alias(*a, &in, LeftOut::Refused);
    }
    how = LeftOut::AnyButIn;
    for (const Constant *c : t.constants)
        constant(*c, &in);
    how = LeftOut::Any;
}

void LifetimeCheck::adt(const Adt &a)
{
    module = a.module;
    declare(a.generics.lifetimes, nullptr);
    const Declared in{.names = a.generics.lifetimes};
    generics(a.generics, in);
    how = LeftOut::Missing;
    for (const Variant &v : a.variants)
        for (const FieldSyntax &f : v.fields)
            type(*f.type, &in);
    how = LeftOut::Any;
    in_discriminants(a);
}

/* ---- bodies ---- */

/* the lifetimes that the tokens name but neither declare nor have as a loop's
   label */
static void lifetimes_in(const Unit &unit, const List<Token> &tokens,
                         OwnedArray<Lifetime> &out)
{
    OwnedArray<Name> own;
    TokenKind before = TokenKind::End;
    bool is_declaring = false, may_declare = false;
    for (uint32_t i = 0; i < tokens.count; i++) {
        const Token &t = tokens[i];
        TokenKind after = TokenKind::End;
        if (i + 1 < tokens.count)
            after = tokens[i + 1].kind;
        /* for<'a>, impl<'a>, fn f<'a> */
        if (t.kind == TokenKind::For || t.kind == TokenKind::Impl ||
            before == TokenKind::Fn || before == TokenKind::Struct ||
            before == TokenKind::Enum || before == TokenKind::Trait ||
            before == TokenKind::Type)
            may_declare = after == TokenKind::Less;
        else if (t.kind == TokenKind::Less)
            is_declaring = std::exchange(may_declare, false);
        else if (t.kind == TokenKind::Greater)
            is_declaring = false;
        const bool is_label = before == TokenKind::Break ||
                              before == TokenKind::Continue ||
                              (after == TokenKind::Colon && !is_declaring);
        before = t.kind;
        if (t.kind != TokenKind::Lifetime || is_label)
            continue;
        if (is_declaring)
            own.push_back(t.name);
        bool is_own =
            unit.is_named(t.name, "static") || unit.is_named(t.name, "_");
        for (const Name name : own)
            is_own = is_own || name == t.name;
        if (!is_own)
            out.push_back({.name = t.name, .at = t.at});
    }
}

/* (rustc's ribs: what is around such a constant is not seen from it, or with
   the features that let it be generic, only what no call decides) */
void LifetimeCheck::in_constant(const Expression &e, const Declared *in)
{
    if (is_constant)
        return;
    OwnedArray<Lifetime> all;
    lifetimes_in(unit, e.more().written, all);
    if (all.empty())
        return;
    const Module *root = module->root();
    const bool sees_all = unit.has_feature(*root, "generic_const_exprs");
    const bool sees_some =
        sees_all || unit.has_feature(*root, "gca_min_const_items");
    for (const Lifetime &one : all) {
        bool is_found = false, is_of_call = false;
        for (const Declared *around = in; around && !is_found;
             around = around->outer)
            for (const LifetimeParameter &p : around->names) {
                if (p.name != one.name || is_found)
                    continue;
                is_found = true;
                is_of_call = around->is_binder || around->is_loose ||
                             (around->of && is_late(*around->of, p));
                use(p);
            }
        if (sees_some && !is_found)
            named(one, in);
        else if (sees_some && is_of_call)
            unit.error(one.at, nullptr,
                       "cannot capture late-bound lifetime in constant");
        else if (!sees_all)
            unit.error(one.at, nullptr,
                       "generic parameters may not be used in const "
                       "operations");
    }
}

/* a discriminant is one for all that the enum's parameters are */
void LifetimeCheck::in_discriminants(const Adt &a)
{
    for (Variant &v : a.variants) {
        if (!v.discriminant)
            continue;
        OwnedArray<Location> all;
        OwnedArray<Lifetime> lifetimes;
        lifetimes_in(unit, v.discriminant->more().written, lifetimes);
        for (const Lifetime &one : lifetimes)
            for (const LifetimeParameter &p : a.generics.lifetimes)
                if (p.name == one.name)
                    all.push_back(one.at);
        TokenKind before = TokenKind::End;
        for (const Token &t : v.discriminant->more().written) {
            const bool is_first =
                before != TokenKind::PathSeparator && before != TokenKind::Dot;
            before = t.kind;
            if (t.kind != TokenKind::Identifier || !is_first)
                continue;
            for (const Generic &g : a.generics)
                if (g.name == t.name)
                    all.push_back(t.at);
        }
        for (const Location at : all)
            unit.error(at, nullptr,
                       "generic parameters may not be used in enum "
                       "discriminant values");
        if (!all.empty())
            v.discriminant = nullptr;
    }
}

void LifetimeCheck::statements(const Block &b, const Declared *in)
{
    for (const Statement &s : b.statements)
        if (s.annotation)
            type(*s.annotation, in);
}

void LifetimeCheck::missing_type(Location at)
{
    unit.error(at, nullptr,
               "implicit types in closure signatures are forbidden when "
               "`for<...>` is present");
}

void LifetimeCheck::expression(const Expression &e, const Declared *in)
{
    if (e.more().has_binder)
        how = LeftOut::Refused;
    if (e.kind == Expression::Kind::Closure)
        for (const Parameter &p : e.more().parameters) {
            if (p.type)
                type(*p.type, in);
            if (e.more().has_binder && !p.type)
                missing_type(p.pattern->at);
        }
    if (e.annotation)
        type(*e.annotation, in);
    else if (e.more().has_binder &&
             (e.left->kind != Expression::Kind::Closure || !e.left->annotation))
        missing_type(e.at);
    how = LeftOut::Any;
    if (e.path)
        path(*e.path, in, false);
    if (e.method)
        segment(*e.method, in, nullptr, "");
    if (e.block)
        statements(*e.block, in);
    if (e.kind == Expression::Kind::Repeat)
        in_constant(*e.right, in);
}

void LifetimeCheck::body(const FlowBody &of,
                         const OwnedArray<Expression *> &all)
{
    is_constant = of.value && !of.value->more().written.empty();
    if (of.function)
        module = of.function->module;
    else if (of.constant)
        module = of.constant->module;
    const List<LifetimeParameter> none;
    const List<LifetimeParameter> *of_item = &none, *of_function = &none;
    if (const Function *f = of.function) {
        of_function = &f->generics.lifetimes;
        if (f->impl)
            of_item = &f->impl->generics.lifetimes;
        else if (f->trait)
            of_item = &f->trait->generics.lifetimes;
        const Declared outer{.names = *of_item};
        const Declared in{.names = *of_function, .outer = &outer, .of = f};
        if (f->body)
            statements(*f->body, &in);
    }
    /* (a closure's binder is taken to hold in the whole body) */
    OwnedArray<LifetimeParameter> bound;
    for (const Expression *e : all)
        for (const LifetimeParameter &p : e->more().binder)
            bound.push_back(p);
    const Declared outer{.names = *of_item};
    const Declared in{
        .names = *of_function, .outer = &outer, .of = of.function};
    const List<LifetimeParameter> binders{.items = bound.data(),
                                          .count = bound.size()};
    const Declared inner{.names = binders, .outer = &in, .is_loose = true};
    for (const Expression *e : all) {
        const Declared *around = &inner;
        if (!e->more().binder.empty())
            around = &in;
        if (e->kind == Expression::Kind::Closure && !e->more().binder.empty()) {
            declare(e->more().binder, around);
            around = &inner;
        }
        expression(*e, around);
    }
}

} // namespace

void check_lifetimes(Program &program)
{
    const Unit &unit = program.unit;
    LifetimeCheck check(program.unit, false);
    for (const Adt *a : unit.adts)
        if (a->module->is_compiled(unit.root))
            check.adt(*a);
    for (const Trait *t : unit.traits)
        if (t->module->is_compiled(unit.root))
            check.trait(*t);
    for (const Impl *i : unit.impls)
        if (i->module->is_compiled(unit.root))
            check.implementation(*i);
    for (const Function *f : unit.functions)
        if (f->module->is_compiled(unit.root))
            check.function(*f, nullptr);
    for (const Constant *c : unit.constants)
        if (c->module->is_compiled(unit.root))
            check.constant(*c, nullptr);
    for (const Alias *a : unit.aliases)
        if (a->module->is_compiled(unit.root))
            check.alias(*a, nullptr, LeftOut::Missing);
}

void check_lifetime_uses(Program &program)
{
    const Unit &unit = program.unit;
    LifetimeCheck check(program.unit, false);
    for (const Trait *t : unit.traits)
        for (const Function *f : t->functions)
            check.report_uses(f->generics.lifetimes);
    for (const Impl *i : unit.impls) {
        if (i->is_derived)
            continue;
        check.report_uses(i->generics.lifetimes);
        for (const Function *f : i->functions)
            check.report_uses(f->generics.lifetimes);
    }
    for (const Function *f : unit.functions)
        check.report_uses(f->generics.lifetimes);
}

void check_lifetimes(Program &program, const FlowBody &body,
                     const OwnedArray<Expression *> &expressions)
{
    LifetimeCheck(program.unit, true).body(body, expressions);
}

} // namespace rust

} // extern "C++"
