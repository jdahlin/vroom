/*
 * names.cpp: what names mean: each module's definitions, `use`, paths and
 * visibility (reference.names, .items.use, .visibility).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

static constexpr auto primitives = std::to_array<const char *>(
    {"bool", "char", "str", "i8", "i16", "i32", "i64", "i128", "isize", "u8",
     "u16", "u32", "u64", "u128", "usize", "f16", "f32", "f64", "f128"});

bool Unit::is_primitive(Name name) const
{
    bool found = false;
    for (const char *primitive : primitives)
        found = found || is_named(name, primitive);
    return found;
}

/* ---- a module's names ---- */

Definitions *Unit::definitions(const Module *m, Name name) const
{
    if (!name)
        return nullptr;
    auto at = definitions_by_name.find({.module = m, .name = name});
    if (at == definitions_by_name.end())
        return nullptr;
    return at->second;
}

Definitions *Unit::define(Module *m, Name name)
{
    if (Definitions *d = definitions(m, name))
        return d;
    auto *d = pool.make<Definitions>();
    d->name = name;
    d->module = m;
    if (name)
        definitions_by_name.try_emplace({.module = m, .name = name}, d);
    if (m->last)
        m->last->next_in_module = d;
    else
        m->first = d;
    m->last = d;
    return d;
}

static bool is_within(const Module *m, const Module *outer)
{
    while (m && m != outer)
        m = m->parent;
    return m != nullptr;
}

bool sees(const Module *from, Visibility visibility)
{
    return visibility.is_public() || is_within(from, visibility.in);
}

bool is_open_to(const Module &from, const Adt &of, bool is_marked)
{
    return is_marked && !from.in_core && from.root() != of.module->root();
}

/* where both let it be named */
static Visibility narrower(Visibility a, Visibility b)
{
    if (a.is_public())
        return b;
    if (b.is_public() || is_within(a.in, b.in))
        return a;
    return b;
}

/* ---- paths ---- */

/* (reference.names.preludes.no_implicit_prelude) */
static bool has_prelude(const Module *m)
{
    while (m && !m->no_prelude)
        m = m->parent;
    return !m;
}

/* whether the prelude of scope's edition has the name: core's is that of the
   newest one (reference.names.preludes.std) */
static bool is_in_prelude(const Unit &unit, const Module &scope, Name name)
{
    if (scope.in_core || scope.edition >= 2024)
        return true;
    if (unit.is_named(name, "Future") || unit.is_named(name, "IntoFuture"))
        return false;
    return scope.edition >= 2021 ||
           !(unit.is_named(name, "TryFrom") || unit.is_named(name, "TryInto") ||
             unit.is_named(name, "FromIterator"));
}

const Definitions *Unit::look_up(const Module *scope, Name name,
                                 Namespace n) const
{
    for (const Module *m = scope; m; m = m->parent) {
        const Definitions *d = definitions(m, name);
        if (d && d->has(n))
            return d;
        if (!m->is_block)
            break;
    }
    return look_up_outside(scope, name, n);
}

const Definitions *Unit::look_up_outside(const Module *scope, Name name,
                                         Namespace n) const
{
    const Definitions *of_prelude = nullptr;
    if (has_prelude(scope) && is_in_prelude(*this, *scope, name))
        of_prelude = definitions(std_prelude, name);
    for (const Definitions *d : std::to_array<const Definitions *>(
             {crate_named(scope, name), of_prelude}))
        if (d && d->has(n) && sees(scope, d->binding(n).visibility))
            return d;
    return nullptr;
}

/* the name of the crate of the root of */
void Unit::write_crate(const Module &of, OwnedArray<char> &out) const
{
    if (of.in_core) {
        std::string_view name = "core";
        if (&of == alloc)
            name = "alloc";
        else if (&of == standard)
            name = "std";
        for (const char c : name)
            out.push_back(c);
        return;
    }
    Name name = of.crate_name;
    if (!name)
        name = of.name;
    if (name) {
        for (int i = 0; i < length_of(name); i++)
            out.push_back(text_of(name)[i]);
        return;
    }
    const char *path = sources[main_source].path;
    const char *base = path + directory_length(path);
    for (const char *c = base; *c && *c != '.'; c++) {
        const bool is_word = (*c >= 'a' && *c <= 'z') ||
                             (*c >= 'A' && *c <= 'Z') ||
                             (*c >= '0' && *c <= '9');
        if (is_word)
            out.push_back(*c);
        else
            out.push_back('_');
    }
}

const Definitions *Unit::crate_named(const Module *scope, Name name) const
{
    const Module *top = scope;
    while (top->parent)
        top = top->parent;
    if (top->crates)
        if (const Definitions *d = definitions(top->crates, name))
            return d;
    /* (reference.names.preludes.extern.no_std: there, `extern crate` alone
       names it) */
    if (top->has_no_standard && !scope->in_core && is_named(name, "std"))
        return nullptr;
    return extern_named(scope, name);
}

const Definitions *Unit::extern_named(const Module *scope, Name name) const
{
    if (scope->in_core)
        return definitions(library_externs, name);
    const Module *own = scope->root()->externs;
    if (own)
        if (const Definitions *d = definitions(own, name))
            return d;
    const Definitions *d = definitions(externs, name);
    /* (the library's crates are every crate's) */
    if (d && own && d->submodule && !d->submodule->in_core)
        return nullptr;
    return d;
}

