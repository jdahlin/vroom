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
    /* [dcl.enum]/5: the enumeration it belongs to, once the closing brace of
       its enumerator-list has given it that type; none in the list, where it
       has the type of its value, and after a definition analysis gave up in
       (sema/enum.h) */
    Optional<Enumeration> enumeration() const;
    /* [namespace.udecl]/9: whether other is this enumerator, or the one of
       the same enumeration another entity holds (an explicit specialization's
       member enumeration) (sema/enum.h) */
    bool is_same_constant_as(Declared other) const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
    friend class EnumerationDefinition;
};

} // namespace cplusplus::sema

#endif
