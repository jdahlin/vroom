/*
 * stability.cpp: whether a crate may use what the library has (stability.h).
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;

extern "C++" {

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
        for (uint32_t n = 0; n < stable_ranges.size(); n++) {
            StableRange &r = stable_ranges[n];
            r.around = n;
            while (r.around && stable_ranges[r.around - 1].to <= r.to &&
                   stable_ranges[r.around - 1].expansion == r.expansion)
                r.around = stable_ranges[r.around - 1].around;
        }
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
        while (low && stable_ranges[low - 1].expansion == at.expansion) {
            const StableRange &r = stable_ranges[low - 1];
            if (r.to >= at.at)
                return &r.is;
            low = r.around;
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

/* the attribute that is on the item at `at`, or on what is around it */
const DeprecatedRange *Unit::deprecated_at(Location at) const
{
    for (;;) {
        const DeprecatedRange *found = nullptr;
        for (const DeprecatedRange &r : deprecated_ranges)
            if (r.expansion == at.expansion && r.from <= at.at &&
                at.at <= r.to && (!found || r.from >= found->from))
                found = &r;
        if (found || !at.expansion)
            return found;
        at = expansions[at.expansion].call;
    }
}

void Unit::check_deprecated(Location use, Location at)
{
    /* (nothing is said of a use in another crate) */
    if (deprecated_ranges.empty() || !has_levels || quiet ||
        highest_level < LintLevel::Deny || is_of_library(use) ||
        level_of(Lint::Deprecated, use) < LintLevel::Deny)
        return;
    const DeprecatedRange *by = deprecated_at(at);
    /* (what is deprecated with it may use it) */
    if (!by || deprecated_at(use) == by)
        return;
    const SourceText &source = *place_of_source(at);
    const char *name = source.text + (at.at - source.base);
    int length = 0;
    const auto rest = static_cast<int>(source.length - (at.at - source.base));
    while (length < rest && (name[length] == '_' ||
                             (name[length] >= '0' && name[length] <= '9') ||
                             (name[length] >= 'A' && name[length] <= 'Z') ||
                             (name[length] >= 'a' && name[length] <= 'z')))
        length++;
    if (by->note)
        lint(Lint::Deprecated, use, "use of deprecated item `%.*s`: %.*s",
             length, name, length_of(by->note), text_of(by->note));
    else
        lint(Lint::Deprecated, use, "use of deprecated item `%.*s`", length,
             name);
}

void Unit::require_stable(const Module &user, Location use, Location at,
                          const Module &in)
{
    check_deprecated(use, at);
    if (!quiet && !is_in_core(use) && is_withheld(user, at, in))
        refuse_unstable(user, use, stability_of(at, &in)->feature);
}

/* ... a macro, of the crate's own too */
void Unit::require_stable(const Module &user, Location use, const MacroRules &m)
{
    check_deprecated(use, m.at);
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
Location written_at(const Definitions &d, Namespace n, const Module *&in)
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
    if (quiet || path.is_made || !path.scope || path.scope->in_core ||
        is_in_core(path.at) || !r.found)
        return;
    const Module *in = nullptr;
    const Location at = written_at(*r.found, n, in);
    if (in)
        check_deprecated(path.at, at);
    if (stable_ranges.empty())
        return;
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

} // extern "C++"
