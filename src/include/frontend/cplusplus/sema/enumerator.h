/*
 * sema/enumerator.h: [dcl.enum]: enumerators.
 */
#include "frontend/cplusplus/sema.h"

#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_H

namespace cplusplus::sema
{

inline uint64_t Enumerator::value() const
{
    return entity().value;
}
inline Constness Enumerator::usable() const
{
    return entity().usable;
}

/* what records an enumerator's declaration ([dcl.enum]/2): made with a new
   enumerator, or the one an enumeration's closing brace gives its type */
class EnumeratorDeclaration : public Declaring<Enumerator>
{
  public:
    /* the value, in the type of its enumerator-definition, and whether it
       is known */
    void declare_value(uint64_t value, Constness usable) const
    {
        record().value = value;
        record().usable = usable;
    }
    /* [dcl.enum]/5: the value again, in the underlying type */
    void wrap_value(uint64_t value) const
    {
        record().value = value;
    }

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};

} // namespace cplusplus::sema

namespace cplusplus
{

inline sema::EnumeratorDeclaration
SemanticAnalysis::new_enumerator(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Enumerator, name, scope)};
}
inline sema::EnumeratorDeclaration
SemanticAnalysis::declaring(sema::Enumerator enumerator)
{
    return {*this, enumerator.index()};
}

VCC_HANDLE_OF(Enumerator, enumerator, x.kind == Entity::Kind::Enumerator)

} // namespace cplusplus

#endif
