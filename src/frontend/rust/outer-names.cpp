/*
 * outer-names.cpp: names that an item in a function's body may not use, though
 * they are in scope around it (reference.items.fn.outer-item-parameters,
 * reference.names.scopes): the function's variables and generics, and its
 * impl's Self.  Looked for only once a name is found to be nothing else.
 */
module;

module rust;

import :internal;

extern "C++" {

namespace rust
{

static bool binds(const Pattern &p, Name name)
{
    bool found = p.kind == Pattern::Kind::Binding && p.name == name;
    if (p.element)
        found = found || binds(*p.element, name);
    for (const FieldPattern &f : p.fields)
        found = found || binds(*f.pattern, name);
    for (const Pattern *alternative : p.alternatives)
        found = found || binds(*alternative, name);
    return found;
}

static bool declares(const Generics &generics, Name name)
{
    bool found = false;
    for (const Generic &g : generics)
        found = found || g.name == name;
    return found;
}

/* from: the function whose body has the name, whose own variables were looked
   at; null: a constant */
bool Unit::names_outer_local(const Path &path, const Function *from) const
{
    const Name name = path.segments[0].name;
    bool is_outside = !from, found = false;
    for (const Module *m = path.scope; m && m->is_block; m = m->parent) {
        if (is_outside && m->block)
            for (const Statement &s : m->block->statements)
                found = found || (s.pattern && s.at.at < path.at.at &&
                                  binds(*s.pattern, name));
        if (is_outside && m->function)
            for (const Parameter &p : m->function->parameters)
                found = found || (p.pattern && binds(*p.pattern, name));
        is_outside = is_outside || m->function == from;
    }
    return found;
}

OuterName Unit::outer_generic(const Path &path) const
{
    const Name name = path.segments[0].name;
    const bool is_self = is_named(name, "Self");
    for (const Module *m = path.scope; m && m->is_block; m = m->parent) {
        const Function *f = m->function;
        if (!f)
            continue;
        if (is_self && (f->impl || f->trait))
            return OuterName::Self;
        if (declares(f->generics, name) ||
            (f->impl && declares(f->impl->generics, name)) ||
            (f->trait && declares(f->trait->generics, name)))
            return OuterName::Generic;
    }
    return OuterName::None;
}

/* the impl whose function has the item that the path is in, or null */
Impl *Unit::impl_around(const Path &path)
{
    for (const Module *m = path.scope; m && m->is_block; m = m->parent)
        if (m->function && m->function->impl)
            return m->function->impl;
    return nullptr;
}

/* true: it was one, and has been refused */
bool Unit::refuse_outer_generic(const Path &path)
{
    if (path.of || path.is_global || !path.segments.count)
        return false;
    const OuterName is = outer_generic(path);
    if (is == OuterName::Self)
        error(path.segments[0].at, "E0401", "can't use `Self` from outer item");
    if (is == OuterName::Generic)
        error(path.segments[0].at, "E0401",
              "can't use generic parameters from outer item");
    return is != OuterName::None;
}

} // namespace rust

} // extern "C++"
