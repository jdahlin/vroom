/*
 * reuse a::b as c { ... }: a function with b's signature that calls b (the
 * feature fn_delegation, rust-lang/rfcs#3530).
 *
 * The parser leaves a Function with a Delegation (parse-delegation.cpp).  Once
 * names are bound, the function called is found, its signature copied, with the
 * generics that nothing is given for as generics of the new function, and the
 * body made: the call, whose first argument is the block that was written.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{
namespace
{

struct ReplacedType {
    Name name;
    TypeSyntax *by = nullptr;
};

struct ReplacedLifetime {
    Name name;
    Lifetime by;
};

/* copies a function's syntax into another, where its generics are others */
class SignatureCopy
{
  public:
    SignatureCopy(Unit &crate_unit, Function &made)
        : unit(crate_unit), into(made)
    {
    }

    OwnedArray<ReplacedType> types;
    OwnedArray<ReplacedLifetime> lifetimes;
    TypeSyntax *self = nullptr; /* what Self is; null: the same */

    TypeSyntax *type(const TypeSyntax *t);
    Path *path(const Path *p);
    Lifetime lifetime(const Lifetime &l) const;
    List<Path *> paths(const List<Path *> &from);
    List<Lifetime> all(const List<Lifetime> &from);
    List<LifetimeParameter> parameters(const List<LifetimeParameter> &from);
    List<Predicate> predicates(const List<Predicate> &from);

  private:
    TypeSyntax *replaced(const Path &p) const;
    PathSegment segment(const PathSegment &s);
    Expression *length(Expression *e);
    List<TypeSyntax *> all(const List<TypeSyntax *> &from);

    Unit &unit;
    Function &into;
};

Lifetime SignatureCopy::lifetime(const Lifetime &l) const
{
    for (const ReplacedLifetime &r : lifetimes)
        if (l.name && r.name == l.name)
            return r.by;
    return l;
}

List<Lifetime> SignatureCopy::all(const List<Lifetime> &from)
{
    OwnedArray<Lifetime> made;
    for (const Lifetime &l : from)
        made.push_back(lifetime(l));
    return unit.pool.list(made);
}

List<TypeSyntax *> SignatureCopy::all(const List<TypeSyntax *> &from)
{
    OwnedArray<TypeSyntax *> made;
    for (const TypeSyntax *t : from)
        made.push_back(type(t));
    return unit.pool.list(made);
}

List<Path *> SignatureCopy::paths(const List<Path *> &from)
{
    OwnedArray<Path *> made;
    for (const Path *p : from)
        made.push_back(path(p));
    return unit.pool.list(made);
}

List<LifetimeParameter>
SignatureCopy::parameters(const List<LifetimeParameter> &from)
{
    OwnedArray<LifetimeParameter> made;
    for (const LifetimeParameter &p : from) {
        LifetimeParameter own = p;
        own.name = lifetime({.name = p.name, .at = p.at}).name;
        own.bounds = all(p.bounds);
        made.push_back(own);
    }
    return unit.pool.list(made);
}

List<Predicate> SignatureCopy::predicates(const List<Predicate> &from)
{
    OwnedArray<Predicate> made;
    for (const Predicate &p : from) {
        Predicate own = p;
        own.type = type(p.type);
        own.bounds = paths(p.bounds);
        own.binder = parameters(p.binder);
        own.outlives = all(p.outlives);
        made.push_back(own);
    }
    return unit.pool.list(made);
}

/* what the generic or Self that p begins with is now, or null */
TypeSyntax *SignatureCopy::replaced(const Path &p) const
{
    if (p.of || p.is_global || p.segments.empty())
        return nullptr;
    const Name first = p.segments[0].name;
    if (unit.is_named(first, "Self"))
        return self;
    for (const ReplacedType &r : types)
        if (r.name == first)
            return r.by;
    return nullptr;
}

