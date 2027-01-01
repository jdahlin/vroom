/*
 * dead-code.cpp: the lint dead_code: items, fields and variants that nothing
 * uses.  From what is used for certain (`main`, what other crates may name,
 * what has a symbol of its own, what may be dead) it follows what the bodies
 * and signatures name.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

/* what of one item, or of the item itself, is not used */
struct Dead {
    Name name;
    Location at;
    const char *what; /* "function" */
    LintLevel level = LintLevel::Deny;
};

class DeadCode
{
  public:
    explicit DeadCode(Program &of) : program(of), unit(of.unit)
    {
    }
    void run();

  private:
    /* the library's, or another crate's: nothing is said of it, and it names
       nothing of this one */
    bool is_others(const Module &m) const
    {
        return !m.is_compiled(unit.root);
    }
    bool may_be_dead(Location at) const
    {
        return unit.level_of(Lint::DeadCode, at) <= LintLevel::Expect;
    }
    /* that it is used; what it names then is, too */
    void use(Function &f);
    void use(Adt &a);
    void use(Constant &c);
    void use(Trait &t);
    void use(Alias &a);
    static void use(FieldSyntax &f)
    {
        f.is_live = true;
    }
    void use_fields(Adt &a, bool only_public);
    void construct(Variant &v);
    void use_callee(const Type *callee);
    void use_definitions(const Definitions &d, Namespace n);

    /* other crates may name it */
    void expose(Module &m);
    void expose(Adt &a);
    void expose(const Definitions &d);

    void seed();
    void seed(Function &f);
    void walk();
    void walk_impls();
    bool is_dead_impl(const Impl &i) const;
    void use_member(Impl &i, Function &f);

    void path(const Path &p, Namespace n);
    void use_alias(const Path &p);
    void use_bound(const Trait &t, const PathSegment &s);
    void segments(const Path &p);
    void type(const TypeSyntax *t);
    void bounds(const List<Path *> &all);
    void generics(const Generics &g);
    void signature(const Function &f);
    void function(const Function &f);
    void adt(Adt &a);
    void block(const Block *b);
    void expression(const Expression *e);
    void parts(const Expression *e);
    void arm(const Arm &a);
    void pattern(const Pattern *p);
    void field(const Expression &e);
    static Adt *adt_behind(const Type *t);

    void report(OwnedArray<Dead> &all, const char *kind, const char *verb);
    void report_together(const OwnedArray<Dead> &dead, const char *kind,
                         const char *verb);
    void add(OwnedArray<Dead> &dead, Name name, Location at,
             const char *what) const;
    bool has_no_size(const Adt &a, const Variant &v, uint32_t i);
    void report_fields(const Adt &a, const Variant &v);
    void report_adt(const Adt &a);
    void report_items();

    Program &program;
    Unit &unit;
    OwnedArray<Function *> functions;
    OwnedArray<Adt *> adts;
    OwnedArray<Constant *> constants;
    OwnedArray<Trait *> traits;
    OwnedArray<Alias *> aliases;
    OwnedArray<const Module *> exposed;
    /* the variants that the arms around have a pattern of: only what was made
       somewhere else comes there */
    OwnedArray<const Variant *> matched;
    bool is_in_dead = false;  /* what is reported is in a dead function */
    bool is_exposing = false; /* what is walked other crates may name */
};

void DeadCode::use(Function &f)
{
    if (f.is_live || is_others(*f.module))
        return;
    f.is_live = true;
    functions.push_back(&f);
    if (f.trait)
        use(*f.trait);
}

void DeadCode::use(Adt &a)
{
    if (is_exposing && a.visibility.is_public())
        expose(a);
    if (a.is_live || is_others(*a.module))
        return;
    a.is_live = true;
    adts.push_back(&a);
}

void DeadCode::use(Constant &c)
{
    if (c.is_live || is_others(*c.module))
        return;
    c.is_live = true;
    constants.push_back(&c);
}

void DeadCode::use(Trait &t)
{
    if (t.is_live || is_others(*t.module))
        return;
    t.is_live = true;
    traits.push_back(&t);
}

void DeadCode::use(Alias &a)
{
    if (a.is_live || !a.module || is_others(*a.module))
        return;
    a.is_live = true;
    aliases.push_back(&a);
}