void Unit::add(Module *m)
{
    modules.push_back(m);
    Module &around = *m->parent;
    if (around.last_inner)
        around.last_inner->next_inner = m;
    else
        around.first_inner = m;
    around.last_inner = m;
}

void Unit::add(Import *i)
{
    imports.push_back(i);
    Module &of = *i->in;
    if (of.last_import)
        of.last_import->next_in_module = i;
    else
        of.first_import = i;
    of.last_import = i;
}

/* whether a `use` at the crate's root, other than path's own, may still give
   the root the name that path begins with */
static bool is_undecided(const Unit &unit, const Path &path)
{
    const Import *i = path.scope->root()->first_import;
    for (; i; i = i->next_in_module)
        if (i->name == path.segments[0].name && !i->is_resolved &&
            i->path != &path)
            return true;
    return false;
}

/* what segment i of a path names: a module or type, the last in n */
static Namespace namespace_at(uint32_t i, uint32_t segments, Namespace n)
{
    if (i + 1 == segments)
        return n;
    return Namespace::Type;
}

/* the module of the `macro` that wrote the path, or null */
static const Module *written_in(const Unit &unit, const Path &path)
{
    const uint32_t in = unit.site(path.segments[0].at.expansion);
    if (!in || !unit.expansions[in].is_opaque)
        return nullptr;
    return unit.expansions[in].macro->scope;
}

/* Sized, or `trait t: Sized` */
bool Unit::gives_size(const Trait *t, uint32_t depth)
{
    constexpr uint32_t deepest = 20;
    if (!t || depth > deepest)
        return false;
    bool found = false;
    for (const LangItem &item : lang_items)
        found = found || (item.trait == t && is_named(item.name, "sized"));
    for (const Path *super : t->supertraits)
        found = found || gives_size(trait_of_path(*super), depth + 1);
    return found;
}

bool Unit::asks_size(const Generics &of, Name name)
{
    bool found = false;
    for (const Predicate &p : of.predicates) {
        const Path *path = p.type->path;
        if (p.type->kind != TypeSyntax::Kind::Path || path->of ||
            path->segments.count != 1 || path->segments[0].name != name)
            continue;
        for (const Path *bound : p.bounds)
            found = found || gives_size(trait_of_path(*bound), 0);
    }
    return found;
}

/* an import that failed, and was refused, was to give the name (as rustc has it, a
   `*` any name anywhere): nothing is said
   of it where it is used.  walks: from `in` or a block around it */
void Unit::hush_unimported(const Path &path, const Module *in, Name name,
                           bool walks)
{
    if (refused_imports.empty())
        return;
    bool is_one = false;
    for (;;) {
        for (const Import *i : refused_imports)
            is_one = is_one || i->all || (i->in == in && i->name == name);
        if (is_one || !walks || !in->is_block)
            break;
        in = in->parent;
    }
    if (!is_one)
        return;
    unimported.push_back(path.at);
    for (const PathSegment &s : path.segments)
        unimported.push_back(s.at);
}

Resolved Unit::resolve(const Path &path, uint32_t segments, Namespace n,
                       bool reports)
{
    Resolved r;
    const Name first = path.segments[0].name;
    if (path.is_crate) {
        const Definitions *crate = extern_named(path.scope, first);
        r = {.found = crate, .next = 1};
        if (crate)
            r.in = crate->submodule;
        else if (is_named(first, "self"))
            r.in = path.scope->root();
        if (!r.in)
            return r;
    } else if (path.is_global) {
        check_rooted(path);
        /* reference.paths.qualifiers.global-root.edition2018: until then from
           the crate's root, and only what that does not have is a crate */
        const Definitions *crate = crate_named(path.scope, first);
        if (edition_at(path.at, *path.scope) == 2015) {
            const Definitions *own = definitions(path.scope->root(), first);
            if (!crate || (own && own->has(namespace_at(0, segments, n))) ||
                is_undecided(*this, path)) {
                crate = nullptr;
                r.in = path.scope->root();
            }
        }
        if (!r.in)
            r = {.found = crate, .next = 1};
        if (crate)
            use_imports(*crate, Namespace::Type);
        if (crate)
            r.in = crate->submodule;
        else if (!r.in)
            return r;
    } else if (is_named(first, "crate")) {
        r = {.in = path.crate(), .next = 1};
    } else if (is_named(first, "self")) {
        r = {.in = path.scope->nearest(), .next = 1};
    } else if (is_named(first, "super")) {
        r.in = path.scope->nearest();
    } else {
        r.found = look_up(path.scope, first, namespace_at(0, segments, n));
        const Module *writer = written_in(*this, path);
        if (!r.found && writer)
            r.found = look_up(writer, first, namespace_at(0, segments, n));
        if (!r.found) {
            hush_unimported(path, path.scope, first, true);
            return r;
        }
        if (reports)
            refuse_ambiguous(path.segments[0],
                             r.found->binding(namespace_at(0, segments, n)),
                             false);
        use_imports(*r.found, namespace_at(0, segments, n));
        r.in = r.found->submodule;
        r.next = 1;
    }
    while (r.next < segments && is_named(path.segments[r.next].name, "super")) {
        if (!r.in->parent) {
            if (reports)
                error(path.segments[r.next].at, "E0433",
                      "there are too many leading `super` keywords");
            return r;
        }
        r.in = r.in->parent->nearest();
        r.next++;
    }
    while (r.next < segments && r.in) {
        const PathSegment &s = path.segments[r.next];
        Module *in = r.in;
        Namespace of = namespace_at(r.next, segments, n);
        const Definitions *d = definitions(r.in, s.name);
        if (!d || !d->has(of)) {
            /* (`use std::f32; f32::MAX` is the type's) */
            if (r.next == 1 && r.found && is_primitive(first))
                return {};
            hush_unimported(path, in, s.name, false);
            r.found = nullptr;
            return r;
        }
        const Binding &binding = d->binding(of);
        /* (std's root is ours: standard.cpp) */
        if (reports && !path.is_made && path.scope->nearest() != standard &&
            !sees(path.scope, binding.visibility))
            error(s.at, "E0603", "`%.*s` is private", length_of(s.name),
                  text_of(s.name));
        if (reports)
            refuse_ambiguous(s, binding, in->root() != path.scope->root());
        use_imports(*d, of);
        r.found = d;
        r.in = nullptr;
        if (of == Namespace::Type)
            r.in = d->submodule;
        r.next++;
    }
    if (reports)
        check_stable(path, r, namespace_at(r.next - 1, segments, n));
    return r;
}

