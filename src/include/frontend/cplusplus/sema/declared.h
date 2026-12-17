/*
 * sema/declared.h: the inline definitions of sema/declared-type.h and of the
 * ways the analysis makes its handles.  Included by sema.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H

#include "frontend/cplusplus/sema.h"

namespace cplusplus::sema
{

inline const Entity &Declared::entity() const
{
    return analysis->entity_table[id];
}
inline uint32_t Declared::name() const
{
    return entity().name;
}
inline EntityIndex Declared::enclosing() const
{
    return entity().enclosing;
}
inline QualifiedType Declared::type() const
{
    return entity().type;
}
inline Access Declared::access() const
{
    return entity().access;
}
inline bool Declared::defined() const
{
    return entity().defined;
}
inline bool Function::member() const
{
    return enclosing() &&
           analysis->entity_table[enclosing()].kind == Entity::Kind::ClassType;
}
inline bool Function::nonstatic_member() const
{
    return entity().nonstatic_member;
}
inline bool Function::constructor() const
{
    return entity().special == Entity::SpecialMember::Constructor;
}
inline bool Function::destructor() const
{
    return entity().special == Entity::SpecialMember::Destructor;
}
inline bool Function::deleted() const
{
    return entity().deleted;
}
inline bool Function::defaulted() const
{
    return entity().defaulted;
}
inline bool Variable::static_member() const
{
    return enclosing() &&
           analysis->entity_table[enclosing()].kind == Entity::Kind::ClassType;
}
inline bool Variable::parameter() const
{
    return enclosing() && analysis->entity_table[enclosing()].parameter_scope;
}
inline bool Field::bit_field() const
{
    return entity().bit_field;
}
inline bool Field::mutable_member() const
{
    return entity().mutable_member;
}

} // namespace cplusplus::sema

namespace cplusplus
{

#define VCC_HANDLE_OF(Name, lower, condition)                                  \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(EntityIndex e)    \
        const                                                                  \
    {                                                                          \
        if (!e)                                                                \
            return {};                                                         \
        const Entity &x = entity_table[e];                                     \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(*this, e);                                           \
    }                                                                          \
    inline sema::Name SemanticAnalysis::lower##_of(EntityIndex e) const        \
    {                                                                          \
        return as_##lower(e).value();                                          \
    }

VCC_HANDLE_OF(Function, function, x.kind == Entity::Kind::Function)
VCC_HANDLE_OF(Variable, variable,
              x.kind == Entity::Kind::Variable && !x.nonstatic_member)
VCC_HANDLE_OF(Field, field,
              x.kind == Entity::Kind::Variable && x.nonstatic_member)
VCC_HANDLE_OF(Typedef, typedef, x.kind == Entity::Kind::TypedefName)
VCC_HANDLE_OF(Namespace, namespace, x.kind == Entity::Kind::NamespaceEntity)
#undef VCC_HANDLE_OF

inline sema::Function SemanticAnalysis::new_function(uint32_t name,
                                                     EntityIndex scope)
{
    return {*this, entity_table.make(Entity::Kind::Function, name, scope)};
}
inline sema::Variable SemanticAnalysis::new_variable(uint32_t name,
                                                     EntityIndex scope)
{
    return {*this, entity_table.make(Entity::Kind::Variable, name, scope)};
}
inline sema::Typedef SemanticAnalysis::new_typedef(uint32_t name,
                                                   EntityIndex scope)
{
    return {*this, entity_table.make(Entity::Kind::TypedefName, name, scope)};
}
inline sema::Namespace SemanticAnalysis::new_namespace(uint32_t name,
                                                       EntityIndex scope)
{
    return {*this,
            entity_table.make(Entity::Kind::NamespaceEntity, name, scope)};
}
inline sema::Scope SemanticAnalysis::new_block_scope(EntityIndex outer)
{
    return {*this, entity_table.make(Entity::Kind::BlockScope, 0, outer)};
}

} // namespace cplusplus

#endif