void DeadCode::use_fields(Adt &a, bool only_public)
{
    for (Variant &v : a.variants)
        for (FieldSyntax &f : v.fields)
            if (!only_public || a.is_enum || f.visibility.is_public())
                use(f);
}

void DeadCode::construct(Variant &v)
{
    bool is_matched = false;
    for (const Variant *one : matched)
        is_matched = is_matched || one == &v;
    if (v.adt)
        use(*v.adt);
    v.is_live = v.is_live || !is_matched;
}

void DeadCode::use_callee(const Type *callee)
{
    if (!callee || !callee->is(Type::Kind::Definition))
        return;
    Function &f = *callee->function;
    if (f.constant)
        use(*f.constant);
    use(f);
    /* (the trait's, of which this is an impl's) */
    if (f.impl && f.impl->trait)
        for (Function *of : f.impl->trait->functions)
            if (of->name == f.name)
                use(*of);
}

void DeadCode::use_definitions(const Definitions &d, Namespace n)
{
    if (n == Namespace::Value) {
        if (d.function)
            use(*d.function);
        if (d.constant)
            use(*d.constant);
        if (d.variant)
            construct(*d.variant);
        if (d.constructor)
            use(*d.constructor);
        return;
    }
    if (d.adt)
        use(*d.adt);
    if (d.alias)
        use(*d.alias);
    if (d.trait)
        use(*d.trait);
    if (d.struct_variant)
        construct(*d.struct_variant);
}

/* ---- where it starts ---- */

void DeadCode::expose(Adt &a)
{
    if (a.is_exposed || is_others(*a.module))
        return;
    a.is_exposed = true;
    use(a);
    use_fields(a, true);
    for (Variant &v : a.variants)
        v.is_live = true;
}

void DeadCode::expose(const Definitions &d)
{
    const bool outer = is_exposing;
    is_exposing = true;
    if (d.type.visibility.is_public()) {
        if (d.adt)
            expose(*d.adt);
        if (d.alias)
            use(*d.alias);
        if (d.trait)
            use(*d.trait);
        if (d.trait)
            d.trait->is_exposed = true;
        if (d.submodule)
            expose(*d.submodule);
    }
    if (d.value.visibility.is_public()) {
        if (d.function)
            use(*d.function);
        if (d.constant)
            use(*d.constant);
    }
    is_exposing = outer;
}

void DeadCode::expose(Module &m)
{
    if (is_others(m))
        return;
    for (const Module *before : exposed)
        if (before == &m)
            return;
    exposed.push_back(&m);
    for (const Definitions *d = m.first; d; d = d->next_in_module)
        expose(*d);
}

void DeadCode::seed(Function &f)
{
    if (f.link_name || f.placement.is_kept || f.placement.section || f.test ||
        f.implementable || &f == unit.main || may_be_dead(f.at))
        use(f);
}

void DeadCode::seed()
{
    expose(*unit.root);
    const Definitions *main = unit.definitions(unit.root, unit.intern("main"));
    if (main && main->function && !unit.is_library && !unit.main)
        use(*main->function);
    for (Function *f : unit.functions)
        if (!is_others(*f->module) && (f->body || may_be_dead(f->at)))
            seed(*f);
    for (Constant *c : unit.constants)
        if (!is_others(*c->module) &&
            (c->is_block || !c->name || unit.is_named(c->name, "_") ||
             (c->link_name && !c->is_external) || c->placement.is_kept ||
             c->placement.section || c->implementable || may_be_dead(c->at)))
            use(*c);
    for (Adt *a : unit.adts) {
        if (is_others(*a->module))
            continue;
        if (may_be_dead(a->at)) {
            use(*a);
            use_fields(*a, false);
        }
        for (Variant &v : a->variants)
            v.is_live = v.is_live || may_be_dead(v.at);
    }
    for (Trait *t : unit.traits) {
        if (is_others(*t->module))
            continue;
        if (may_be_dead(t->at))
            use(*t);
        for (Function *f : t->functions)
            seed(*f);
        for (Constant *c : t->constants)
            if (may_be_dead(c->at))
                use(*c);
    }
    for (Alias *a : unit.aliases)
        if (a->module && !is_others(*a->module) && may_be_dead(a->at))
            use(*a);
    for (Impl *i : unit.impls) {
        if (is_others(*i->module))
            continue;
        /* (that of a trait that may be dead uses its type) */
        if (i->trait_path &&
            (may_be_dead(i->at) || (i->trait && !is_others(*i->trait->module) &&
                                    may_be_dead(i->trait->at))))
            type(i->self_type);
        if (i->trait_path)
            continue;
        for (Function *f : i->functions)
            seed(*f);
        for (Constant *c : i->constants)
            if (may_be_dead(c->at))
                use(*c);
    }
}

