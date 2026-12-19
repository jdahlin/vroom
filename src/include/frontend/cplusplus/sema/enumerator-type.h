/*
 * sema/enumerator-type.h: the handle sema::Enumerator ([dcl.enum]), complete
 * above semantic_analysis.  Included by sema.h; inline definitions in
 * sema/enumerator.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_TYPE_H

namespace cplusplus::sema
{

/* [dcl.enum]/2: an enumerator, a constant declared in an enumerator-list */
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
    uint64_t value() const;
    Constness usable() const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class EnumerationDefinition;
};

} // namespace cplusplus::sema

#endif
