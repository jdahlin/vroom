/*
 * unused-imports.cpp: the lints unused_imports and redundant_imports: a `use`
 * by which nothing is found, and one of what is known without it.
 * Unit::resolve and find_macro mark the imports that they find names by.
 */
module;

#include <algorithm>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* d, named in n, was found by a `use`, and that maybe by another */
void Unit::use_imports(const Definitions &d, Namespace n) const
{
    constexpr uint32_t longest = 100;
    const Definitions *from = &d;
    for (uint32_t i = 0; from && from->binding(n).by && i < longest; i++) {
        const Binding &binding = from->binding(n);
        binding.by->is_used = true;
        from = binding.from;
    }
}

/* t's items are known in scope by its `use`, or it is of the scope itself */
void Unit::use_trait(const Module *scope, const Trait &t)
{
    for (const Module *m = scope; m; m = m->parent) {
        for (const Definitions *d = m->first; d; d = d->next_in_module)
            if (d->trait && stands_for(d->trait, t)) {
                use_imports(*d, Namespace::Type);
                return;
            }
        if (!m->is_block)
            break;
    }
}

namespace
{

bool is_before(std::string_view a, std::string_view b)
{
    return a < b;
}

class UnusedImports
{
  public:
    explicit UnusedImports(Unit &of) : unit(of)
    {
    }
    void run();

  private:
    void use_name(const Module *scope, Name name);
    void expose(const Module &m);
    void expose(const Definitions &d, Namespace n);
    bool is_silent(const Import &i);
    std::string_view text_of(const UseTree &tree);
    void report(uint32_t first, uint32_t last);
    void redundant(const Import &i);