/* ---- what names what ---- */

void DeadCode::segments(const Path &p)
{
    type(p.of);
    if (p.as_trait)
        path(*p.as_trait, Namespace::Type);
    for (const PathSegment &s : p.segments) {
        for (const TypeSyntax *argument : s.arguments)
            type(argument);
        for (const TypeBinding &binding : s.bindings)
            type(binding.type);
    }
}

/* the type that a path to a variant or to an impl's type names */
void DeadCode::use_alias(const Path &p)
{
    if (p.of || p.segments.empty() || !p.scope)
        return;
    for (uint32_t count = 1; count <= p.segments.count; count++) {
        const Resolved r = unit.resolve(p, count, Namespace::Type, false);
        if (r.found && r.next == count && r.found->alias)
            use(*r.found->alias);
    }
}

/* A<N = 1>: the trait's constant N */
void DeadCode::use_bound(const Trait &t, const PathSegment &s)
{
    for (const TypeBinding &binding : s.bindings)
        for (Constant *c : t.constants)
            if (c->name == binding.name)
                use(*c);
}

void DeadCode::path(const Path &p, Namespace n)
{
    segments(p);
    if (p.of || p.segments.empty() || !p.scope)
        return;
    /* (of A::B, A is used too: an enum, or a type whose item B is) */
    for (uint32_t count = 1; count <= p.segments.count; count++) {
        Namespace of = Namespace::Type;
        if (count == p.segments.count)
            of = n;
        const Resolved r = unit.resolve(p, count, of, false);
        if (r.found && r.next == count)
            use_definitions(*r.found, of);
        if (r.found && r.next == count && r.found->adt &&
            count < p.segments.count)
            for (Variant &v : r.found->adt->variants)
                if (r.found->adt->is_enum && v.name == p.segments[count].name)
                    construct(v);
        if (r.found && r.next == count && r.found->trait)
            use_bound(*r.found->trait, p.segments[count - 1]);
    }
}

void DeadCode::bounds(const List<Path *> &all)
{
    for (const Path *p : all)
        path(*p, Namespace::Type);
}

void DeadCode::type(const TypeSyntax *t)
{
    if (!t)
        return;
    if (t->path)
        path(*t->path, Namespace::Type);
    /* (A<N>: N may be a constant) */
    if (t->path && !t->path->of && t->path->segments.count == 1 &&
        t->path->scope)
        if (const Resolved r =
                unit.resolve(*t->path, 1, Namespace::Value, false);
            r.found && r.found->constant)
            use(*r.found->constant);
    type(t->element);
    expression(t->length);
    for (const TypeSyntax *element : t->elements)
        type(element);
    bounds(t->bounds);
    for (const Predicate &p : t->implied) {
        type(p.type);
        bounds(p.bounds);
    }
}

void DeadCode::generics(const Generics &g)
{
    for (const Generic &one : g) {
        bounds(one.bounds);
        type(one.standard);
        type(one.constant);
    }
    for (const Predicate &p : g.predicates) {
        type(p.type);
        bounds(p.bounds);
    }
}

void DeadCode::signature(const Function &f)
{
    generics(f.generics);
    for (const Parameter &p : f.parameters)
        type(p.type);
    type(f.result);
    for (const TypeSyntax *opaque : f.opaques)
        type(opaque);
}

void DeadCode::function(const Function &f)
{
    signature(f);
    const bool outer = is_exposing;
    is_exposing = false;
    for (const Parameter &p : f.parameters)
        pattern(p.pattern);
    for (const Pattern *p : f.taken)
        pattern(p);
    if (f.body)
        block(f.body);
    is_exposing = outer;
}

