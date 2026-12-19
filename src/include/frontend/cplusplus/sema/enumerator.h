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
    /* its value in its enumeration's underlying type ([dcl.enum]/2),
       unusable after an initializer analysis refused ([expr.const]/4) */
    uint64_t value() const;
    Constness usable() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

/* an enumerator being declared */
class EnumeratorDeclaration : public Declaring<Enumerator>
{
  public:
    void declare_value(uint64_t value, Constness usable) const;

  private:
    friend class cplusplus::SemanticAnalysis;
    using Declaring::Declaring;
};
inline uint64_t Enumerator::value() const
{
    return entity().value;
}
inline Constness Enumerator::usable() const
{
    return entity().usable;
}
inline void EnumeratorDeclaration::declare_value(uint64_t value,
                                                 Constness usable) const
{
    record().value = value;
    record().usable = usable;
}

} // namespace cplusplus::sema

namespace cplusplus
{
inline sema::EnumeratorDeclaration
SemanticAnalysis::new_enumerator(uint32_t name, sema::Scope scope)
{
    return {*this, entity_table.make(Entity::Kind::Enumerator, name, scope)};
}
inline sema::EnumeratorDeclaration
SemanticAnalysis::declaration_of(sema::Enumerator e)
{
    return {*this, e.index()};
}

VCC_HANDLE_OF(Enumerator, enumerator, x.kind == Entity::Kind::Enumerator)

} // namespace cplusplus

#endif
