/*
 * stability.cpp: whether a crate may use what the library has (stability.h).
 */
#include "stability.h"
#include "macros.h"
#include "unit.h"

#include <algorithm>

namespace rust
{

static bool begins_before(const StableRange &a, const StableRange &b)
{
    if (a.expansion != b.expansion)
        return a.expansion < b.expansion;
    if (a.from != b.from)
        return a.from < b.from;
    return a.to > b.to;
}

/* what is said of the item at `at`, or of what is around it; null: nothing */
const Stability *Unit::stability_at(Location at)
{
    if (sorted_stable_ranges != stable_ranges.size()) {
        std::sort(stable_ranges.begin(), stable_ranges.end(), begins_before);
        sorted_stable_ranges = stable_ranges.size();
    }
    for (;;) {
        size_t low = 0, high = stable_ranges.size();
        while (low < high) {
            const size_t middle = (low + high) / 2;
            const StableRange &r = stable_ranges[middle];
            if (r.expansion < at.expansion ||
                (r.expansion == at.expansion && r.from <= at.at))
                low = middle + 1;
            else
                high = middle;
        }
        bool is_innermost = true;
        for (; low && stable_ranges[low - 1].expansion == at.expansion; low--) {
            const StableRange &r = stable_ranges[low - 1];
            /* (only that it is unstable is what is in it, too) */
            if (r.to >= at.at && (is_innermost || r.is.feature))
                return &r.is;
            is_innermost = is_innermost && r.to < at.at;
        }
        if (!at.expansion)
            return nullptr;
        at = expansions[at.expansion].call;
    }
}

const Stability *Unit::stability_of(Location at, const Module *in)
{
    const Stability *found = stability_at(at);
    for (const Module *m = in; !found && m; m = m->parent) {
        found = stability_at(m->at);
        if (found && !found->feature)
            return nullptr;
    }
    return found;
}

/* whether `user`, a module, may not name the item at `at` of `in` */
bool Unit::is_withheld(const Module &user, Location at, const Module &in)
{
    if (stable_ranges.empty() || user.in_core || user.root() == in.root() ||
        user.root()->has_own_core)
        return false;
    return is_not_for(user, stability_of(at, &in));
}

/* whether user's crate has not asked for what `is` says it has to */
bool Unit::is_not_for(const Module &user, const Stability *is) const
{
    /* (an old library has promised less than the language we compile) */
    if (has_library && !has_newer_library)
        return false;
    return is && is->feature &&
           !has_feature(*user.root(), written(is->feature)) &&
           !(is->implied_by &&
             has_feature(*user.root(), written(is->implied_by)));
}

void Unit::require_stable(const Module &user, Location use, Location at,
                          const Module &in)
{
    if (!quiet && !is_in_core(use) && is_withheld(user, at, in))
        refuse_unstable(user, use, stability_of(at, &in)->feature);
}

/* ... a macro, of the crate's own too */
void Unit::require_stable(const Module &user, Location use, const MacroRules &m)
{
    if (stable_ranges.empty() || user.in_core || is_in_core(use))
        return;
    const Stability *is = stability_of(m.at, m.scope);
    if (is_not_for(user, is))
        refuse_unstable(user, use, is->feature);
}

void Unit::refuse_unstable(const Module &user, Location use, Name feature)
{
    if (use.expansion)
        for (const Name allowed : expansions[use.expansion].macro->allowed)
            if (allowed == feature)
                return;
    for (const Gated &before : gated)
        if (before.at.at == use.at && before.at.expansion == use.expansion)
            return;
    gate(user, use, written(feature),
         joined("use of unstable library feature `", written(feature), "`"));
}

/* where what d is among its names is written */
static Location written_at(const Definitions &d, Namespace n, const Module *&in)
{
    in = d.module;
    if (n == Namespace::Type) {
        if (d.adt) {
            in = d.adt->module;
            return d.adt->at;
        }
        if (d.alias) {
            in = d.alias->module;
            return d.alias->at;
        }
        if (d.trait) {
            in = d.trait->module;
            return d.trait->at;
        }
        if (d.submodule) {
            in = d.submodule;
            return d.submodule->at;
        }
        if (!d.struct_variant)
            return {};
        in = d.struct_variant->adt->module;
        return d.struct_variant->at;
    }
    if (d.function) {
        in = d.function->module;
        return d.function->at;
    }
    if (d.constant) {
        in = d.constant->module;
        return d.constant->at;
    }
    if (d.variant) {
        in = d.variant->adt->module;
        return d.variant->at;
    }
    if (!d.constructor)
        return {};
    in = d.constructor->module;
    return d.constructor->at;
}

/* a path, whose first segments are r: what it names, and if that is stable the
   modules on the way to it */
void Unit::check_stable(const Path &path, const Resolved &r, Namespace n)
{
    if (stable_ranges.empty() || quiet || path.is_made || !path.scope ||
        path.scope->in_core || is_in_core(path.at) || !r.found)
        return;
    const Module *in = nullptr;
    const Location at = written_at(*r.found, n, in);
    if (!in || in->root() == path.scope->root())
        return;
    if (is_withheld(*path.scope, at, *in)) {
        require_stable(*path.scope, path.at, at, *in);
        return;
    }
    const Stability *is = stability_of(at, in);
    if (is && is->is_allowed_through)
        return;
    for (uint32_t i = 0; i + 1 < r.next; i++) {
        const Resolved before = resolve(path, i + 1, Namespace::Type, false);
        if (before.in)
            require_stable(*path.scope, path.at, before.in->at, *before.in);
    }
}

} // namespace rust