void DeadCode::adt(Adt &a)
{
    const bool outer = is_exposing;
    is_exposing = a.is_exposed;
    /* (whoever reads a derived impl reads the fields, but for these two) */
    constexpr uint32_t other =
        ~(derive::Debug | derive::Clone | derive::Copy | derive::Eq);
    if (a.representation.is_c || a.representation.is_transparent ||
        a.representation.is_simd || (a.derives & other))
        use_fields(a, false);
    generics(a.generics);
    for (const Variant &v : a.variants) {
        expression(v.discriminant);
        for (const FieldSyntax &f : v.fields)
            type(f.type);
    }
    is_exposing = outer;
}

Adt *DeadCode::adt_behind(const Type *t)
{
    while (t) {
        t = TypeTable::known(const_cast<Type *>(t));
        if (t->is(Type::Kind::Adt))
            return t->adt;
        if (!t->is(Type::Kind::Reference) && !t->is(Type::Kind::Pointer))
            return nullptr;
        t = t->element;
    }
    return nullptr;
}

/* a.b: the field of what a is, which may be behind a Box */
void DeadCode::field(const Expression &e)
{
    const Type *t = nullptr;
    if (e.left)
        t = e.left->type;
    Adt *of = adt_behind(t);
    while (of) {
        for (Variant &v : of->variants)
            for (uint32_t i = 0; i < v.fields.count; i++)
                if (!of->is_enum && ((e.name && v.fields[i].name == e.name) ||
                                     (!e.name && e.field == i))) {
                    use(v.fields[i]);
                    return;
                }
        t = TypeTable::known(const_cast<Type *>(t));
        while (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer))
            t = TypeTable::known(t->element);
        if (t->arguments.empty())
            return;
        t = t->arguments[0];
        of = adt_behind(t);
    }
}

static const Variant *variant_of(const Pattern *p)
{
    while (p && (p->kind == Pattern::Kind::Reference ||
                 p->kind == Pattern::Kind::Binding ||
                 p->kind == Pattern::Kind::Dereferenced))
        p = p->element;
    if (!p || p->constant)
        return nullptr;
    return p->variant;
}

void DeadCode::arm(const Arm &a)
{
    pattern(a.pattern);
    const uint32_t before = matched.size();
    if (const Variant *v = variant_of(a.pattern))
        matched.push_back(v);
    expression(a.guard);
    expression(a.body);
    matched.resize(before);
}

void DeadCode::pattern(const Pattern *p)
{
    if (!p)
        return;
    if (p->path)
        segments(*p->path);
    /* (what is matched came from somewhere, if only from mem::zeroed()) */
    if (p->variant && p->variant->adt)
        use(*p->variant->adt);
    if (p->constant)
        use(*p->constant);
    else if (p->path && !p->variant)
        path(*p->path, Namespace::Value);
    if (p->path && p->variant)
        use_alias(*p->path);
    use_callee(p->callee);
    expression(p->first);
    expression(p->last);
    pattern(p->element);
    for (const Pattern *one : p->alternatives)
        pattern(one);
    for (const FieldPattern &f : p->fields) {
        pattern(f.pattern);
        if (!p->variant || !f.pattern ||
            f.pattern->kind == Pattern::Kind::Wildcard)
            continue;
        const List<FieldSyntax> &fields = p->variant->fields;
        uint32_t at = f.position;
        if (f.from_end)
            at = fields.count - f.from_end;
        for (uint32_t i = 0; i < fields.count; i++)
            if ((f.name && fields[i].name == f.name) || (!f.name && i == at))
                use(fields[i]);
    }
}

void DeadCode::block(const Block *b)
{
    for (const Statement &s : b->statements) {
        pattern(s.pattern);
        type(s.annotation);
        expression(s.value);
        if (s.otherwise)
            block(s.otherwise);
    }
    expression(b->tail);
}

void DeadCode::expression(const Expression *e)
{
    if (!e)
        return;
    if (e->constant)
        use(*e->constant);
    if (e->variant)
        construct(*e->variant);
    use_callee(e->callee);
    for (const Type *helper : e->more().helpers)
        use_callee(helper);
    for (const DereferenceStep &step : e->steps)
        use_callee(step.callee);
    Namespace n = Namespace::Value;
    if (e->kind == Expression::Kind::Struct)
        n = Namespace::Type;
    if (e->path && !e->local)
        path(*e->path, n);
    else if (e->path)
        segments(*e->path);
    if (e->kind == Expression::Kind::Field)
        field(*e);
    if (e->more().offset)
        type(e->more().offset->of);
    /* (another of a union's may be read instead) */
    if (e->kind == Expression::Kind::Struct && e->variant && e->variant->adt &&
        e->variant->adt->is_union && e->variant->fields.count > 1)
        for (const FieldValue &f : e->fields)
            for (FieldSyntax &own : e->variant->fields)
                if (own.name == f.name)
                    use(own);
    parts(e);
}