/* an array's length, or a constant argument: N, or { N } */
Expression *SignatureCopy::length(Expression *e)
{
    if (!e)
        return nullptr;
    if (e->kind == Expression::Kind::Block && e->block &&
        e->block->statements.empty() && e->block->tail)
        return length(e->block->tail);
    if (e->kind != Expression::Kind::Path)
        return e;
    const TypeSyntax *by = replaced(*e->path);
    if (by && by->kind == TypeSyntax::Kind::Constant &&
        e->path->segments.count == 1)
        return by->length;
    auto *made = unit.pool.make<Expression>();
    made->kind = Expression::Kind::Path;
    made->at = e->at;
    made->path = path(e->path);
    return made;
}

PathSegment SignatureCopy::segment(const PathSegment &s)
{
    PathSegment made = s;
    made.lifetimes = all(s.lifetimes);
    made.arguments = all(s.arguments);
    OwnedArray<TypeBinding> bindings;
    for (const TypeBinding &b : s.bindings) {
        TypeBinding own = b;
        own.arguments = all(b.arguments);
        own.lifetimes = all(b.lifetimes);
        own.type = type(b.type);
        bindings.push_back(own);
    }
    made.bindings = unit.pool.list(bindings);
    return made;
}

Path *SignatureCopy::path(const Path *p)
{
    if (!p)
        return nullptr;
    auto *made = unit.pool.make<Path>();
    *made = *p;
    made->of = type(p->of);
    made->as_trait = path(p->as_trait);
    made->binder = parameters(p->binder);
    OwnedArray<PathSegment> segments;
    TypeSyntax *first = replaced(*p);
    uint32_t from = 0;
    if (first && first->kind == TypeSyntax::Kind::Path && !first->path->of) {
        made->scope = first->path->scope;
        made->is_global = first->path->is_global;
        for (const PathSegment &s : first->path->segments)
            segments.push_back(s);
        from = 1;
    } else if (first) {
        made->of = first;
        from = 1;
    }
    for (uint32_t i = from; i < p->segments.count; i++)
        segments.push_back(segment(p->segments[i]));
    made->segments = unit.pool.list(segments);
    return made;
}

TypeSyntax *SignatureCopy::type(const TypeSyntax *t)
{
    if (!t)
        return nullptr;
    if (t->kind == TypeSyntax::Kind::Path && t->path->segments.count == 1)
        if (TypeSyntax *by = replaced(*t->path))
            return by;
    auto *made = unit.pool.make<TypeSyntax>();
    *made = *t;
    made->lifetime = lifetime(t->lifetime);
    made->binder = parameters(t->binder);
    made->outlives = all(t->outlives);
    made->captures = all(t->captures);
    made->path = path(t->path);
    made->element = type(t->element);
    made->length = length(t->length);
    made->elements = all(t->elements);
    made->bounds = paths(t->bounds);
    made->implied = predicates(t->implied);
    if (t->kind == TypeSyntax::Kind::Opaque) {
        made->function = &into;
        into.opaques[t->number] = made;
    }
    return made;
}

/* ---- the function called ---- */

class Delegator
{
  public:
    explicit Delegator(Unit &crate_unit) : unit(crate_unit)
    {
    }
    void find(Function &f);
    void refuse_cycle(Function &f);
    void make(Function &f);

  private:
    Function *named(const Trait &t, const PathSegment &s);
    void refuse(const Function &f);

    Unit &unit;
};

Function *Delegator::named(const Trait &t, const PathSegment &s)
{
    for (Function *f : t.functions)
        if (f->name == s.name)
            return f;
    const char *what = nullptr;
    for (const Constant *c : t.constants)
        if (c->name == s.name)
            what = "constant";
    for (const Alias *a : t.types)
        if (a->name == s.name)
            what = "type";
    if (what)
        unit.error(s.at, "E0423",
                   "expected function, found associated %s `%.*s::%.*s`", what,
                   unit.length_of(t.name), unit.text_of(t.name),
                   unit.length_of(s.name), unit.text_of(s.name));
    return nullptr;
}

