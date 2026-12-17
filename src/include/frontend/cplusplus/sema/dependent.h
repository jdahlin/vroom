/*
 * sema/dependent.h: [temp.dep]: the dependent entities.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_DEPENDENT_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_DEPENDENT_H

namespace cplusplus::sema
{

/* [temp.res]: typename Q::name with Q dependent (no entity
   of the standard's) */
class DependentMember : public Declared
{
  public:
    DependentMember() = default;
    friend bool operator==(DependentMember a, DependentMember b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [ext:clang_type_traits]: a transformation of a dependent type */
class TypeTransformation : public Declared
{
  public:
    TypeTransformation() = default;
    friend bool operator==(TypeTransformation a, TypeTransformation b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [temp.dep.constexpr]: a value-dependent template argument */
class DependentValue : public Declared
{
  public:
    DependentValue() = default;
    friend bool operator==(DependentValue a, DependentValue b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* [temp.dep.type]: a dependent type known only as written */
class DependentWritten : public Declared
{
  public:
    DependentWritten() = default;
    friend bool operator==(DependentWritten a, DependentWritten b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

class DependentValueDeclaration : public Declaring<DependentValue>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

class DependentWrittenDeclaration : public Declaring<DependentWritten>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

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

VCC_HANDLE_OF(DependentMember, dependent_member,
              x.kind == Entity::Kind::DependentMember)
VCC_HANDLE_OF(TypeTransformation, type_transformation,
              x.kind == Entity::Kind::TypeTransformation)
VCC_HANDLE_OF(DependentValue, dependent_value,
              x.kind == Entity::Kind::DependentValue)
VCC_HANDLE_OF(DependentWritten, dependent_written,
              x.kind == Entity::Kind::DependentWritten)
#undef VCC_HANDLE_OF

inline sema::DependentValueDeclaration
SemanticAnalysis::new_dependent_value(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::DependentValue, name, scope)};
}
inline sema::DependentWrittenDeclaration
SemanticAnalysis::new_dependent_written(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::DependentWritten, name, scope)};
}

} // namespace cplusplus

#endif
