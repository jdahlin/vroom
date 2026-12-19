/*
 * sema/enumerator.h: [dcl.enum]: enumerators.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_H

namespace cplusplus::sema
{

/* [dcl.enum]: an enumerator */
class Enumerator : public Declared
{
  public:
    Enumerator() = default;
    friend bool operator==(Enumerator a, Enumerator b)
    {
        return a.id == b.id;
    }

    /* its value in its enumeration's underlying type ([dcl.enum]/2) and
       whether one is known (not after an initializer analysis refused) */
    uint64_t value() const
    {
        return entity().value;
    }
    Constness usable() const
    {
        return entity().usable;
    }

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

} // namespace cplusplus::sema

namespace cplusplus
{

VCC_HANDLE_OF(Enumerator, enumerator, x.kind == Entity::Kind::Enumerator)

} // namespace cplusplus

#endif