void DeadCode::parts(const Expression *e)
{
    if (e->method) {
        for (const TypeSyntax *argument : e->method->arguments)
            type(argument);
    }
    type(e->annotation);
    expression(e->left);
    expression(e->right);
    expression(e->third);
    pattern(e->pattern);
    for (const Expression *item : e->items)
        expression(item);
    for (const FieldValue &f : e->fields)
        expression(f.value);
    for (const Parameter &p : e->more().parameters) {
        pattern(p.pattern);
        type(p.type);
    }
    if (e->block)
        block(e->block);
    for (const Arm &a : e->arms)
        arm(a);
}

/* an impl of a type that nothing uses */
bool DeadCode::is_dead_impl(const Impl &i) const
{
    const TypeSyntax *t = i.self_type;
    while (t && t->kind == TypeSyntax::Kind::Reference)
        t = t->element;
    if (!t || !t->path || t->path->of || t->path->segments.empty())
        return false;
    const Resolved r =
        unit.resolve(*t->path, t->path->segments.count, Namespace::Type, false);
    if (!r.found || r.next != t->path->segments.count || !r.found->adt)
        return false;
    return !r.found->adt->is_live && !is_others(*r.found->adt->module);
}

/* an impl's function is as live as the trait's own */
void DeadCode::use_member(Impl &i, Function &f)
{
    if (f.is_live)
        return;
    bool is_live = i.trait && is_others(*i.trait->module);
    if (i.trait)
        for (const Function *of : i.trait->functions)
            is_live = is_live || (of->name == f.name &&
                                  (of->is_live || is_others(*of->module)));
    if (!is_live)
        return;
    f.is_live = true;
    functions.push_back(&f);
}

void DeadCode::walk_impls()
{
    for (Impl *i : unit.impls) {
        if (is_others(*i->module) || is_dead_impl(*i))
            continue;
        if (i->self_type && i->self_type->path)
            use_alias(*i->self_type->path);
        if (!i->trait_path) {
            const TypeSyntax *t = i->self_type;
            const bool names_type = t && t->path && !t->path->of;
            if (!names_type)
                continue;
            const Resolved r = unit.resolve(*t->path, t->path->segments.count,
                                            Namespace::Type, false);
            if (!r.found || !r.found->adt || !r.found->adt->is_exposed)
                continue;
            for (Function *f : i->functions)
                if (f->visibility.is_public())
                    use(*f);
            for (Constant *c : i->constants)
                if (c->visibility.is_public())
                    use(*c);
            continue;
        }
        for (Function *f : i->functions)
            use_member(*i, *f);
        for (Constant *c : i->constants)
            use(*c);
        if (!i->is_walked) {
            i->is_walked = true;
            generics(i->generics);
            for (const Alias *a : i->types)
                type(a->type);
            segments(*i->trait_path);
            if (i->self_type && i->self_type->path)
                segments(*i->self_type->path);
            else
                type(i->self_type);
        }
    }
}

void DeadCode::walk()
{
    for (;;) {
        if (!functions.empty()) {
            const Function *f = functions.back();
            functions.pop_back();
            function(*f);
        } else if (!adts.empty()) {
            Adt *a = adts.back();
            adts.pop_back();
            adt(*a);
        } else if (!constants.empty()) {
            const Constant *c = constants.back();
            constants.pop_back();
            type(c->annotation);
            expression(c->value);
            if (c->function && !c->value)
                function(*c->function);
        } else if (!traits.empty()) {
            const Trait *t = traits.back();
            traits.pop_back();
            generics(t->generics);
            bounds(t->supertraits);
            for (const Alias *a : t->types)
                bounds(a->bounds);
            if (t->is_exposed) {
                for (Function *f : t->functions)
                    use(*f);
                for (Constant *c : t->constants)
                    use(*c);
            }
        } else if (!aliases.empty()) {
            const Alias *a = aliases.back();
            aliases.pop_back();
            generics(a->generics);
            type(a->type);
        } else {
            walk_impls();
            if (functions.empty() && adts.empty() && constants.empty() &&
                traits.empty() && aliases.empty())
                return;
        }
    }
}