/* f's path names no function */
void Delegator::refuse(const Function &f)
{
    const Path &path = *f.delegation->path;
    const PathSegment &s = path.last();
    const Trait *t = f.delegation->trait;
    if (t && path.of) {
        unit.error(s.at, "E0576",
                   "cannot find method or associated constant `%.*s` in trait "
                   "`%.*s`",
                   unit.length_of(s.name), unit.text_of(s.name),
                   unit.length_of(t->name), unit.text_of(t->name));
        return;
    }
    if (path.of) {
        unit.error(s.at, nullptr, "failed to resolve delegation callee");
        return;
    }
    const Resolved r =
        unit.resolve(path, path.segments.count, Namespace::Type, false);
    if (r.found && r.next == path.segments.count && !t) {
        const char *what = "module";
        if (r.found->adt)
            what = "struct";
        else if (r.found->trait)
            what = "trait";
        else if (r.found->alias)
            what = "type alias";
        unit.error(path.at, "E0423", "expected function, found %s `%.*s`", what,
                   unit.length_of(s.name), unit.text_of(s.name));
        return;
    }
    if (path.segments.count == 1) {
        unit.error(s.at, "E0425", "cannot find function `%.*s` in this scope",
                   unit.length_of(s.name), unit.text_of(s.name));
        return;
    }
    const uint32_t before = unit.errors;
    const PathSegment &in = path.segments[path.segments.count - 2];
    const Resolved outer =
        unit.resolve(path, path.segments.count - 1, Namespace::Type, true);
    if (!outer.found && !outer.in && unit.errors == before) {
        const PathSegment &missing = path.segments[outer.next];
        unit.error(missing.at, "E0433",
                   "cannot find module or crate `%.*s` in this scope",
                   unit.length_of(missing.name), unit.text_of(missing.name));
    }
    const char *kind = "";
    if (t)
        kind = "trait ";
    else if (r.in && r.next + 1 == path.segments.count)
        kind = "module ";
    if (unit.errors == before)
        unit.error(s.at, "E0425", "cannot find function `%.*s` in %s`%.*s`",
                   unit.length_of(s.name), unit.text_of(s.name), kind,
                   unit.length_of(in.name), unit.text_of(in.name));
}

void Delegator::find(Function &f)
{
    Delegation &d = *f.delegation;
    const uint32_t before = unit.errors;
    const uint32_t count = d.path->segments.count;
    if (d.path->of) {
        if (d.path->as_trait)
            d.trait = unit.trait_of_path(*d.path->as_trait);
        if (d.trait && count == 1)
            d.callee = named(*d.trait, d.path->segments[0]);
        else if (d.path->as_trait && !d.trait)
            unit.refuse_trait(*d.path->as_trait, f.generics);
    } else {
        const Resolved r =
            unit.resolve(*d.path, count, Namespace::Value, false);
        if (r.found && r.next == count) {
            d.callee = r.found->function;
            if (d.callee)
                unit.resolve(*d.path, count, Namespace::Value, true);
        }
        if (!d.callee && count > 1) {
            const Resolved outer =
                unit.resolve(*d.path, count - 1, Namespace::Type, false);
            if (outer.found && outer.next == count - 1)
                d.trait = outer.found->trait;
            if (d.trait)
                d.callee = named(*d.trait, d.path->last());
        }
    }
    if (!d.callee && unit.errors == before)
        refuse(f);
    if (d.callee && d.callee->is_variadic)
        unit.error(d.path->last().at, nullptr,
                   "delegation to C-variadic functions is not allowed");
}

