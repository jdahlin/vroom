/*
 * sema/structured-binding.h: [dcl.struct.bind]: structured bindings.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_STRUCTURED_BINDING_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_STRUCTURED_BINDING_H

namespace cplusplus::sema
{

/* [dcl.struct.bind]: one name of a structured binding */
class StructuredBinding : public Declared
{
  public:
    StructuredBinding() = default;
    friend bool operator==(StructuredBinding a, StructuredBinding b)
    {
        return a.id == b.id;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

class StructuredBindingDeclaration : public Declaring<StructuredBinding>
{
  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(StructuredBinding, structured_binding,
              x.kind == Entity::Kind::StructuredBinding)

inline sema::StructuredBindingDeclaration
SemanticAnalysis::new_structured_binding(uint32_t name, sema::Scope scope)
{
    return {*this,
            entity_table.make(Entity::Kind::StructuredBinding, name, scope)};
}

} // namespace cplusplus

#endif