    Unit &unit;
    OwnedArray<const Module *> exposed;
};

/* whatever has the name: the macros that are built in are not looked up */
void UnusedImports::use_name(const Module *scope, Name name)
{
    for (const Module *m = scope; m; m = m->parent) {
        for (const Import *i = m->first_import; i; i = i->next_in_module)
            if (!i->all && i->name == name)
                i->is_used = true;
        if (const Definitions *d = unit.definitions(m, name))
            for (const Namespace n : {Namespace::Type, Namespace::Value})
                if (d->has(n))
                    unit.use_imports(*d, n);
        if (!m->is_block)
            break;
    }
}

void UnusedImports::expose(const Definitions &d, Namespace n)
{
    if (!d.has(n) || !d.binding(n).visibility.is_public())
        return;
    constexpr uint32_t longest = 100;
    const Definitions *from = &d;
    for (uint32_t i = 0; from && from->binding(n).by && i < longest; i++) {
        from->binding(n).by->is_exposed = true;
        from = from->binding(n).from;
    }
}

/* m, whose public names other crates may use */
void UnusedImports::expose(const Module &m)
{
    if (m.in_core)
        return;
    for (const Module *before : exposed)
        if (before == &m)
            return;
    exposed.push_back(&m);
    for (const Definitions *d = m.first; d; d = d->next_in_module) {
        expose(*d, Namespace::Type);
        expose(*d, Namespace::Value);
        if (d->submodule && d->type.visibility.is_public())
            expose(*d->submodule);
    }
    /* (macros are in neither) */
    for (const Import *i = m.first_import; i; i = i->next_in_module)
        i->is_exposed =
            i->is_exposed || (i->visibility.is_public() && !i->is_resolved);
}

bool UnusedImports::is_silent(const Import &i)
{
    if (i.is_used || i.in->in_core)
        return true;
    if (i.name || i.all)
        return i.is_exposed;
    /* (`as _`: a trait, or a crate that is to be linked) */
    const uint32_t segments = i.path->segments.count;
    const Resolved r = unit.resolve(*i.path, segments, Namespace::Type, false);
    if (segments == 1 && r.in && !r.in->parent)
        return true;
    return i.is_exposed && r.found && r.found->trait;
}

/* as it is written; what a macro put together, by its names */
std::string_view UnusedImports::text_of(const UseTree &tree)
{
    const SourceText *source = unit.place_of_source(tree.at);
    if (source && tree.at.expansion == tree.end.expansion &&
        tree.at.at < tree.end.at &&
        tree.end.at <= source->base + source->length)
        return {source->text + (tree.at.at - source->base),
                tree.end.at - tree.at.at};
    if (!tree.import)
        return "{}";
    if (tree.import->all)
        return "*";
    return unit.written(tree.import->path->last().name);
}

/* the trees of one `use`: [first, last) */
void UnusedImports::report(uint32_t first, uint32_t last)
{
    OwnedArray<std::string_view> texts;
    const UseTree *begins = nullptr;
    for (uint32_t n = first; n < last; n++) {
        const UseTree &tree = unit.use_trees[n];
        if (tree.import && is_silent(*tree.import))
            continue;
        if (!begins)
            begins = &tree;
        texts.push_back(text_of(tree));
    }
    if (!begins)
        return;
    std::sort(texts.begin(), texts.end(), is_before);
    OwnedArray<char> list;
    for (uint32_t n = 0; n < texts.size(); n++) {
        std::string_view between;
        if (n && texts.size() == 2)
            between = " and ";
        else if (n && n + 1 == texts.size())
            between = ", and ";
        else if (n)
            between = ", ";
        for (const std::string_view part :
             {between, std::string_view("`"), texts[n], std::string_view("`")})
            for (const char c : part)
                list.push_back(c);
    }
    if (list.empty())
        return;
    const char *plural = "";
    if (texts.size() > 1)
        plural = "s";
    /* (`use $name;`) */
    Location where = begins->at;
    if (!where.expansion && begins->word.expansion)
        where = begins->word;
    unit.lint(Lint::UnusedImports, where, "unused import%s: %.*s", plural,
              static_cast<int>(list.size()), list.data());
}

/* i, in use, names what its name is around it anyway */
void UnusedImports::redundant(const Import &i)
{
    if (!i.is_used || i.all || !i.name || i.is_exposed || !i.made ||
        i.in->in_core || i.at.expansion)
        return;
    const Module *around = nullptr;
    if (i.in->is_block)
        around = i.in->parent;
    bool is_known = false;
    for (const Namespace n : {Namespace::Type, Namespace::Value}) {
        if (!i.made->has(n) || i.made->binding(n).by != &i)
            continue;
        const Definitions *d = nullptr;
        if (around)
            d = unit.look_up(around, i.name, n);
        else
            d = unit.look_up_outside(i.in, i.name, n);
        const bool is_same =
            d && d->adt == i.made->adt && d->alias == i.made->alias &&
            d->trait == i.made->trait && d->submodule == i.made->submodule;
        const bool is_same_value = d && d->function == i.made->function &&
                                   d->constant == i.made->constant &&
                                   d->variant == i.made->variant &&
                                   d->constructor == i.made->constructor;
        if ((n == Namespace::Type && !is_same) ||
            (n == Namespace::Value && !is_same_value))
            return;
        is_known = true;
    }
    if (is_known)
        unit.lint(Lint::RedundantImports, i.name_at,
                  "the item `%.*s` is imported redundantly",
                  unit.length_of(i.name), unit.text_of(i.name));
}

void UnusedImports::run()
{
    for (const MacroCall &call : unit.macro_calls)
        use_name(call.path->scope, call.path->segments[0].name);
    for (const NamedInPassing &named : unit.named_in_passing)
        use_name(named.scope, named.name);
    use_name(unit.root, unit.intern("main"));
    expose(*unit.root);
    uint32_t first = 0;
    for (uint32_t n = 1; n <= unit.use_trees.size(); n++)
        if (n == unit.use_trees.size() ||
            unit.use_trees[n].statement != unit.use_trees[first].statement) {
            report(first, n);
            first = n;
        }
    for (const UseTree &tree : unit.use_trees)
        if (tree.import)
            redundant(*tree.import);
    for (const UseTree &tree : unit.use_trees)
        if (tree.path)
            unit.check_rooted(*tree.path);
        else if (tree.import)
            unit.check_rooted(*tree.import->path);
    /* (`as _` is there to be linked, and std where there is #![no_std]) */
    for (const ExternCrate &c : unit.extern_crates)
        if (!c.has_macros &&
            !unit.is_named(c.import->path->segments[0].name, "std") &&
            c.import->name && !c.import->is_used &&
            !c.import->visibility.is_public())
            unit.lint(Lint::UnusedExternCrates, c.import->at,
                      "unused extern crate");
}

} // namespace

void check_unused_imports(Unit &unit)
{
    if (unit.has_levels)
        UnusedImports(unit).run();
}

} // namespace rust

} // extern "C++"
