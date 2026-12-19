/*
 * sema/handle-functions.h: the analysis's functions that hand out handles,
 * defined after every kind of handle is.  sema.h includes it.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_HANDLE_FUNCTIONS_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_HANDLE_FUNCTIONS_H

namespace cplusplus
{

struct InheritedCall {
    EntityIndex base = 0;
    sema::Function constructor;
    const OwnedArray<sema::Variable> &parameters;
};

inline Optional<sema::Function>
SemanticAnalysis::function_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return function_of(e);
}
inline Optional<sema::Variable>
SemanticAnalysis::variable_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return variable_of(e);
}
inline Optional<sema::Field>
SemanticAnalysis::field_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return field_of(e);
}
inline Optional<sema::TemplateName>
SemanticAnalysis::template_name_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return template_name_of(e);
}
inline Optional<sema::Declared>
SemanticAnalysis::declared_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return declared_of(e);
}
inline Optional<sema::Function>
SemanticAnalysis::destructor_of(sema::Class c) const
{
    const EntityDetails &d = entity_table[c].details();
    if (d.destructor)
        return function_or_none(d.destructor);
    return function_or_none(d.uncalled_destructor);
}
inline bool SemanticAnalysis::destructor_inaccessible(sema::Class c) const
{
    return destructor_of(c) &&
           !accessible(declared_of(index_of(destructor_of(c))), c);
}
inline sema::DeclaredDeclaration
SemanticAnalysis::declaration_of(sema::Declared d)
{
    return {*this, d.index()};
}
inline sema::ScopeDeclaration SemanticAnalysis::declaration_of(sema::Scope s)
{
    return {*this, s.index()};
}
inline sema::DeclaredDeclaration
SemanticAnalysis::new_held_name(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::None, name, scope)};
}

inline sema::DeclaredDeclaration SemanticAnalysis::new_entity(Entity::Kind kind,
                                                              uint32_t name,
                                                              sema::Scope scope)
{
    return {*this, entity_table.make(kind, name, scope)};
}

inline void SemanticAnalysis::bind_name(sema::Scope scope, uint32_t name,
                                        sema::Declared e,
                                        bool by_using_declaration,
                                        Access using_access)
{
    entity_table.bind(scope, name, e, by_using_declaration, using_access);
}
inline sema::Scope SemanticAnalysis::scope_at(sema::Declared d) const
{
    return {sema::indexed, EntityIndex(d)};
}

inline sema::Declared SemanticAnalysis::declared_of(EntityIndex e) const
{
    VCHECK(e);
    return {sema::indexed, e};
}
inline Optional<sema::Pack> SemanticAnalysis::pack_or_none(EntityIndex e) const
{
    if (!e)
        return {};
    return pack_of(e);
}

} // namespace cplusplus

#endif
