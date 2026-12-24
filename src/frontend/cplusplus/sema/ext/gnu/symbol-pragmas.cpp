/*
 * symbol-pragmas.cpp: [ext:gnu_pragmas] the pragmas that ask something of
 * the symbols of declarations written elsewhere: #pragma weak and
 * redefine_extname (GCC manual, Weak Pragmas and Symbol-Renaming Pragmas),
 * and #pragma GCC visibility's part of the analysis.
 *
 * [impl.clang]: a pragma applies to what its name finds in the global
 * namespace where it is written, whatever its language linkage; when that is
 * nothing, to the entity with C language linkage declared later.
 */
#include "../../../cplusplus-internal.h"
#include "../../../../../include/frontend/cplusplus/sema.h"

namespace cplusplus
{

GnuFlags SemanticAnalysis::pragma_visibility(TokenIndex i) const
{
    switch (tokens.visibility_pragma_at(i)) {
    case PragmaVisibility::None:
        break;
    case PragmaVisibility::Default:
        return GnuFlag::DefaultVisibility;
    case PragmaVisibility::Protected:
        return GnuFlag::ProtectedVisibility;
    case PragmaVisibility::Hidden:
        return GnuFlag::HiddenVisibility;
    }
    return {};
}

void SemanticAnalysis::apply_symbol_pragmas(size_t count)
{
    uint32_t made = entity_table.size();
    if (!symbol_pragmas_waiting.empty())
        for (uint32_t i = symbol_pragma_entities; i < made; i++)
            if (symbol_pragmas_waiting.wait_for(
                    entity_table[EntityIndex{i}].name))
                if (auto e = declared_or_none(EntityIndex{i}))
                    apply_waiting_symbol_pragmas(*e);
    symbol_pragma_entities = made;
    for (; symbol_pragmas_read < count; symbol_pragmas_read++) {
        const SymbolPragma p = tokens.files.symbol_pragmas[symbol_pragmas_read];
        if (!apply_symbol_pragma(p))
            symbol_pragmas_waiting.append(p);
    }
}

static bool function_or_variable(const Entity &x)
{
    return x.kind == Entity::Kind::Function || x.kind == Entity::Kind::Variable;
}

void SemanticAnalysis::apply_waiting_symbol_pragmas(sema::Declared e)
{
    const Entity &x = e.entity();
    if (!function_or_variable(x))
        return;
    uint32_t name = x.name;
    bool applied = false;
    for (const SymbolPragma &p : symbol_pragmas_waiting) {
        if (p.subject() != name)
            continue;
        /* (redefine_extname of another entity of its name is reported) */
        if (!x.c_language_linkage && (p.weak || !x.enclosing.is_global()))
            continue;
        applied = true;
        if (p.weak)
            apply_weak_pragma(p, e);
        else
            apply_extname_pragma(p, e);
    }
    if (applied)
        symbol_pragmas_waiting.remove(name);
}

bool SemanticAnalysis::apply_symbol_pragma(const SymbolPragma &pragma)
{
    Optional<sema::Declared> found =
        declared_or_none(entity_table.find(EntityIndex{0}, pragma.subject()));
    if (!found || !function_or_variable(found->entity()) ||
        found->entity().details().next_overload)
        return false;
    /* (one defined before the pragma is emitted as it was) */
    bool emitted = found->entity().defined;
    if (!pragma.weak && !(emitted && found->entity().c_language_linkage))
        apply_extname_pragma(pragma, *found);
    else if (pragma.weak && (pragma.other || !emitted))
        apply_weak_pragma(pragma, *found);
    return true;
}

void SemanticAnalysis::apply_weak_pragma(const SymbolPragma &pragma,
                                         sema::Declared e)
{
    if (pragma.other) {
        size_t length = 0;
        const char *name =
            tokens.files.identifiers.spelling(pragma.name - 1, &length);
        diagnostics.issue(DiagnosticId::PragmaWeakAliasNotSupported, pragma.at)
            .text(name, length);
        return;
    }
    if (e.entity().linkage_of_name == Entity::Linkage::Internal) {
        diagnostics.issue(DiagnosticId::AttributeWeakStatic, pragma.at);
        return;
    }
    entity_table[e].gnu_flags |= GnuFlag::Weak;
}

void SemanticAnalysis::apply_extname_pragma(const SymbolPragma &pragma,
                                            sema::Declared e)
{
    const Entity &x = e.entity();
    size_t length = 0;
    if (!x.c_language_linkage ||
        x.linkage_of_name == Entity::Linkage::Internal) {
        const char *name =
            tokens.files.identifiers.spelling(pragma.name - 1, &length);
        int variable = x.kind == Entity::Kind::Variable;
        (diagnostics.issue(DiagnosticId::RedefineExtnameNotApplied, pragma.at)
         << variable)
            .text(name, length);
        return;
    }
    /* (an asm label or an earlier pragma named it already) */
    if (x.details().asm_label || x.details().external_name)
        return;
    entity_table.set(entity_table[e], &EntityDetails::external_name,
                     pragma.other);
}

} // namespace cplusplus