/* ---- what is left ---- */

void DeadCode::add(OwnedArray<Dead> &dead, Name name, Location at,
                   const char *what) const
{
    /* (one that says so itself, or whose function is dead) */
    if ((name && *unit.text_of(name) == '_') || is_in_dead)
        return;
    const LintLevel level = unit.level_of(Lint::DeadCode, at);
    if (level >= LintLevel::Deny)
        dead.push_back({.name = name, .at = at, .what = what, .level = level});
}

static bool is_before(const Dead &a, const Dead &b)
{
    return a.at.at < b.at.at;
}

/* those of one item and level together, where the first is */
void DeadCode::report(OwnedArray<Dead> &all, const char *kind, const char *verb)
{
    for (const LintLevel level : {LintLevel::Deny, LintLevel::Forbid}) {
        OwnedArray<Dead> dead;
        for (const Dead &one : all)
            if (one.level == level)
                dead.push_back(one);
        std::sort(dead.begin(), dead.end(), is_before);
        report_together(dead, kind, verb);
    }
    all.clear();
}

void DeadCode::report_together(const OwnedArray<Dead> &dead, const char *kind,
                               const char *verb)
{
    if (dead.empty())
        return;
    const char *what = dead[0].what;
    for (const Dead &one : dead)
        if (one.what != what)
            what = kind;
    constexpr uint32_t most = 6;
    std::array<char, 768> names{};
    size_t length = 0;
    const uint32_t count = dead.size();
    for (uint32_t i = 0; i < count && count <= most; i++) {
        const char *between = "";
        if (i && i + 1 < count)
            between = ", ";
        else if (i && count == 2)
            between = " and ";
        else if (i)
            between = ", and ";
        /* (a tuple's field has a number for a name) */
        const Name name = dead[i].name;
        int written = 0;
        if (length < names.size())
            written = snprintf(names.data() + length, names.size() - length,
                               "%s`%.*s`", between, unit.length_of(name),
                               unit.text_of(name));
        length += static_cast<size_t>(written);
    }
    if (count > most)
        unit.lint(Lint::DeadCode, dead[0].at, "multiple %ss are never %s", what,
                  verb);
    else if (count > 1)
        unit.lint(Lint::DeadCode, dead[0].at, "%ss %s are never %s", what,
                  names.data(), verb);
    else
        unit.lint(Lint::DeadCode, dead[0].at, "%s %s is never %s", what,
                  names.data(), verb);
}

static bool says_nothing(const Unit &unit, const TypeSyntax *t)
{
    return !t || (t->kind == TypeSyntax::Kind::Tuple && t->elements.empty()) ||
           (t->path && !t->path->segments.empty() &&
            unit.is_named(t->path->last().name, "PhantomData"));
}

/* it names a parameter: whether it has a size may be open */
static bool names_generic(const Generics &g, const TypeSyntax *t)
{
    if (!t || t->kind == TypeSyntax::Kind::Reference ||
        t->kind == TypeSyntax::Kind::Pointer)
        return false;
    bool found = names_generic(g, t->element);
    for (const TypeSyntax *element : t->elements)
        found = found || names_generic(g, element);
    if (!t->path)
        return found;
    if (t->path->of)
        return true;
    for (const Generic &one : g)
        found = found || t->path->segments[0].name == one.name;
    for (const PathSegment &s : t->path->segments)
        for (const TypeSyntax *argument : s.arguments)
            found = found || names_generic(g, argument);
    return found;
}

bool DeadCode::has_no_size(const Adt &a, const Variant &v, uint32_t i)
{
    if (!a.generics.empty())
        return names_generic(a.generics, v.fields[i].type);
    Type *t = program.types.adt(const_cast<Adt *>(&a), {});
    return !program.unsized_tail(program.placed_type(t, v, i)) &&
           !program.layout_of(program.placed_type(t, v, i)).size;
}

