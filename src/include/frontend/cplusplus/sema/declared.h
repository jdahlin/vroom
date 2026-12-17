/*
 * sema/declared.h: the inline definitions of sema/declared-type.h.  Included
 * by sema.h.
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
inline Scope Declared::enclosing() const
{
    return analysis->scope_at(entity().enclosing);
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
template <typename Handle> inline Entity &Declaring<Handle>::record() const
{
    return writer->entity_table[this->id];
}
template <typename Handle>
inline void Declaring<Handle>::declare_type(QualifiedType declared) const
{
    this->record().type = declared;
}
template <typename Handle>
inline void Declaring<Handle>::declare_access(Access declared) const
{
    this->record().access = declared;
}
template <typename Handle>
inline void Declaring<Handle>::declare_linkage(Entity::Linkage declared) const
{
    this->record().linkage_of_name = declared;
}
template <typename Handle> inline void Declaring<Handle>::declare_inline() const
{
    this->record().inline_ = true;
}
template <typename Handle>
inline void Declaring<Handle>::declare_constexpr(bool immediate) const
{
    this->record().constexpr_ = true;
    this->record().immediate = immediate;
}
template <typename Handle> inline void Declaring<Handle>::define() const
{
    this->record().defined = true;
}

} // namespace cplusplus::sema

#endif
