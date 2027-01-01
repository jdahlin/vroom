/*
 * ambiguous.cpp: names that are looked up before the crate is all read, and
 * that would have been something else then (reference.names.namespaces and
 * reference.names.resolution): the macros that are called, and what a `use` or
 * a macro's path begins with.  What a `*` or another macro's call gives does
 * not hide what is farther out from them.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

namespace
{

/* something of the name, the nearest first */
struct Candidate {
    /* what it is: a macro, or a module */
    const void *is = nullptr;
    uint32_t inside = 0;
    bool is_glob = false;
    bool is_textual = false;
    const Module *module = nullptr; /* that has it */
};

class AmbiguousNames
{
  public:
    explicit AmbiguousNames(Unit &crate_unit) : unit(crate_unit)
    {
    }
    void check(const MacroCall &call);
    void check(const Import &i);

  private:
    bool is_within(uint32_t call, uint32_t around) const;
    bool may_come_after(const Candidate &c, uint32_t before,
                        uint32_t use) const;
    static bool are_ordered(const Candidate &textual, const Candidate &other);
    bool may_be_both(const Candidate &nearer, const Candidate &farther,
                     uint32_t use) const;
    void judge(const PathSegment &named, uint32_t use);
    void macros_of(const MacroCall &call, Name name);
    void library_macros(Name name, bool in_core);
    void glob_modules(const Module &m, Name name);
    void first_segment(const Path &path, uint32_t use, const Import *own);

    Unit &unit;
    OwnedArray<Candidate> found;
    OwnedArray<MacroGiver> givers;
};

/* whether the call is in what `around` became, or is it */
bool AmbiguousNames::is_within(uint32_t call, uint32_t around) const
{
    while (call != around && call)
        call = unit.nestings[call];
    return call == around;
}

/* whether c, whose macro may be expanded late, may be there after both */
bool AmbiguousNames::may_come_after(const Candidate &c, uint32_t before,
                                    uint32_t use) const
{
    return !is_within(before, c.inside) && !is_within(use, c.inside);
}

/* (macro_rules! m in the module that has the other m, or in a block there: as
   a `let` in a block) */
bool AmbiguousNames::are_ordered(const Candidate &textual,
                                 const Candidate &other)
{
    const Module *m = textual.module;
    while (m != other.module && m->is_block)
        m = m->parent;
    return m == other.module;
}

bool AmbiguousNames::may_be_both(const Candidate &nearer,
                                 const Candidate &farther, uint32_t use) const
{
    if (nearer.is == farther.is)
        return false;
    if (nearer.is_glob)
        return true;
    if (nearer.is_textual && farther.module && !farther.is_textual &&
        !are_ordered(nearer, farther))
        return true;
    return may_come_after(nearer, farther.inside, use);
}

/* what is found, of which the first is used */
void AmbiguousNames::judge(const PathSegment &named, uint32_t use)
{
    for (size_t i = 1; i < found.size(); i++)
        if (may_be_both(found[0], found[i], use)) {
            unit.error(named.at, "E0659", "`%.*s` is ambiguous",
                       unit.length_of(named.name), unit.text_of(named.name));
            return;
        }
}

void AmbiguousNames::library_macros(Name name, bool in_core)
{
    for (const Module *m : {unit.standard, unit.alloc, unit.core}) {
        if (!m || in_core)
            continue;
        const MacroRules *macro = exported_macro(unit, m, name);
        if (macro) {
            found.push_back({.is = macro});
            return;
        }
    }
    /* (that the library declares too, and that are read without that) */
    static constexpr auto built_in = std::to_array<const char *>(
        {"asm", "cfg", "column", "compile_error", "concat", "env", "file",
         "format_args", "global_asm", "include", "line", "include_bytes",
         "include_str", "module_path", "option_env", "stringify"});
    for (const char *const &one : built_in)
        if (unit.is_named(name, one) && !in_core)
            found.push_back({.is = &one});
}