/* the functions that f calls through others, without end */
void Delegator::refuse_cycle(Function &f)
{
    const Function *at = f.delegation->callee;
    if (at == &f) {
        unit.error(f.delegation->path->last().at, nullptr,
                   "failed to resolve delegation callee");
        f.delegation->is_wrong = true;
        return;
    }
    size_t left = unit.delegated.size();
    while (at && at->delegation && left--)
        at = at->delegation->callee;
    if (at && at->delegation) {
        unit.error(f.delegation->path->last().at, nullptr,
                   "encountered a cycle during delegation signature "
                   "resolution");
        f.delegation->is_wrong = true;
    }
}

/* ---- the signature ---- */

template <class T> static void add_all(OwnedArray<T> &out, const List<T> &from)
{
    for (const T &one : from)
        out.push_back(one);
}

/* what one function gets of another's */
class Signature
{
  public:
    Signature(Unit &crate_unit, Function &made)
        : unit(crate_unit), f(made), d(*made.delegation), copy(unit, made)
    {
    }
    void make();
    void make_wrong();

  private:
    void find_around();
    bool is_taken(Name name) const;
    Name fresh(Name name);
    TypeSyntax *type_named(Name name) const;
    void lift(const Generics &of, const PathSegment *given, bool is_early);
    void give(const Generics &of, const PathSegment &given);
    void copy_bounds();
    void bound_self();
    PathSegment filled(const PathSegment &s, const Generics &of) const;
    Path *callee_path(bool passes_trait) const;
    void parameters(const Function &like);
    void body();
    void body_without_call();
    const Function *of_trait();
    void take_from_trait(const Function &like);
    void refuse_missing(const PathSegment &s, const Generics &of,
                        const char *what);

    /* a parameter of another that is one of f too */
    struct Lifted {
        const Generic *from = nullptr;
        Name name;
    };
    struct LiftedLifetime {
        const LifetimeParameter *from = nullptr;
        Name name;
        bool is_early = false;
    };

    Unit &unit;
    Function &f;
    Delegation &d;
    SignatureCopy copy;
    const Generics *around = nullptr;
    OwnedArray<Lifted> lifted;
    OwnedArray<LiftedLifetime> lifted_lifetimes;
    OwnedArray<Generic> generics;
    OwnedArray<LifetimeParameter> orders;
    OwnedArray<Predicate> predicates;
    Name self; /* the parameter that is the called trait's Self */
};

void Signature::find_around()
{
    if (f.impl)
        around = &f.impl->generics;
    else if (f.trait)
        around = &f.trait->generics;
}

bool Signature::is_taken(Name name) const
{
    if (around) {
        for (const Generic &g : *around)
            if (g.name == name)
                return true;
        for (const LifetimeParameter &p : around->lifetimes)
            if (p.name == name)
                return true;
    }
    for (const Lifted &l : lifted)
        if (l.name == name)
            return true;
    for (const LiftedLifetime &l : lifted_lifetimes)
        if (l.name == name)
            return true;
    return self && self == name;
}

Name Signature::fresh(Name name)
{
    Name made = name;
    for (uint32_t i = 1; is_taken(made); i++) {
        std::array<char, 16> number{};
        const int length = snprintf(number.data(), number.size(), "%u", i);
        made = unit.intern(unit.pool.text(
            unit.text_of(name), static_cast<size_t>(unit.length_of(name)),
            number.data(), static_cast<size_t>(length), ""));
    }
    return made;
}

TypeSyntax *Signature::type_named(Name name) const
{
    auto *t = unit.pool.make<TypeSyntax>();
    t->kind = TypeSyntax::Kind::Path;
    t->at = d.at;
    t->path = unit.pool.make<Path>();
    t->path->at = d.at;
    t->path->scope = f.module;
    const PathSegment s{.name = name, .at = d.at};
    t->path->segments = unit.pool.list(&s, 1);
    return t;
}

