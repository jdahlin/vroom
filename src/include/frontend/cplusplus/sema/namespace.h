/*
 * sema/namespace.h: [basic.namespace]: namespaces.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_NAMESPACE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_NAMESPACE_H

namespace cplusplus::sema
{

/* [basic.namespace] */
class Namespace : public Declared
{
  public:
    Namespace() = default;
    friend bool operator==(Namespace a, Namespace b)
    {
        return a.id == b.id;
    }
    /* [namespace.def]/7 */
    bool inline_namespace() const;
    /* [basic.scope]: a namespace is a scope */
    operator Scope() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

class NamespaceDeclaration : public Declaring<Namespace>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline bool Namespace::inline_namespace() const
{
    return entity().inline_;
}
inline Namespace::operator Scope() const
{
    return {*analysis, id};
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

VCC_HANDLE_OF(Namespace, namespace, x.kind == Entity::Kind::NamespaceEntity)
#undef VCC_HANDLE_OF

inline sema::NamespaceDeclaration
SemanticAnalysis::new_namespace(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::NamespaceEntity, name, scope)};
}

} // namespace cplusplus

#endif