void AmbiguousNames::macros_of(const MacroCall &call, Name name)
{
    const Path &path = *call.path;
    for (const MacroRules *m = call.textual; m; m = m->before)
        if (m->name == name)
            found.push_back({.is = m,
                             .inside = m->inside,
                             .is_textual = true,
                             .module = m->scope});
    for (const Module *m = path.scope; m; m = m->parent) {
        givers.clear();
        macro_givers(unit, m, name, givers);
        for (const MacroGiver &g : givers) {
            /* (a `*` that something written here hides) */
            if (g.is_glob && !givers[0].is_glob && !givers[0].inside)
                continue;
            found.push_back({.is = g.macro,
                             .inside = g.inside,
                             .is_glob = g.is_glob,
                             .module = m});
        }
        if (!m->is_block)
            break;
    }
    for (const MacroCrate *c = path.scope->root()->macro_crates; c;
         c = c->before) {
        bool is_named = !c->has_names;
        for (const Name wanted : c->names)
            is_named = is_named || wanted == name;
        const MacroRules *m = nullptr;
        if (is_named)
            m = exported_macro(unit, c->crate, name);
        if (m)
            found.push_back({.is = m});
    }
    /* (ambiguous_panic_imports: core's instead of std's is only a lint yet) */
    if (!found.empty() && unit.is_named(name, "panic") &&
        static_cast<const MacroRules *>(found[0].is)->scope->in_core)
        return;
    library_macros(name, path.scope->in_core);
}

void AmbiguousNames::check(const MacroCall &call)
{
    const Path &path = *call.path;
    if (path.of || path.is_global || path.macro_crate || path.is_made)
        return;
    if (path.segments.count > 1) {
        first_segment(path, call.inside, nullptr);
        return;
    }
    found.clear();
    macros_of(call, path.segments[0].name);
    judge(path.segments[0], call.inside);
}

/* the modules of the name that m has of others by a `*` */
void AmbiguousNames::glob_modules(const Module &m, Name name)
{
    for (const Import *i = m.first_import; i; i = i->next_in_module) {
        if (!i->all)
            continue;
        const Resolved r = unit.resolve(*i->path, i->path->segments.count,
                                        Namespace::Type, false);
        const Definitions *d = nullptr;
        if (r.in && r.next == i->path->segments.count)
            d = unit.definitions(r.in, name);
        if (d && d->submodule && sees(&m, d->type.visibility))
            found.push_back({.is = d->submodule,
                             .inside = i->inside,
                             .is_glob = true,
                             .module = &m});
    }
}

/* the modules and crates that the first segment may name */
void AmbiguousNames::first_segment(const Path &path, uint32_t use,
                                   const Import *own)
{
    const Name first = path.segments[0].name;
    if (unit.is_named(first, "crate") || unit.is_named(first, "self") ||
        unit.is_named(first, "super"))
        return;
    found.clear();
    for (const Module *m = path.scope; m; m = m->parent) {
        const Definitions *d = unit.definitions(m, first);
        if (d && d->submodule && own && d->type.by == own) {
            glob_modules(*m, first);
        } else if (d && d->submodule) {
            Candidate c{.is = d->submodule, .module = m};
            if (d->type.by) {
                c.inside = d->type.by->inside;
                c.is_glob = d->type.by->all;
            } else {
                c.inside = d->submodule->inside;
            }
            found.push_back(c);
        }
        if (!m->is_block)
            break;
    }
    /* (alloc has a name where an `extern crate` gives it one) */
    const Module *crates = path.scope->root()->crates;
    const bool is_unnamed = unit.is_named(first, "alloc") &&
                            !(crates && unit.definitions(crates, first));
    if (const Definitions *d = unit.crate_named(path.scope, first))
        if (d->submodule && !is_unnamed)
            found.push_back({.is = d->submodule});
    judge(path.segments[0], use);
}

void AmbiguousNames::check(const Import &i)
{
    const Path &path = *i.path;
    if (path.of || path.is_global || path.is_crate || path.macro_crate ||
        path.is_made || i.in->in_core)
        return;
    first_segment(path, i.inside, &i);
}

} // namespace

void check_ambiguous(Unit &unit)
{
    AmbiguousNames names(unit);
    for (const MacroCall &call : unit.macro_calls)
        if (call.path->scope->is_compiled(unit.root))
            names.check(call);
    for (const Import *i : unit.imports)
        if (i->in->is_compiled(unit.root))
            names.check(*i);
}

} // namespace rust

} // extern "C++"