/* the parameters of `of` that `given` has nothing for are f's as well */
void Signature::lift(const Generics &of, const PathSegment *given,
                     bool is_early)
{
    uint32_t at = 0;
    if (given && !given->lifetimes.empty()) {
        for (const LifetimeParameter &p : of.lifetimes)
            if (at < given->lifetimes.count)
                copy.lifetimes.push_back(
                    {.name = p.name, .by = given->lifetimes[at++]});
    } else {
        for (const LifetimeParameter &p : of.lifetimes) {
            const Name name = fresh(p.name);
            lifted_lifetimes.push_back(
                {.from = &p, .name = name, .is_early = is_early});
            copy.lifetimes.push_back(
                {.name = p.name, .by = {.name = name, .at = d.at}});
        }
    }
    at = 0;
    for (const Generic &g : of) {
        TypeSyntax *by = nullptr;
        if (given && given->has_arguments && !g.is_implicit) {
            if (at < given->arguments.count)
                by = given->arguments[at++];
            if (!by || by->kind == TypeSyntax::Kind::Inferred) {
                unit.error(given->at, "E0121",
                           "the placeholder `_` is not allowed within types on "
                           "item signatures for functions");
                by = nullptr;
            }
        }
        if (!by) {
            const Name name = fresh(g.name);
            lifted.push_back({.from = &g, .name = name});
            by = type_named(name);
        }
        copy.types.push_back({.name = g.name, .by = by});
    }
}

/* the trait of an impl, whose arguments are all given */
void Signature::give(const Generics &of, const PathSegment &given)
{
    uint32_t at = 0;
    for (const LifetimeParameter &p : of.lifetimes) {
        Lifetime by{.at = d.at};
        if (at < given.lifetimes.count)
            by = given.lifetimes[at++];
        copy.lifetimes.push_back({.name = p.name, .by = by});
    }
    at = 0;
    for (const Generic &g : of) {
        TypeSyntax *by = nullptr;
        if (at < given.arguments.count)
            by = given.arguments[at++];
        else
            by = copy.type(g.standard);
        if (!by)
            continue;
        copy.types.push_back({.name = g.name, .by = by});
    }
}

/* the bounds of what was lifted, once all of it has its name */
void Signature::copy_bounds()
{
    OwnedArray<LifetimeParameter> lifetimes;
    for (const LiftedLifetime &l : lifted_lifetimes) {
        LifetimeParameter made = *l.from;
        made.name = l.name;
        OwnedArray<Lifetime> bounds;
        for (const Lifetime &b : l.from->bounds)
            bounds.push_back(copy.lifetime(b));
        /* (a trait's is given in turbofish as a function's 'a: 'a is) */
        if (l.is_early)
            bounds.push_back({.name = l.name, .at = d.at});
        made.bounds = unit.pool.list(bounds);
        lifetimes.push_back(made);
    }
    for (const bool is_implicit : {false, true})
        for (const Lifted &l : lifted) {
            if (l.from->is_implicit != is_implicit)
                continue;
            Generic made = *l.from;
            made.name = l.name;
            made.bounds = copy.paths(l.from->bounds);
            made.outlives = copy.all(l.from->outlives);
            made.standard = nullptr;
            made.unstable = {};
            made.constant = copy.type(l.from->constant);
            generics.push_back(made);
        }
    static_cast<List<Generic> &>(f.generics) = unit.pool.list(generics);
    f.generics.lifetimes = unit.pool.list(lifetimes);
}

/* This: Trait<A, B>, where `reuse Trait::f` does not say of which type */
void Signature::bound_self()
{
    self = fresh(unit.intern("This"));
    copy.self = type_named(self);
    Generic made{.name = self, .at = d.at};
    made.may_be_unsized = true;
    generics.push_back(made);
}

/* s with what it was not given: f's own */
PathSegment Signature::filled(const PathSegment &s, const Generics &of) const
{
    PathSegment made = s;
    if (s.has_arguments)
        return made;
    OwnedArray<TypeSyntax *> arguments;
    for (const Generic &g : of) {
        if (g.is_implicit)
            continue;
        for (const Lifted &l : lifted)
            if (l.from == &g)
                arguments.push_back(type_named(l.name));
    }
    made.arguments = unit.pool.list(arguments);
    made.has_arguments = !arguments.empty();
    return made;
}

