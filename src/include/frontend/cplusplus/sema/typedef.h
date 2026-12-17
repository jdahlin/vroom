/*
 * sema/typedef.h: [dcl.typedef]: typedef-names and aliases.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_TYPEDEF_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_TYPEDEF_H

namespace cplusplus::sema
{

/* [dcl.typedef]: a typedef-name or alias */
class Typedef : public Declared
{
  public:
    Typedef() = default;
    friend bool operator==(Typedef a, Typedef b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

class TypedefDeclaration : public Declaring<Typedef>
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

VCC_HANDLE_OF(Typedef, typedef, x.kind == Entity::Kind::TypedefName)
#undef VCC_HANDLE_OF

inline sema::TypedefDeclaration SemanticAnalysis::new_typedef(uint32_t name,
                                                              sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::TypedefName, name, scope)};
}

} // namespace cplusplus

#endif
