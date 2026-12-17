/*
 * sema/declared.h: the inline definitions of sema/declared-type.h.  Included
 * by sema.h.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DECLARED_H

namespace cplusplus::sema
{

inline const Entity &Node::entity(const SemanticAnalysis &analysis) const
{
    return analysis.entity_table[id];
}
inline uint32_t Declared::name(const SemanticAnalysis &analysis) const
{
    return entity(analysis).name;
}
inline Scope Declared::enclosing(const SemanticAnalysis &analysis) const
{
    return analysis.scope_at(entity(analysis).enclosing);
}
inline QualifiedType Declared::type(const SemanticAnalysis &analysis) const
{
    return entity(analysis).type;
}
inline Access Declared::access(const SemanticAnalysis &analysis) const
{
    return entity(analysis).access;
}
inline bool Declared::defined(const SemanticAnalysis &analysis) const
{
    return entity(analysis).defined;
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
template <typename Handle> inline void Declaring<Handle>::define() const
{
    this->record().defined = true;
}

} // namespace cplusplus::sema

/* the as_X and X_of of a kind of declaration, in that kind's header */
#define VCC_HANDLE_OF(Name, lower, condition)                                  \
    inline Optional<sema::Name> SemanticAnalysis::as_##lower(EntityIndex e)    \
        const                                                                  \
    {                                                                          \
        if (!e)                                                                \
            return {};                                                         \
        const Entity &x = entity_table[e];                                     \
        if (!(condition))                                                      \
            return {};                                                         \
        return sema::Name(sema::indexed, e);                                   \
    }                                                                          \
    inline sema::Name SemanticAnalysis::lower##_of(EntityIndex e) const        \
    {                                                                          \
        return as_##lower(e).value();                                          \
    }

#endif