/* the path that is called.  passes_trait: with the trait's arguments */
Path *Signature::callee_path(bool passes_trait) const
{
    auto *p = unit.pool.make<Path>();
    *p = *d.path;
    p->is_made = false;
    OwnedArray<PathSegment> segments;
    for (const PathSegment &s : d.path->segments)
        segments.push_back(s);
    PathSegment &last = segments.back();
    last = filled(last, d.callee->generics);
    if (f.impl && f.impl->trait && !last.has_arguments) {
        /* (the parameters are those of the impl's own trait) */
        OwnedArray<TypeSyntax *> arguments;
        uint32_t wanted = 0;
        for (const Generic &g : d.callee->generics)
            if (!g.is_implicit)
                wanted++;
        for (const Generic &g : f.generics)
            if (!g.is_implicit)
                arguments.push_back(type_named(g.name));
        if (wanted && !arguments.empty()) {
            last.arguments = unit.pool.list(arguments);
            last.has_arguments = true;
        }
    }
    if (d.trait && passes_trait && d.path->of) {
        auto *as = unit.pool.make<Path>();
        *as = *d.path->as_trait;
        OwnedArray<PathSegment> of_trait;
        for (const PathSegment &s : as->segments)
            of_trait.push_back(s);
        of_trait.back() = filled(of_trait.back(), d.trait->generics);
        as->segments = unit.pool.list(of_trait);
        p->as_trait = as;
    } else if (d.trait && passes_trait) {
        PathSegment &of_trait = segments[segments.size() - 2];
        of_trait = filled(of_trait, d.trait->generics);
    }
    p->segments = unit.pool.list(segments);
    return p;
}

void Signature::parameters(const Function &like)
{
    OwnedArray<TypeSyntax *> opaques;
    opaques.resize(like.opaques.count);
    f.opaques = unit.pool.list(opaques);
    OwnedArray<Parameter> made;
    for (const Parameter &p : like.parameters) {
        std::array<char, 24> name{};
        /* (no name that the block can say) */
        const int length =
            snprintf(name.data(), name.size(), "argument %u", made.size());
        Parameter own;
        own.type = copy.type(p.type);
        own.pattern = unit.pool.make<Pattern>();
        own.pattern->kind = Pattern::Kind::Binding;
        own.pattern->at = own.pattern->name_at = d.at;
        own.pattern->name = unit.intern(unit.pool.text(
            name.data(), static_cast<size_t>(length), "", 0, ""));
        if (made.empty() && (d.block || like.has_self))
            own.pattern->name = unit.intern("self");
        made.push_back(own);
    }
    f.parameters = unit.pool.list(made);
    f.result = copy.type(like.result);
    /* (of a function that is no trait's it is what a left out lifetime is) */
    f.has_self =
        like.has_self && (like.trait || like.impl || (!f.impl && !f.trait));
    f.is_unsafe = like.is_unsafe;
    f.was_safe = like.was_safe;
    f.is_c = like.is_c;
    f.is_unwinding = like.is_unwinding;
    if (!f.impl && !f.trait)
        f.is_constant = like.is_constant && !like.trait;
    else if (!like.trait)
        f.is_constant = f.is_constant || like.is_constant;
}

