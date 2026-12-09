/* symbol-rules.cpp: when an entity has a symbol and which structor variant a use names, from the analysis alone (symbol-rules.h) */
#include "frontend/cplusplus/symbol-rules.h"
#include "frontend/cplusplus/symbol-linkage.h"

namespace cplusplus
{

SymbolRefusal symbol_refusal_early(const SemanticAnalysis &analysis,
                                   EntityIndex e, bool declaring, bool made)
{
    const Entity &x = analysis.entity_table[e];
    if (x.details().unsupported_body && !declaring)
        return SymbolRefusal::UnsupportedBody;
    if (x.kind == Entity::Kind::Variable && x.automatic && !x.defined &&
        !declaring && !made)
        return SymbolRefusal::AggregateMemberInitializer;
    if (x.member_body_deferred && !declaring &&
        analysis.explicitly_instantiated(e) !=
            EntityDetails::InstantiationKind::Declaration)
        return SymbolRefusal::DeferredMemberBody;
    return SymbolRefusal::None;
}

SymbolRefusal symbol_refusal_entity(const SemanticAnalysis &analysis,
                                    EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    if (x.kind != Entity::Kind::Function && x.kind != Entity::Kind::Variable)
        return SymbolRefusal::NotFunctionOrVariable;
    if (x.kind == Entity::Kind::Function && x.deleted)
        return SymbolRefusal::DeletedFunction;
    if (x.kind == Entity::Kind::Variable && x.nonstatic_member)
        return SymbolRefusal::NonstaticDataMember;
    return SymbolRefusal::None;
}

bool structor_with_virtual_bases(const SemanticAnalysis &analysis,
                                 EntityIndex e)
{
    const Entity &x = analysis.entity_table[e];
    return x.special != Entity::SpecialMember::None &&
           analysis.entity_table[x.enclosing].details().virtual_base_count;
}

int structor_variant_used(const SemanticAnalysis &analysis, EntityIndex e,
                          int variant, bool aliases)
{
    const Entity &x = analysis.entity_table[e];
    if (variant == 1 && x.special != Entity::SpecialMember::None &&
        !x.inline_ && aliases && !structor_with_virtual_bases(analysis, e) &&
        symbol_linkage_of(analysis, e).storage == SymbolStorage::Local)
        return 2;
    return variant;
}

} // namespace cplusplus