Trait *Unit::trait_of_path(const Path &path)
{
    if (path.of)
        return nullptr;
    uint32_t segments = path.segments.count;
    Resolved r = resolve(path, segments, Namespace::Type, true);
    if (!r.found || r.next != segments)
        return nullptr;
    return r.found->trait;
}

/* is_other: a name of another crate */
void Unit::refuse_ambiguous(const PathSegment &s, const Binding &binding,
                            bool is_other)
{
    if (binding.is_ambiguous && (binding.was_accepted || is_other))
        lint(Lint::AmbiguousGlobImports, s.at, "`%.*s` is ambiguous",
             length_of(s.name), text_of(s.name));
    else if (binding.is_ambiguous)
        error(s.at, "E0659", "`%.*s` is ambiguous", length_of(s.name),
              text_of(s.name));
}

const char *Unit::type_kind(const Path &path)
{
    const PathSegment &s = path.last();
    const char *what = nullptr;
    const Resolved r =
        resolve(path, path.segments.count, Namespace::Type, false);
    if (r.found && r.next == path.segments.count) {
        const Definitions &d = *r.found;
        if (d.trait)
            what = "trait";
        else if (d.adt && d.adt->is_enum)
            what = "enum";
        else if (d.adt && d.adt->is_union)
            what = "union";
        else if (d.adt)
            what = "struct";
        else if (d.alias)
            what = "type alias";
        else if (d.submodule)
            what = "module";
    } else if (path.segments.count == 1 && !path.is_global &&
               is_primitive(s.name)) {
        what = "builtin type";
    } else if (path.segments.count == 1 && !path.is_global) {
        for (const char *name : {"Clone", "Copy", "Debug", "Default", "Eq",
                                 "Hash", "Ord", "PartialEq", "PartialOrd"})
            if (is_named(s.name, name))
                what = "derive macro";
    }
    return what;
}

/* what is no trait: something else of that name, or nothing at all */
void Unit::refuse_trait(const Path &path, const List<Generic> &generics)
{
    const PathSegment &s = path.last();
    const char *what = nullptr;
    if (!path.of && path.segments.count == 1 && !path.is_global) {
        for (const Generic &g : generics)
            if (g.name == s.name && !g.constant)
                what = "type parameter";
        if (is_named(s.name, "Self"))
            what = "self type";
    }
    if (!path.of && !what)
        what = type_kind(path);
    const char *code = "E0404";
    if (is_named(s.name, "Self"))
        code = "E0411";
    if (what)
        error(s.at, code, "expected trait, found %s `%.*s`", what,
              length_of(s.name), text_of(s.name));
    else
        error(s.at, "E0405", "cannot find trait `%.*s`", length_of(s.name),
              text_of(s.name));
}

/* t itself, or `trait t = A + B` with it */
bool Unit::stands_for(const Trait *t, const Trait &wanted)
{
    if (!t || t == &wanted || !t->is_alias)
        return t == &wanted;
    bool found = false;
    for (const Path *super : t->supertraits)
        found = found || stands_for(trait_of_path(*super), wanted);
    return found;
}

bool Unit::is_trait_in_scope(const Module *scope, const Trait &t)
{
    bool found = false;
    for (const Module *m = scope; m; m = m->parent) {
        for (const Definitions *d = m->first; d; d = d->next_in_module)
            found = found || (d->trait && stands_for(d->trait, t));
        if (!m->is_block)
            break;
    }
    if (!has_prelude(scope))
        return found;
    for (const Definitions *d = std_prelude->first; d; d = d->next_in_module)
        found =
            found || (d->trait == &t && is_in_prelude(*this, *scope, d->name));
    return found;
}

/* ---- the items by name ---- */

namespace
{

/* the unit's items under their names, then what `use` adds, then the impls,
   whose traits those names say.  Only of what was read since the last time */
class Collector
{
  public:
    explicit Collector(Unit &crate_unit)
        : unit(crate_unit), done(crate_unit.named)
    {
    }
    void run();
    /* the names of the crates that the program uses: which of their impls count
       is known with the program */
    void name_crates();
    /* what a body has that is read late */
    void run_late();

