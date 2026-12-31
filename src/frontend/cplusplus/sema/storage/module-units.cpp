/*
 * module-units.cpp: see module-units.h.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <utility>

module cplusplus;

import :internal;
import :model;

extern "C++" {

namespace cplusplus::sema
{

void ModuleUnits::enter(ModuleUnitNumber unit, DeclarationIndex next)
{
    looking = unit;
    if (!runs.empty() && runs[runs.size() - 1].first == next)
        runs.resize(runs.size() - 1);
    if (runs.empty() || runs[runs.size() - 1].unit != unit)
        runs.append({.first = next, .unit = unit});
}

ModuleUnitNumber ModuleUnits::unit_of(DeclarationIndex declaration) const
{
    /* the last run that begins at or before it */
    size_t low = 0;
    size_t high = runs.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (declaration.precedes(runs[middle].first))
            high = middle;
        else
            low = middle + 1;
    }
    if (!low)
        return own_module_unit;
    return runs[low - 1].unit;
}

void ModuleUnits::enter_text(uint32_t first, ModuleUnitNumber unit,
                             bool attached)
{
    texts.append({.first = first, .unit = unit, .attached = attached});
}

ModuleUnits::Text ModuleUnits::text_at(uint32_t token) const
{
    size_t low = 0;
    size_t high = texts.size();
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (token < texts[middle].first)
            high = middle;
        else
            low = middle + 1;
    }
    if (!low)
        return {.first = 0, .unit = own_module_unit, .attached = false};
    return texts[low - 1];
}

void ModuleUnits::name(ModuleUnitNumber unit, Name module,
                       DeclarationIndex purview)
{
    while (modules.size() <= unit) {
        modules.append(none_value);
        purviews.append(none_value);
    }
    modules[unit] = module;
    purviews[unit] = purview;
}

bool ModuleUnits::in_purview(ModuleUnitNumber unit,
                             DeclarationIndex declaration) const
{
    if (unit >= purviews.size())
        return false;
    Optional<DeclarationIndex> first = purviews[unit];
    return first && !declaration.precedes(*first);
}

Optional<Name> ModuleUnits::module_of(ModuleUnitNumber unit) const
{
    if (unit >= modules.size())
        return none_value;
    return modules[unit];
}

bool ModuleUnits::same_module(ModuleUnitNumber a, ModuleUnitNumber b) const
{
    auto first = module_of(a);
    auto second = module_of(b);
    return first && second && *first == *second;
}

Optional<uint32_t> ModuleUnits::imported(ModuleUnitNumber importer,
                                         ModuleUnitNumber unit) const
{
    for (uint32_t i = 0; i < imports.size(); i++)
        if (imports[i].importer == importer && imports[i].unit == unit)
            return i;
    return none_value;
}

void ModuleUnits::add(Import made)
{
    if (auto known = imported(made.importer, made.unit)) {
        Import &before = imports[*known];
        before.exported = before.exported || made.exported;
        before.direct = before.direct || made.direct;
        return;
    }
    imports.append(made);
}

Optional<ModuleUnitNumber> ModuleUnits::direct_import(ModuleUnitNumber importer,
                                                      uint32_t &next) const
{
    while (next < imports.size()) {
        const Import &one = imports[next++];
        if (one.importer == importer && one.direct)
            return one.unit;
    }
    return none_value;
}

/* [module.import]/7: importing a unit imports "all translation units imported
   by exported module-import-declarations" in it, and in a unit of the same
   module all that it imports; each unit's list has those already */
void ModuleUnits::import(ModuleUnitNumber importer, ModuleUnitNumber unit,
                         bool exported)
{
    add({.importer = importer,
         .unit = unit,
         .exported = exported,
         .direct = true});
    uint32_t count = imports.size();
    for (uint32_t i = 0; i < count; i++) {
        Import through = imports[i];
        if (through.importer == unit && through.unit != importer &&
            (through.exported || same_module(importer, unit)))
            add({.importer = importer,
                 .unit = through.unit,
                 .exported = exported && through.exported,
                 .direct = false});
    }
}

ModuleUnits::Sight ModuleUnits::sight(ModuleUnitNumber from,
                                      ModuleUnitNumber of) const
{
    if (!imported(from, of))
        return Sight::None;
    if (same_module(from, of))
        return Sight::SameModule;
    return Sight::Exported;
}

void ModuleUnits::share(DeclarationIndex declaration, ModuleUnitNumber unit,
                        bool exported)
{
    bool first =
        shared.try_emplace({.declaration = declaration, .unit = unit}, true)
            .second;
    /* (once more only for the export) */
    if (unit >= purviews.size() || !purviews[unit] || (!first && !exported))
        return;
    uint32_t entry = purview_shares.size();
    purview_shares.append({.unit = unit, .exported = exported});
    auto [known, made] = purview_shared.try_emplace(declaration, entry);
    if (made)
        return;
    purview_shares[entry].next = known->second;
    known->second = entry;
}