void DeadCode::report_fields(const Adt &a, const Variant &v)
{
    OwnedArray<Dead> dead;
    for (uint32_t i = 0; i < v.fields.count; i++) {
        const FieldSyntax &f = v.fields[i];
        if (f.is_live)
            continue;
        Name name = f.name;
        if (v.shape == Variant::Shape::Tuple) {
            if (says_nothing(unit, f.type) || has_no_size(a, v, i))
                continue;
            std::array<char, 12> number{};
            snprintf(number.data(), number.size(), "%u", i);
            name = unit.intern(number.data());
        }
        add(dead, name, f.at, "field");
    }
    report(dead, "field", "read");
}

void DeadCode::report_adt(const Adt &a)
{
    OwnedArray<Dead> dead;
    const char *what = "struct", *verb = "constructed";
    if (a.is_enum)
        what = "enum";
    else if (a.is_union)
        what = "union";
    if (a.is_enum || a.is_union)
        verb = "used";
    if (!a.is_live) {
        add(dead, a.name, a.at, what);
        report(dead, what, verb);
        return;
    }
    for (const Variant &v : a.variants) {
        if (a.is_enum && !v.is_live)
            add(dead, v.name, v.at, "variant");
        else
            report_fields(a, v);
    }
    report(dead, "variant", "constructed");
}

/* in the body of a function that is reported itself */
static bool is_in_dead_function(const Module *m)
{
    for (; m; m = m->parent)
        if (m->function && !m->function->is_live)
            return true;
    return false;
}

void DeadCode::report_items()
{
    OwnedArray<Dead> dead;
    for (const Adt *a : unit.adts)
        if (!is_others(*a->module) && !a->is_external) {
            is_in_dead = is_in_dead_function(a->module);
            report_adt(*a);
        }
    for (const Function *f : unit.functions)
        if (!is_others(*f->module) && !f->is_live && !f->is_alias &&
            !f->constant && !f->impl && !f->trait) {
            is_in_dead = is_in_dead_function(f->module);
            add(dead, f->name, f->at, "function");
            report(dead, "function", "used");
        }
    for (const Constant *c : unit.constants)
        if (!is_others(*c->module) && !c->is_live && !c->function) {
            const char *what = "constant";
            if (c->is_static)
                what = "static";
            is_in_dead = is_in_dead_function(c->module);
            add(dead, c->name, c->at, what);
            report(dead, what, "used");
        }
    for (const Alias *a : unit.aliases)
        if (a->module && !is_others(*a->module) && !a->is_live) {
            is_in_dead = is_in_dead_function(a->module);
            add(dead, a->name, a->at, "type alias");
            report(dead, "type alias", "used");
        }
    for (const Trait *t : unit.traits) {
        if (is_others(*t->module))
            continue;
        is_in_dead = is_in_dead_function(t->module);
        if (!t->is_live) {
            add(dead, t->name, t->at, "trait");
            report(dead, "trait", "used");
            continue;
        }
        for (const Constant *c : t->constants)
            if (!c->is_live)
                add(dead, c->name, c->at, "associated constant");
        for (const Function *f : t->functions) {
            const char *what = "associated function";
            if (f->has_self)
                what = "method";
            if (!f->is_live)
                add(dead, f->name, f->at, what);
        }
        report(dead, "associated item", "used");
    }
    for (const Impl *i : unit.impls) {
        if (is_others(*i->module) || i->trait_path)
            continue;
        is_in_dead = is_in_dead_function(i->module);
        for (const Constant *c : i->constants)
            if (!c->is_live)
                add(dead, c->name, c->at, "associated constant");
        for (const Function *f : i->functions) {
            const char *what = "associated function";
            if (f->has_self)
                what = "method";
            if (!f->is_live)
                add(dead, f->name, f->at, what);
        }
        report(dead, "associated item", "used");
    }
}

void DeadCode::run()
{
    seed();
    walk();
    report_items();
}

} // namespace

/* some place asks for the lint */
static bool asks_dead_code(const Unit &unit)
{
    bool found = unit.level_of(Lint::DeadCode, {}) >= LintLevel::Deny;
    for (const LintRange &r : unit.lint_ranges)
        found =
            found || ((r.lint == Lint::DeadCode || r.lint == Lint::Warnings) &&
                      r.level >= LintLevel::Deny);
    return found;
}

void check_dead_code(Program &program)
{
    const Unit &unit = program.unit;
    if (!unit.has_levels || unit.errors || unit.has_own_core ||
        !asks_dead_code(unit))
        return;
    DeadCode(program).run();
}

} // namespace rust

} // extern "C++"
