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
    size_t kept = 0;
    for (const SymbolPragma &p : symbol_pragmas_waiting)
        if (!apply_symbol_pragma(p, false))
            symbol_pragmas_waiting[kept++] = p;
    symbol_pragmas_waiting.resize(kept);
    for (; symbol_pragmas_read < count; symbol_pragmas_read++) {
        const SymbolPragma p = tokens.files.symbol_pragmas[symbol_pragmas_read];
        if (!apply_symbol_pragma(p, true))
            symbol_pragmas_waiting.append(p);
    }
}

bool SemanticAnalysis::apply_symbol_pragma(const SymbolPragma &pragma,
                                           bool just_read)
{
    /* ("weak name = other" is of other, which name is an alias of) */
    uint32_t name = pragma.name;
    if (pragma.weak && pragma.other)
        name = pragma.other;
    Optional<sema::Declared> found;
    if (just_read || !pragma.weak) {
        found = declared_or_none(entity_table.find(EntityIndex{0}, name));
        if (found && ((found->entity().kind != Entity::Kind::Function &&
                       found->entity().kind != Entity::Kind::Variable) ||
                      found->entity().details().next_overload))
            found = none_value;
    }
    if (!found)
        found = c_linkage_entity(name, Entity::Kind::Function);
    if (!found)
        found = c_linkage_entity(name, Entity::Kind::Variable);
    if (!found)
        return false;
    if (!pragma.weak) {
        apply_extname_pragma(pragma, *found);
    } else if (!just_read || pragma.other || !found->entity().defined) {
        /* (one defined before the pragma is emitted as it was) */
        apply_weak_pragma(pragma, *found);
    }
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