bool ModuleUnits::is_shared_with_importer(DeclarationIndex declaration,
                                          ModuleUnitNumber from) const
{
    auto known = purview_shared.find(declaration);
    if (known == purview_shared.end())
        return false;
    for (Optional<uint32_t> at = known->second; at;
         at = purview_shares[*at].next) {
        const PurviewShare &share = purview_shares[*at];
        Sight seen = sight(from, share.unit);
        if (seen == Sight::SameModule ||
            (seen == Sight::Exported && share.exported))
            return true;
    }
    return false;
}

bool ModuleUnits::is_shared(DeclarationIndex declaration,
                            ModuleUnitNumber unit) const
{
    return shared.contains({.declaration = declaration, .unit = unit});
}

ModuleUnits::Repeated ModuleUnits::repeated(uint64_t digest)
{
    /* (units nest, so one goes on after another's: an importer's first copy
       is before the import or after it) */
    Optional<uint32_t> last;
    for (auto at = kept_in(common_first, digest); at; at = commons[*at].next) {
        const Common &known = commons[*at];
        last = at;
        if (!had.try_emplace({.entry = *at, .unit = looking}, true).second)
            continue;
        return {.entry = *at,
                .first = known.first,
                .end = known.end,
                .before = true};
    }
    uint32_t entry = commons.size();
    commons.append({});
    had.try_emplace({.entry = entry, .unit = looking}, true);
    if (last)
        commons[*last].next = entry;
    else
        common_first.try_emplace(digest, entry);
    return {.entry = entry};
}

Optional<uint32_t> ModuleUnits::alone_in_file(const Written &written)
{
    FileDeclarations &file =
        files.try_emplace(written.file, FileDeclarations{.unit = looking})
            .first->second;
    file.several = file.several || file.unit != looking;
    if (file.several)
        return none_value;
    uint32_t entry = commons.size();
    commons.append({.written = written});
    had.try_emplace({.entry = entry, .unit = looking}, true);
    if (file.last_waiting)
        commons[*file.last_waiting].next_waiting = entry;
    else
        file.first_waiting = entry;
    file.last_waiting = entry;
    return entry;
}

Optional<uint32_t> ModuleUnits::first_waiting(uint64_t file)
{
    FileDeclarations &of = files.find(file)->second;
    Optional<uint32_t> first = of.first_waiting;
    if (first)
        of.first_waiting = commons[*first].next_waiting;
    return first;
}

void ModuleUnits::digested(uint32_t entry, uint64_t digest)
{
    auto [known, made] = common_first.try_emplace(digest, entry);
    if (made)
        return;
    uint32_t last = known->second;
    while (commons[last].next)
        last = *commons[last].next;
    commons[last].next = entry;
}

void ModuleUnits::repeated_declares(uint32_t entry, DeclarationIndex first,
                                    DeclarationIndex end)
{
    commons[entry].first = first;
    commons[entry].end = end;
}

/* [basic.scope.namespace]/2: whether a lookup from `from` finds the
   declaration: of the unit's own, or "exported" by one that it imports, or
   there "declared after the module-declaration" of the same module, attached
   to it or, in a linkage-specification, not; a class's, function's or
   block's are found wherever that is */
bool Storage::seen_from(ModuleUnitNumber from, DeclarationIndex at) const
{
    const DeclarationRecord &declared = declarations[at];
    if (scopes[declared.scope].kind != ScopeKind::Namespace)
        return true;
    ModuleUnitNumber unit = module_units.unit_of(at);
    if (unit == from || module_units.is_shared(at, from) ||
        module_units.is_builtin(at))
        return true;
    if (declared.internal || scopes[declared.scope].unnamed)
        return false;
    /* (an unnamed namespace is its unit's) */
    if (declared.detail.kind() == DeclarationKind::Namespace &&
        declared.name == Name(0))
        return false;
    /* [basic.stc.dynamic]/2: declared implicitly in each */
    if (declared.detail.kind() == DeclarationKind::Function &&
        Function(*this, at).is_implicitly_declared_allocation())
        return true;
    /* ([namespace.def]/2: declared in several units it is one, and exported
       by any) */
    if (declared.detail.kind() == DeclarationKind::Namespace &&
        declared.exported)
        return true;
    if (module_units.is_shared_with_importer(at, from))
        return true;
    switch (module_units.sight(from, unit)) {
    case ModuleUnits::Sight::None:
        return false;
    case ModuleUnits::Sight::Exported:
        return declared.exported;
    case ModuleUnits::Sight::SameModule:
        return declared.exported || module_units.in_purview(unit, at);
    }
    return false;
}

} // namespace cplusplus::sema

} // extern "C++"