void Signature::body()
{
    OwnedArray<Expression *> arguments;
    for (const Parameter &p : f.parameters) {
        auto *e = unit.pool.make<Expression>();
        e->kind = Expression::Kind::Path;
        e->at = d.at;
        e->path = type_named(p.pattern->name)->path;
        arguments.push_back(e);
    }
    if (d.block) {
        Expression *e = d.block->tail;
        if (!e || !d.block->statements.empty()) {
            e = unit.pool.make<Expression>();
            e->kind = Expression::Kind::Block;
            e->at = d.block->at;
            e->block = d.block;
        }
        if (arguments.empty())
            arguments.push_back(e);
        else
            arguments[0] = e;
    }
    auto *call = unit.pool.make<Expression>();
    call->at = d.path->last().at;
    Path *path = callee_path(!f.impl || !f.impl->trait);
    if (d.callee->trait && d.callee->has_self && !arguments.empty()) {
        /* (its first argument is borrowed as a method's receiver is) */
        call->kind = Expression::Kind::MethodCall;
        call->path = path;
        auto *method = unit.pool.make<PathSegment>();
        *method = path->last();
        call->method = method;
        call->name = method->name;
        call->name_at = method->at;
        call->left = arguments[0];
        OwnedArray<Expression *> rest;
        for (uint32_t i = 1; i < arguments.size(); i++)
            rest.push_back(arguments[i]);
        call->items = unit.pool.list(rest);
    } else {
        call->kind = Expression::Kind::Call;
        call->left = unit.pool.make<Expression>();
        call->left->kind = Expression::Kind::Path;
        call->left->at = d.path->at;
        call->left->path = path;
        call->items = unit.pool.list(arguments);
    }
    f.body = unit.pool.make<Block>();
    f.body->at = d.at;
    f.body->scope = f.module;
    f.body->tail = call;
}

/* the function of the trait that f is an impl's of, or null */
const Function *Signature::of_trait()
{
    if (!f.impl || !f.impl->trait_path)
        return nullptr;
    f.impl->trait = unit.trait_of_path(*f.impl->trait_path);
    if (f.impl->trait)
        for (const Function *wanted : f.impl->trait->functions)
            if (wanted->name == f.name)
                return wanted;
    return nullptr;
}

/* reference.items.impl.trait: the signature is the trait's */
void Signature::take_from_trait(const Function &like)
{
    give(like.trait->generics, f.impl->trait_path->last());
    lift(like.generics, nullptr, false);
    copy_bounds();
    add_all(orders, copy.parameters(like.generics.orders));
    add_all(predicates, copy.predicates(like.generics.predicates));
}

/* foo::<i32>, where foo has early lifetimes too: those are not inferred */
void Signature::refuse_missing(const PathSegment &s, const Generics &of,
                               const char *what)
{
    if (s.arguments.empty() || !s.lifetimes.empty())
        return;
    uint32_t count = 0;
    for (const LifetimeParameter &p : of.lifetimes)
        if (!p.bounds.empty() || (d.trait && &of == &d.trait->generics))
            count++;
    const char *plural = "s";
    if (count == 1)
        plural = "";
    if (count)
        unit.error(s.at, "E0107",
                   "%s takes %u lifetime argument%s but 0 lifetime arguments "
                   "were supplied",
                   what, count, plural);
}

/* an error was reported: a function that nothing more is said about */
void Signature::make_wrong()
{
    find_around();
    if (d.callee && d.block && d.is_wrong)
        unit.error(d.path->last().at, "E0061",
                   "this function takes 0 arguments but 1 argument was "
                   "supplied");
    else if (d.trait && !d.path->of && d.callee && d.is_wrong)
        unit.error(d.path->last().at, "E0283", "type annotations needed");
    if (const Function *like = of_trait()) {
        take_from_trait(*like);
        f.generics.orders = unit.pool.list(orders);
        f.generics.predicates = unit.pool.list(predicates);
        parameters(*like);
    } else {
        f.result = unit.pool.make<TypeSyntax>();
        f.result->kind = TypeSyntax::Kind::Never;
        f.result->at = d.at;
    }
    body_without_call();
}

/* loop { } */
void Signature::body_without_call()
{
    f.body = unit.pool.make<Block>();
    f.body->at = d.at;
    f.body->scope = f.module;
    auto *loop = unit.pool.make<Expression>();
    loop->kind = Expression::Kind::Loop;
    loop->at = d.at;
    loop->block = unit.pool.make<Block>();
    *loop->block = *f.body;
    f.body->tail = loop;
}

