/*
 * loaded-crates.cpp: which of the crates that the compiler was given the
 * program has.  As with rustc, --extern makes a crate known, and a path, a `use`
 * or an `extern crate` that names it loads it, with those that it names itself.
 * What another one implements is not there: an `impl PartialEq<Value> for i32`
 * would leave open what an i32 is compared with.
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

/* something in scope's crate is called `name`, which may be a crate */
void Unit::note_crate(Module *scope, Name name)
{
    if (is_matching || !entry(name).is_crate)
        return;
    const Definitions *d = crate_named(scope, name);
    if (!d || !d->submodule || d->submodule->in_core)
        return;
    Module *of = scope->root();
    OwnedArray<Module *> all;
    for (Module *known : of->crates_named) {
        if (known == d->submodule)
            return;
        all.push_back(known);
    }
    all.push_back(d->submodule);
    of->crates_named = pool.list(all);
}

List<Module *> Unit::crates_known_to(Module *crate)
{
    OwnedArray<Module *> found;
    OwnedSet<Module *> all;
    found.push_back(crate);
    all.insert(crate);
    for (size_t i = 0; i < found.size(); i++)
        for (Module *of : found[i]->crates_named)
            if (all.insert(of).second)
                found.push_back(of);
    return pool.list(found);
}

/* whether crate knows what other implements: it is one of the library's, or
   crate loads it */
bool Unit::knows_crate(const Module &crate, const Module &other)
{
    if (!other.order || &crate == &other)
        return true;
    for (const Module *known : crate.crates_known)
        if (known == &other)
            return true;
    return false;
}

void Unit::find_loaded_crates(uint32_t first_impl)
{
    OwnedArray<Module *> found;
    root->is_loaded = true;
    found.push_back(root);
    for (size_t i = 0; i < found.size(); i++)
        for (Module *of : found[i]->crates_named)
            if (!of->is_loaded) {
                of->is_loaded = true;
                found.push_back(of);
            }
    for (Module *one : found)
        one->crates_known = crates_known_to(one);
    uint32_t kept = first_impl;
    for (uint32_t n = first_impl; n < impls.size(); n++) {
        Impl *i = impls[n];
        if (!i->trait_path || i->module->in_core ||
            i->module->root()->is_loaded)
            impls[kept++] = i;
    }
    impls.resize(kept);
}

} // namespace rust

} // extern "C++"
