/*
 * sema/enumerator-type.h: the handle sema::Enumerator ([dcl.enum]), complete
 * above semantic_analysis.  Included by sema.h; its accessors are in
 * sema/enumerator.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_ENUMERATOR_TYPE_H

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

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

} // namespace cplusplus::sema

#endif