void Signature::make()
{
    find_around();
    const Function &callee = *d.callee;
    const Function *like = of_trait();
    if (like) {
        take_from_trait(*like);
    } else {
        like = &callee;
        const PathSegment *trait_segment = nullptr;
        if (d.trait && d.path->of)
            trait_segment = &d.path->as_trait->last();
        else if (d.trait)
            trait_segment = &d.path->segments[d.path->segments.count - 2];
        if (d.trait && !f.impl && !f.trait) {
            if (d.path->of)
                copy.self = d.path->of;
            else if (callee.has_self)
                bound_self();
            else
                unit.error(d.path->last().at, nullptr,
                           "delegation self type is not specified");
            if (!copy.self) {
                unit.error(d.path->last().at, "E0283",
                           "type annotations needed");
                make_wrong();
                return;
            }
        }
        if (trait_segment)
            refuse_missing(*trait_segment, d.trait->generics, "trait");
        const char *what = "function";
        if (callee.trait)
            what = "method";
        refuse_missing(d.path->last(), callee.generics, what);
        if (d.trait)
            lift(d.trait->generics, trait_segment, true);
        lift(callee.generics, &d.path->last(), false);
        copy_bounds();
        if (d.trait) {
            add_all(orders, copy.parameters(d.trait->generics.orders));
            add_all(predicates, copy.predicates(d.trait->generics.predicates));
        }
        add_all(orders, copy.parameters(callee.generics.orders));
        add_all(predicates, copy.predicates(callee.generics.predicates));
        if (self) {
            /* This: the trait, with its arguments */
            auto *bound = unit.pool.make<Path>();
            *bound = *d.path;
            OwnedArray<PathSegment> segments;
            for (uint32_t i = 0; i + 1 < d.path->segments.count; i++)
                segments.push_back(d.path->segments[i]);
            segments.back() = filled(segments.back(), d.trait->generics);
            if (segments.back().lifetimes.empty()) {
                OwnedArray<Lifetime> own;
                for (const LiftedLifetime &l : lifted_lifetimes)
                    if (l.is_early)
                        own.push_back({.name = l.name, .at = d.at});
                segments.back().lifetimes = unit.pool.list(own);
            }
            bound->segments = unit.pool.list(segments);
            Predicate p{.type = type_named(self)};
            p.bounds = unit.pool.list(&bound, 1);
            predicates.push_back(p);
        }
    }
    f.generics.orders = unit.pool.list(orders);
    f.generics.predicates = unit.pool.list(predicates);
    parameters(*like);
    if (f.parameters.empty() && d.block && f.is_unsafe == callee.is_unsafe &&
        callee.parameters.empty()) {
        unit.error(d.path->last().at, "E0061",
                   "this function takes 0 arguments but 1 argument was "
                   "supplied");
        body_without_call();
        return;
    }
    body();
}

void Delegator::make(Function &f)
{
    Delegation &d = *f.delegation;
    if (d.is_made)
        return;
    d.is_made = true;
    if (d.callee && d.callee->delegation)
        make(*d.callee);
    if (f.impl && f.impl->trait_path) {
        const Trait *t = unit.trait_of_path(*f.impl->trait_path);
        if (t)
            for (Function *wanted : t->functions)
                if (wanted->name == f.name && wanted->delegation)
                    make(*wanted);
    }
    if (d.callee && d.callee->delegation && d.callee->delegation->is_wrong)
        d.is_wrong = true;
    Signature made(unit, f);
    if (d.callee && !d.is_wrong)
        made.make();
    else
        made.make_wrong();
}

} // namespace

void resolve_delegations(Unit &unit)
{
    Delegator delegator(unit);
    for (Function *f : unit.delegated)
        delegator.find(*f);
    for (Function *f : unit.delegated)
        delegator.refuse_cycle(*f);
    for (Function *f : unit.delegated)
        delegator.make(*f);
}

} // namespace rust

} // extern "C++"
