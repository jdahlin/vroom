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
    bool inline_namespace(const SemanticAnalysis &analysis) const;
    /* [basic.scope]: a namespace is a scope */
    operator Scope() const;
    /* [basic.scope]: the scope it introduces */
    Scope scope(const SemanticAnalysis &analysis) const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

class NamespaceDeclaration : public Declaring<Namespace>
{
  public:
    /* [namespace.def]: an inline namespace */
    void declare_inline() const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

inline bool Namespace::inline_namespace(const SemanticAnalysis &analysis) const
{
    return entity(analysis).inline_;
}
inline Scope Namespace::scope(const SemanticAnalysis &analysis) const
{
    return analysis.scope_at(id);
}
inline Namespace::operator Scope() const
{
    return {sema::indexed, id};
}

inline void NamespaceDeclaration::declare_inline() const
{
    record().inline_ = true;
}

} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(Namespace, namespace, x.kind == Entity::Kind::NamespaceEntity)

inline sema::NamespaceDeclaration
SemanticAnalysis::new_namespace(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::NamespaceEntity, name, scope)};
}

} // namespace cplusplus

#endif
