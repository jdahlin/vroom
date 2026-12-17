/*
 * sema/entity-ref.h: narrowing an sema::EntityRef, after every kind of
 * handle is defined.  sema.h includes it.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENTITY_REF_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENTITY_REF_H

namespace cplusplus::sema
{

inline Optional<Class> EntityRef::as_class() const
{
    if (!id)
        return {};
    return analysis->as_class(id);
}
inline Optional<Function> EntityRef::as_function() const
{
    if (!id)
        return {};
    return analysis->as_function(id);
}
inline Optional<Variable> EntityRef::as_variable() const
{
    if (!id)
        return {};
    return analysis->as_variable(id);
}
inline Optional<Scope> EntityRef::as_scope() const
{
    if (!id)
        return {};
    switch (entity().kind) {
    case Entity::Kind::NamespaceEntity:
    case Entity::Kind::ClassType:
    case Entity::Kind::Enumeration:
    case Entity::Kind::Function:
    case Entity::Kind::BlockScope:
        return analysis->scope_at(id);
    default:
        return {};
    }
}

} // namespace cplusplus::sema

namespace cplusplus
{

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
inline Optional<sema::Function>
SemanticAnalysis::destructor_of(EntityIndex c) const
{
    const EntityDetails &d = entity_table[c].details();
    if (d.destructor)
        return function_or_none(d.destructor);
    return function_or_none(d.uncalled_destructor);
}
inline bool SemanticAnalysis::destructor_inaccessible(EntityIndex c) const
{
    return destructor_of(c) &&
           !accessible(entity_ref(destructor_of(c)), class_or_none(c));
}

} // namespace cplusplus

#endif
