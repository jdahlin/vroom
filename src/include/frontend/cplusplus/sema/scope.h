/*
 * sema/scope.h: [basic.scope]: the definitions of sema/scope-type.h.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_SCOPE_H

namespace cplusplus::sema
{

inline uint32_t Scope::name() const
{
    if (is_global())
        return 0;
    return entity().name;
}
inline Scope Scope::parent() const
{
    if (is_global())
        return *this;
    const SemanticAnalysis &analysis = current_analysis();
    return analysis.entity_table[id].enclosing;
}
inline Entity &ScopeDeclaration::record() const
{
    return writer->entity_table[index()];
}
inline Optional<Declared> Scope::bound(uint32_t name) const
{
    return current_analysis().declared_or_none(
        current_analysis().entity_table.find(index(), name));
}
inline Optional<NameBinding> Scope::binding(uint32_t name) const
{
    const Optional<Declared> held = bound(name);
    if (!held)
        return {};
    const bool by_using = bound_by_using(name);
    Access access = held->access();
    if (by_using)
        current_analysis().entity_table.bound_by_using_access(index(), name,
                                                              access);
    /* [basic.scope.hiding]/2: a hider declared here keeps the type name it
       hides; one a using-declaration introduced has it recorded beside
       (using_hidden_types) */
    Optional<Declared> hidden = {};
    bool hider = false;
    if (held->enclosing() == *this && held->hides_type_name()) {
        hider = true;
        hidden = held->hidden_type();
    } else {
        hidden = current_analysis().using_hidden_type_of(*this, name);
        hider = static_cast<bool>(hidden);
    }
    return NameBinding(*this, held.value(), hider, hidden, access, by_using);
}
inline PriorDeclaration Scope::prior_declaration(uint32_t name) const
{
    PriorDeclaration found;
    const Optional<NameBinding> held = binding(name);
    if (!held)
        return found;
    found.type_name = held->declaration();
    if (held->hides_type_name()) {
        found.hider = held->declaration();
        found.type_name = held->hidden_type();
    } else if (held->introduced_by_using() &&
               held->declaration().hides_type_name()) {
        /* a variable, function or enumerator a using-declaration brought
           here hides the class or enumeration declared next
           ([basic.scope.hiding]/2) */
        found.hider = held->declaration();
        found.type_name = {};
    }
    return found;
}
inline Optional<Declared> Scope::hideable_type_name(uint32_t name) const
{
    const Optional<Declared> held = bound(name);
    if (held && held->enclosing() == *this &&
        held->names_class_or_enumeration() && !bound_by_using(name))
        return held;
    return {};
}
inline Optional<Declared> Scope::find(uint32_t name, LookupFilter filter) const
{
    return current_analysis().declared_in(*this, name, filter);
}
inline bool Scope::bound_by_using(uint32_t name) const
{
    return current_analysis().entity_table.bound_by_using(index(), name);
}
inline bool Scope::namespace_scope() const
{
    return is_global() || entity().kind == Entity::Kind::NamespaceEntity;
}
inline bool Scope::class_scope() const
{
    return !is_global() && entity().kind == Entity::Kind::ClassType;
}
inline Scope Scope::innermost_namespace() const
{
    Scope at = *this;
    while (!at.namespace_scope())
        at = at.parent();
    return at;
}
inline bool Scope::inline_namespace() const
{
    return !is_global() && namespace_scope() && entity().inline_;
}
inline Scope Scope::outside_inline_namespaces() const
{
    Scope at = *this;
    while (at.inline_namespace())
        at = at.parent();
    return at;
}
inline bool Scope::encloses(Scope inner) const
{
    for (;; inner = inner.parent()) {
        if (inner == *this)
            return true;
        if (inner.is_global())
            return false;
    }
}
inline bool Scope::within_unnamed_namespace() const
{
    for (Scope at = *this; !at.is_global(); at = at.parent())
        if (at.namespace_scope() && !at.name())
            return true;
    return false;
}
inline void ScopeDeclaration::declare_parameter_scope() const
{
    record().parameter_scope = true;
}
inline void ScopeDeclaration::declare_unknown_names(const char *subclause) const
{
    record().unknown_names = true;
    if (!entity().details().unknown_because[0])
        writer->entity_table.set(record(), &EntityDetails::unknown_because,
                                 subclause);
}
inline void ScopeDeclaration::declare_block_scope(EntityIndex conflicts,
                                                  bool parameters) const
{
    record().conflicts = conflicts;
    record().parameter_scope = parameters;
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
