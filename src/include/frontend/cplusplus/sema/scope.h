/*
 * sema/scope.h: [basic.scope]: the definitions of sema/scope-type.h.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_H

namespace cplusplus::sema
{

inline uint32_t Scope::name(const SemanticAnalysis &analysis) const
{
    if (global())
        return 0;
    return entity(analysis).name;
}
inline Scope Scope::parent(const SemanticAnalysis &analysis) const
{
    if (global())
        return *this;
    return analysis.scope_at(entity(analysis).enclosing);
}
inline Entity &ScopeDeclaration::record() const
{
    return writer->entity_table[index()];
}
inline bool Scope::namespace_scope(const SemanticAnalysis &analysis) const
{
    return global() || entity(analysis).kind == Entity::Kind::NamespaceEntity;
}
inline bool Scope::class_scope(const SemanticAnalysis &analysis) const
{
    return !global() && entity(analysis).kind == Entity::Kind::ClassType;
}
inline Scope Scope::innermost_namespace(const SemanticAnalysis &analysis) const
{
    Scope at = *this;
    while (!at.namespace_scope(analysis))
        at = at.parent(analysis);
    return at;
}
inline bool Scope::inline_namespace(const SemanticAnalysis &analysis) const
{
    return !global() && namespace_scope(analysis) && entity(analysis).inline_;
}
inline Scope
Scope::outside_inline_namespaces(const SemanticAnalysis &analysis) const
{
    Scope at = *this;
    while (at.inline_namespace(analysis))
        at = at.parent(analysis);
    return at;
}
inline bool Scope::encloses(const SemanticAnalysis &analysis, Scope inner) const
{
    for (;; inner = inner.parent(analysis)) {
        if (inner == *this)
            return true;
        if (inner.global())
            return false;
    }
}
inline bool
Scope::within_unnamed_namespace(const SemanticAnalysis &analysis) const
{
    for (Scope at = *this; !at.global(); at = at.parent(analysis))
        if (at.namespace_scope(analysis) && !at.name(analysis))
            return true;
    return false;
}
inline void ScopeDeclaration::declare_parameter_scope() const
{
    record().parameter_scope = true;
}
inline void ScopeDeclaration::declare_template_scope() const
{
    record().template_scope = true;
}

} // namespace cplusplus::sema

namespace cplusplus
{

inline Optional<sema::Scope> SemanticAnalysis::as_scope(EntityIndex e) const
{
    if (!e)
        return sema::Scope(sema::indexed, e);
    switch (entity_table[e].kind) {
    case Entity::Kind::NamespaceEntity:
    case Entity::Kind::ClassType:
    case Entity::Kind::Enumeration:
    case Entity::Kind::Function:
    case Entity::Kind::BlockScope:
        return sema::Scope(sema::indexed, e);
    default:
        return {};
    }
}
inline sema::ScopeDeclaration
SemanticAnalysis::new_block_scope(sema::Scope outer)
{
    return {*this, entity_table.make(Entity::Kind::BlockScope, 0, outer)};
}

} // namespace cplusplus

#endif