  private:
    void name_items();
    void keep_traits(uint32_t first);
    void add_impls();
    Definitions &item(Module *m, Name name, Location at, Namespace n,
                      Visibility visibility);
    void adt(Adt *a);
    void impl(Impl *i);
    void refusal(Impl *i);
    void undeclared(const Impl &i, const char *code, const char *what,
                    Location at, Name name);
    void add_method(Function *f);
    void add_constant(Constant *c);
    void check_supertraits(Trait *t, uint32_t depth);

    void resolve_imports();
    void import(Import &i);
    void import_all(Import &i);
    void variants(Import &i, Adt &a, Visibility visibility);
    void trait_items(Import &i, const Trait &t, Visibility visibility);
    void nameless(Import &i, const Definitions &from);
    Alias *primitive(const Import &i);
    bool widen(Import &i, Definitions &to, const Definitions &from,
               Namespace n);
    void refuse_second(const Import &i, const Definitions &to, Namespace n);
    void bind(Import &i, Definitions &to, const Definitions &from, Namespace n);
    void report(Import &i);
    bool names_compilers(const Import &i, uint32_t followed) const;

    Unit &unit;
    Unit::Named &done;
    /* the library has got a name, which its own `*`s may bind */
    bool extends_library = false;
    /* a round of the imports named something new */
    bool changed = false;
    /* `use` binds what may not be named there */
    bool takes_private = false;
};

/* the entry an item takes in one namespace */
Definitions &Collector::item(Module *m, Name name, Location at, Namespace n,
                             Visibility visibility)
{
    extends_library = extends_library || m->in_core;
    Definitions &d = *unit.define(m, name);
    if (d.has(n)) {
        /* (the later of them is wrong) */
        const Module *in = nullptr;
        const Location other = written_at(d, n, in);
        if (other.at > at.at)
            at = other;
        unit.error(at, "E0428", "the name `%.*s` is defined multiple times",
                   unit.length_of(name), unit.text_of(name));
    }
    d.binding(n).visibility = visibility;
    return d;
}

void Collector::adt(Adt *a)
{
    item(a->module, a->name, a->at, Namespace::Type, a->visibility).adt = a;
    if (!a->is_enum) {
        const Variant &v = a->variants[0];
        if (v.shape == Variant::Shape::Named)
            return;
        /* (made only where all its fields may be named) */
        Visibility made = a->visibility;
        if (v.is_open)
            made = narrower(made, {.in = a->module->root()});
        for (const FieldSyntax &f : v.fields)
            made = narrower(made, f.visibility);
        item(a->module, a->name, a->at, Namespace::Value, made).constructor = a;
        return;
    }
    for (const Variant &v : a->variants)
        for (const Variant &other : a->variants)
            if (other.index < v.index && other.name == v.name)
                unit.error(v.at, "E0428",
                           "the name `%.*s` is defined multiple times",
                           unit.length_of(v.name), unit.text_of(v.name));
}

void Collector::add_method(Function *f)
{
    NameEntry &entry = unit.entry(f->name);
    f->same_name = entry.first_method;
    entry.first_method = f;
}

void Collector::add_constant(Constant *c)
{
    NameEntry &entry = unit.entry(c->name);
    c->same_name = entry.first_constant;
    entry.first_constant = c;
}

/* one of the impl's items that its trait does not declare */
void Collector::undeclared(const Impl &i, const char *code, const char *what,
                           Location at, Name name)
{
    unit.error(at, code, "%s `%.*s` is not a member of trait `%.*s`", what,
               unit.length_of(name), unit.text_of(name),
               unit.length_of(i.trait->name), unit.text_of(i.trait->name));
}

/* trait A: B, trait B: A */
void Collector::check_supertraits(Trait *t, uint32_t depth)
{
    constexpr uint32_t deepest = 100;
    if (t->state == Trait::State::Checked)
        return;
    if (t->state == Trait::State::Checking || depth > deepest) {
        unit.error(t->at, "E0391",
                   "cycle detected when computing the supertraits of `%.*s`",
                   unit.length_of(t->name), unit.text_of(t->name));
        t->supertraits = {};
        return;
    }
    t->state = Trait::State::Checking;
    for (const Path *super : t->supertraits)
        if (Trait *of = unit.trait_of_path(*super))
            check_supertraits(of, depth + 1);
    t->state = Trait::State::Checked;
}

/* whether i is for a struct or enum of its crate */
static bool names_own_type(Unit &unit, const Impl &i)
{
    const TypeSyntax &t = *i.self_type;
    if (t.kind != TypeSyntax::Kind::Path || t.path->of || t.path->as_trait)
        return false;
    const Resolved r =
        unit.resolve(*t.path, t.path->segments.count, Namespace::Type, false);
    return r.found && r.found->adt && !r.found->adt->module->in_core;
}

void Collector::impl(Impl *i)
{
    if (!i->trait_path) {
        for (Function *f : i->functions)
            add_method(f);
        for (Constant *c : i->constants)
            add_constant(c);
        return;
    }
    const uint32_t before = unit.errors;
    i->trait = unit.trait_of_path(*i->trait_path);
    /* (it is ambiguous, or private) */
    if (!i->trait && unit.errors != before)
        return;
    if (!i->trait && i->module->in_core) {
        /* (of a file of core that is not there yet) */
        return;
    }
    if (!i->trait) {
        unit.refuse_trait(*i->trait_path, i->generics);
        return;
    }
    if (i->is_constant && !i->trait->is_constant && !i->module->in_core)
        unit.error(i->trait_path->at, nullptr,
                   "const `impl` for trait `%.*s` which is not `const`",
                   unit.length_of(i->trait->name),
                   unit.text_of(i->trait->name));
    /* (what a crate with its own core says of the language's types, the
       library says too) */
    if (i->module->root()->has_own_core && i->trait->module->in_core &&
        !names_own_type(unit, *i)) {
        i->trait = nullptr;
        return;
    }
    i->trait->has_unit =
        i->trait->has_unit || (i->self_type->kind == TypeSyntax::Kind::Tuple &&
                               i->self_type->elements.empty());
    i->next_of_trait = i->trait->first_impl;
    i->trait->first_impl = i;
    i->is_default = i->is_default || i->module->root()->may_specialize;
    i->trait->is_specialized = i->trait->is_specialized || i->is_default;
    for (Function *f : i->functions) {
        bool declared = false;
        for (const Function *wanted : i->trait->functions)
            if (wanted->name == f->name) {
                declared = true;
                unit.require_stable(*i->module, f->at, wanted->at,
                                    *i->trait->module);
            }
        if (!declared)
            undeclared(*i, "E0407", "method", f->at, f->name);
    }
    for (const Alias *a : i->types) {
        bool declared = false;
        for (const Alias *wanted : i->trait->types)
            if (wanted->name == a->name) {
                declared = true;
                unit.require_stable(*i->module, a->at, wanted->at,
                                    *i->trait->module);
            }
        if (!declared)
            undeclared(*i, "E0437", "type", a->at, a->name);
    }
    for (const Constant *c : i->constants) {
        bool declared = false;
        for (const Constant *wanted : i->trait->constants)
            if (wanted->name == c->name) {
                declared = true;
                unit.require_stable(*i->module, c->at, wanted->at,
                                    *i->trait->module);
            }
        if (!declared)
            undeclared(*i, "E0438", "const", c->at, c->name);
    }
}

/* impl !A for B: no method or type of it is ever looked for */
void Collector::refusal(Impl *i)
{
    if (i->trait_path)
        i->trait = unit.trait_of_path(*i->trait_path);
    if (i->trait) {
        i->next_of_trait = i->trait->first_refusal;
        i->trait->first_refusal = i;
    } else if (i->trait_path && !i->module->in_core) {
        unit.refuse_trait(*i->trait_path, i->generics);
    }
}

/* ---- use ---- */

static bool same(const Definitions &a, const Definitions &b, Namespace n)
{
    if (n == Namespace::Type)
        return a.adt == b.adt && a.alias == b.alias && a.trait == b.trait &&
               a.submodule == b.submodule &&
               a.struct_variant == b.struct_variant;
    return a.function == b.function && a.constant == b.constant &&
           a.variant == b.variant && a.constructor == b.constructor;
}

/* a macro made it, or it has a #[derive]: it was found after the first `*`s */
static bool is_made_late(const Definitions &of, Namespace n)
{
    if (n == Namespace::Type)
        return of.adt && (of.adt->derives || of.adt->derived.count ||
                          of.adt->at.expansion);
    return (of.function && of.function->at.expansion) ||
           (of.constant && of.constant->at.expansion);
}

/* of's own item, which hides what a `*` there had before it was found */
static bool is_late(const Definitions &of, Namespace n)
{
    return !of.binding(n).by && of.binding(n).hides_glob && is_made_late(of, n);
}

/* given, one of from's, was not known to be ambiguous when i was looked at: i is
   before what makes it so, or in another crate */
static bool was_missed(const Import &i, const Definitions &from,
                       const Binding &given, Namespace n)
{
    return given.was_accepted || !given.second || is_made_late(from, n) ||
           i.at.at < given.second->at.at || i.in->root() != from.module->root();
}

/* the same item once more, by a `*`: it is seen where either lets it be */
bool Collector::widen(Import &i, Definitions &to, const Definitions &from,
                      Namespace n)
{
    Binding &binding = to.binding(n);
    const Visibility wanted =
        narrower(i.visibility, from.binding(n).visibility);
    if (!i.all || !to.has(n) || !binding.by || binding.by == &i ||
        binding.is_ambiguous || from.binding(n).is_ambiguous ||
        !same(to, from, n) || wanted.in == binding.visibility.in ||
        narrower(wanted, binding.visibility).in != binding.visibility.in)
        return false;
    binding.visibility = wanted;
    binding.by->is_used = i.is_used = true;
    unit.use_imports(from, n);
    i.is_resolved = changed = true;
    return true;
}

/* what `from` is in one namespace, if that is anything, becomes `to` */
/* i gives `to` a name that it has already: the later of the two is wrong */
void Collector::refuse_second(const Import &i, const Definitions &to,
                              Namespace n)
{
    const Import *by = to.binding(n).by;
    const Module *in = nullptr;
    Location at = i.at, other = {};
    if (by)
        other = by->at;
    else
        other = written_at(to, n, in);
    if (other.at > at.at)
        at = other;
    const bool is_crate = i.path->is_crate;
    const bool was_crate = by && by->path->is_crate;
    const char *code = "E0252";
    if (is_crate && was_crate)
        code = "E0259";
    else if ((is_crate || was_crate) && by)
        code = "E0254";
    else if (is_crate)
        code = "E0260";
    else if (!by)
        code = "E0255";
    unit.error(at, code, "the name `%.*s` is defined multiple times",
               unit.length_of(to.name), unit.text_of(to.name));
}

void Collector::bind(Import &i, Definitions &to, const Definitions &from,
                     Namespace n)
{
    const Binding &given = from.binding(n);
    if (!from.has(n))
        return;
    /* (use crate::a::*; use crate::A;, of which A is a's: the name itself) */
    if (&to == &from) {
        const bool is_glob = to.binding(n).by && to.binding(n).by->all;
        if (!i.all && is_glob) {
            i.is_resolved = changed = true;
            i.is_narrowed = false;
            to.binding(n).visibility =
                narrower(i.visibility, to.binding(n).visibility);
            to.binding(n).by = &i;
        }
        return;
    }
    if ((i.all || !takes_private) && !sees(i.in, given.visibility))
        return;
    if (widen(i, to, from, n))
        return;
    if (!i.is_resolved)
        i.is_narrowed = true;
    i.is_resolved = true;
    Binding &binding = to.binding(n);
    Visibility wanted = narrower(i.visibility, given.visibility);
    /* (a `use` that says less than the item is never narrowed) */
    if (wanted.in == i.visibility.in)
        i.is_narrowed = false;
    if (to.has(n) && binding.by != &i) {
        bool is_glob = binding.by && binding.by->all;
        if (i.all) {
            /* reference.items.use.glob.shadowing */
            if (!binding.by && !binding.hides_glob && !same(to, from, n))
                binding.hides_glob = changed = true;
            const bool was_accepted =
                is_late(from, n) ||
                (binding.from && is_late(*binding.from, n)) ||
                (given.is_ambiguous && same(to, from, n));
            if (is_glob && binding.is_ambiguous && was_accepted &&
                !binding.was_accepted && !same(to, from, n))
                binding.was_accepted = changed = true;
            if (is_glob && !binding.is_ambiguous &&
                (given.is_ambiguous || !same(to, from, n))) {
                binding.is_ambiguous = changed = true;
                binding.was_accepted = was_accepted;
                binding.second = &i;
            }
            return;
        }
        if (!is_glob) {
            refuse_second(i, to, n);
            return;
        }
    }
    /* (a variant's or a trait's item is not a module's) */
    const Definitions *source = nullptr;
    if (from.module)
        source = &from;
    /* (what is ambiguous in a module is through a `*` of it) */
    const bool is_ambiguous = i.all && given.is_ambiguous;
    /* (another `*` may have found something else, or let more see it) */
    if (to.has(n) && binding.by == &i && same(to, from, n) &&
        binding.is_ambiguous >= is_ambiguous &&
        narrower(wanted, binding.visibility).in == wanted.in)
        return;
    changed = true;
    binding = {.visibility = wanted,
               .by = &i,
               .from = source,
               .is_ambiguous = is_ambiguous,
               .second = given.second,
               .was_accepted = is_ambiguous && was_missed(i, from, given, n)};
    if (n == Namespace::Type) {
        to.adt = from.adt;
        to.alias = from.alias;
        to.trait = from.trait;
        to.submodule = from.submodule;
        to.struct_variant = from.struct_variant;
    } else {
        to.function = from.function;
        to.constant = from.constant;
        to.variant = from.variant;
        to.constructor = from.constructor;
    }
}

/* `use Enum::Variant`, `use Enum::*` */
void Collector::variants(Import &i, Adt &a, Visibility visibility)
{
    for (Variant &v : a.variants) {
        if (!i.all && v.name != i.path->last().name)
            continue;
        Name name = v.name;
        if (!i.all)
            name = i.name;
        Definitions from{.name = v.name, .struct_variant = &v, .variant = &v};
        from.type.visibility = from.value.visibility = visibility;
        bind(i, *unit.define(i.in, name), from, Namespace::Type);
        /* (one that only its crate may make is a value there alone) */
        if (v.is_open)
            from.value.visibility =
                narrower(visibility, {.in = a.module->root()});
        bind(i, *unit.define(i.in, name), from, Namespace::Value);
    }
}

/* `use A as _` where a `*` finds it: once for each trait */
void Collector::nameless(Import &i, const Definitions &from)
{
    for (const Definitions *d = i.in->first; d; d = d->next_in_module)
        if (!d->name && d->trait == from.trait)
            return;
    bind(i, *unit.define(i.in, {}), from, Namespace::Type);
}

/* what `use A::f` gives, or `use A::*`, of a trait
   (import_trait_associated_functions) */
void Collector::trait_items(Import &i, const Trait &t, Visibility visibility)
{
    for (Function *f : t.functions) {
        if (!i.all && f->name != i.path->last().name)
            continue;
        Name name = f->name;
        if (!i.all)
            name = i.name;
        Definitions from{.name = f->name, .function = f};
        from.value.visibility = visibility;
        bind(i, *unit.define(i.in, name), from, Namespace::Value);
    }
    for (Constant *c : t.constants) {
        if (!i.all && c->name != i.path->last().name)
            continue;
        Name name = c->name;
        if (!i.all)
            name = i.name;
        Definitions from{.name = c->name, .constant = c};
        from.value.visibility = visibility;
        bind(i, *unit.define(i.in, name), from, Namespace::Value);
    }
}

void Collector::import_all(Import &i)
{
    Resolved r =
        unit.resolve(*i.path, i.path->segments.count, Namespace::Type, false);
    if (r.next != i.path->segments.count)
        return;
    if (r.found && r.found->adt && r.found->adt->is_enum) {
        i.is_resolved = i.is_resolved || r.found->adt->variants.empty();
        variants(i, *r.found->adt, r.found->type.visibility);
    }
    if (r.found && r.found->trait) {
        i.is_resolved = true;
        trait_items(i, *r.found->trait, r.found->type.visibility);
    }
    if (!r.in)
        return;
    i.is_resolved = true;
    i.is_narrowed = false;
    if (r.in == i.in)
        return;
    for (const Definitions *d = r.in->first; d; d = d->next_in_module)
        if (!d->name && d->trait && sees(i.in, d->type.visibility))
            nameless(i, *d);
    for (const Definitions *d = r.in->first; d; d = d->next_in_module)
        for (Namespace n : {Namespace::Type, Namespace::Value})
            if (d->name && d->has(n) && sees(i.in, d->binding(n).visibility))
                bind(i, *unit.define(i.in, d->name), *d, n);
}

/* an alias of the language's type that i names */
Alias *Collector::primitive(const Import &i)
{
    auto *a = unit.pool.make<Alias>();
    a->name = i.path->last().name;
    a->at = i.at;
    a->module = i.in;
    a->type = unit.pool.make<TypeSyntax>();
    a->type->kind = TypeSyntax::Kind::Primitive;
    a->type->at = i.at;
    a->type->path = i.path;
    return a;
}

void Collector::import(Import &i)
{
    uint32_t segments = i.path->segments.count;
    for (Namespace n : {Namespace::Type, Namespace::Value}) {
        if (n == Namespace::Value && i.type_only)
            continue;
        Resolved r = unit.resolve(*i.path, segments, n, false);
        if (r.next != segments)
            continue;
        Definitions of_module{.submodule = r.in};
        const Definitions *from = r.found;
        /* (`use crate as c`: no name's; `extern crate c`: whoever knows of it) */
        const bool is_crate =
            i.path->is_crate || (i.path->is_global && segments == 1 &&
                                 unit.edition_at(i.path->at, *i.in) != 2015);
        if ((!from || is_crate) && r.in && n == Namespace::Type)
            from = &of_module;
        if (!from || !from->has(n))
            continue;
        if (!i.made)
            i.made = unit.define(i.in, i.name);
        bind(i, *i.made, *from, n);
    }
    /* (`use u32;`: the language's, if nothing else has the name) */
    if (segments == 1 && !i.is_resolved && !i.type_only &&
        unit.is_primitive(i.path->last().name)) {
        if (!i.made)
            i.made = unit.define(i.in, i.name);
        const Definitions from{.alias = primitive(i)};
        bind(i, *i.made, from, Namespace::Type);
    }
    if (segments < 2 || i.type_only)
        return;
    Resolved r = unit.resolve(*i.path, segments - 1, Namespace::Type, false);
    if (r.found && r.next == segments - 1 && r.found->adt &&
        r.found->adt->is_enum)
        variants(i, *r.found->adt, r.found->type.visibility);
    if (r.found && r.next == segments - 1 && r.found->trait)
        trait_items(i, *r.found->trait, r.found->type.visibility);
}

/* whether i names a macro of core's that no module here defines, or another
   `use` that does */
bool Collector::names_compilers(const Import &i, uint32_t followed) const
{
    const Path &path = *i.path;
    const Name last = path.last().name;
    if (may_be_built_in(unit, path))
        for (const char *name :
             {"offset_of", "requires", "ensures", "iter", "wrap_binder",
              "unwrap_binder", "ConstParamTy", "CoercePointee", "derive",
              "derive_const", "test", "bench", "test_case", "global_allocator",
              "cfg_eval", "cfg_accessible"})
            if (unit.is_named(last, name))
                return true;
    constexpr uint32_t most = 16;
    if (path.segments.count < 2 || followed > most)
        return false;
    const Module *from =
        unit.resolve(path, path.segments.count - 1, Namespace::Type, false).in;
    if (!from)
        return false;
    for (const Import *k = from->first_import; k; k = k->next_in_module)
        if (!k->all && k->name == last && names_compilers(*k, followed + 1))
            return true;
    return false;
}

/* what is wrong with an import, once all are done */
void Collector::report(Import &i)
{
    const Path &path = *i.path;
    uint32_t segments = path.segments.count;
    /* (the library is right, and what of it is not read is an error where the
       name is used) */
    if (i.in->in_core)
        return;
    if (i.is_resolved) {
        /* (what is private on the way to it) */
        Namespace n = Namespace::Type;
        if (i.made && i.made->type.by != &i && i.made->value.by == &i)
            n = Namespace::Value;
        uint32_t before = unit.errors;
        unit.resolve(path, segments, n, true);
        if (!i.is_narrowed || unit.errors != before)
            return;
        unit.error(
            i.at, "E0364", "`%.*s` is private, and cannot be re-exported",
            unit.length_of(path.last().name), unit.text_of(path.last().name));
        return;
    }
    if (imports_macro(unit, i))
        return;
    if (names_compilers(i, 0))
        return;
    const uint32_t before = unit.errors;
    Resolved r = unit.resolve(path, segments, Namespace::Type, true);
    uint32_t at = r.next;
    if (unit.errors != before) {
        i.is_refused = true;
        return;
    }
    if (at >= segments)
        at = segments - 1;
    const PathSegment &s = path.segments[at];
    unit.error(s.at, "E0432", "unresolved import `%.*s`",
               unit.length_of(s.name), unit.text_of(s.name));
    i.is_refused = true;
}

void Collector::resolve_imports()
{
    for (uint32_t i = done.imports; i < unit.imports.size(); i++)
        extends_library = extends_library || unit.imports[i]->in->in_core;
    /* (the library's see nothing of a program's) */
    uint32_t first = done.imports;
    if (extends_library)
        first = 0;
    const List<Import *> open{.items = unit.imports.data() + first,
                              .count = unit.imports.size() - first};
    /* (a round that names nothing new is the last; each other one settles an
       import, or what a `*` found that another import then hid) */
    size_t rounds = size_t{unit.imports.size()} * 2 + 2;
    takes_private = false;
    do {
        changed = false;
        for (Import *i : open)
            if (!i->all)
                import(*i);
        for (Import *i : open)
            if (i->all)
                import_all(*i);
    } while (changed && !unit.is_cut && --rounds);
    /* (what is private everywhere is so said, and bound after all) */
    takes_private = true;
    for (Import *i : open)
        if (!i->all && !i->is_resolved && !imports_macro(unit, *i))
            import(*i);
    if (!first)
        unit.refused_imports.clear();
    for (Import *i : open)
        report(*i);
    for (const Import *i : open)
        if (i->is_refused)
            unit.refused_imports.push_back(i);
}

/* the names of what was read since the last time */
void Collector::name_items()
{
    for (; done.modules < unit.modules.size(); done.modules++) {
        Module *m = unit.modules[done.modules];
        item(m->parent, m->name, m->at, Namespace::Type, m->visibility)
            .submodule = m;
    }
    for (; done.adts < unit.adts.size(); done.adts++) {
        Adt *a = unit.adts[done.adts];
        adt(a);
    }
    for (; done.aliases < unit.aliases.size(); done.aliases++) {
        Alias *a = unit.aliases[done.aliases];
        item(a->module, a->name, a->at, Namespace::Type, a->visibility).alias =
            a;
    }
    for (; done.traits < unit.traits.size(); done.traits++) {
        Trait *t = unit.traits[done.traits];
        Trait *&named =
            item(t->module, t->name, t->at, Namespace::Type, t->visibility)
                .trait;
        named = t;
        if (t->stands_for) {
            named = t->stands_for;
            continue;
        }
        for (Function *f : t->functions)
            add_method(f);
        for (Constant *c : t->constants)
            add_constant(c);
    }
    for (; done.functions < unit.functions.size(); done.functions++) {
        Function *f = unit.functions[done.functions];
        if (f->is_text)
            continue;
        item(f->module, f->name, f->at, Namespace::Value, f->visibility)
            .function = f;
    }
    for (; done.constants < unit.constants.size(); done.constants++) {
        Constant *c = unit.constants[done.constants];
        /* (`const _`: checked, never named) */
        if (unit.is_named(c->name, "_"))
            continue;
        item(c->module, c->name, c->at, Namespace::Value, c->visibility)
            .constant = c;
    }
}

/* those that stand for another one have been named */
void Collector::keep_traits(uint32_t first)
{
    uint32_t kept = first;
    for (uint32_t i = first; i < unit.traits.size(); i++)
        if (!unit.traits[i]->stands_for)
            unit.traits[kept++] = unit.traits[i];
    unit.traits.resize(kept);
    done.traits = kept;
}

void Collector::run()
{
    const uint32_t first_trait = done.traits;
    name_items();
    keep_traits(first_trait);
    resolve_imports();
    if (!unit.delegates_all.empty() && !unit.is_cut) {
        const uint32_t imports = unit.imports.size();
        expand_delegations(unit);
        name_items();
        if (unit.imports.size() != imports)
            resolve_imports();
    }
    done.imports = unit.imports.size();
    for (uint32_t i = first_trait; i < unit.traits.size(); i++)
        check_supertraits(unit.traits[i], 0);
    resolve_delegations(unit);
    unit.find_loaded_crates(done.impls);
    add_impls();
}

void Collector::name_crates()
{
    const uint32_t first_trait = done.traits;
    name_items();
    keep_traits(first_trait);
    resolve_imports();
    done.imports = unit.imports.size();
    for (uint32_t i = first_trait; i < unit.traits.size(); i++)
        check_supertraits(unit.traits[i], 0);
}

void Collector::run_late()
{
    name_items();
    keep_traits(0);
    resolve_imports();
    done.imports = unit.imports.size();
    for (Trait *t : unit.traits)
        check_supertraits(t, 0);
    add_impls();
}

void Collector::add_impls()
{
    for (uint32_t i = done.impls; i < unit.impls.size(); i++)
        impl(unit.impls[i]);
    for (; done.refusals < unit.refusals.size(); done.refusals++)
        refusal(unit.refusals[done.refusals]);
    uint32_t kept = done.impls;
    for (uint32_t n = done.impls; n < unit.impls.size(); n++) {
        Impl *i = unit.impls[n];
        if (i->trait || !i->trait_path || i->module->in_core)
            unit.impls[kept++] = i;
    }
    unit.impls.resize(kept);
    done.impls = kept;
}

} // namespace

void collect_late_items(Unit &unit)
{
    Collector(unit).run_late();
}

void name_crates(Unit &unit)
{
    if (unit.delegates_all.empty())
        Collector(unit).name_crates();
}

void collect_items(Unit &unit)
{
    Collector(unit).run();
}

} // namespace rust

} // extern "C++"
