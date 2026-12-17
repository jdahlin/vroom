/*
 * sema/variable-type.h: the handle sema::Variable ([basic.pre]/6), complete above
 * semantic_analysis.  Included by sema.h; inline definitions in sema/variable.h.
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA_VARIABLE_TYPE_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA_VARIABLE_TYPE_H

namespace cplusplus::sema
{

/* [basic.pre]/6: a variable or a static data member */
class Variable : public Declared
{
  public:
    Variable() = default;
    friend bool operator==(Variable a, Variable b)
    {
        return a.id == b.id;
    }
    bool static_member(const SemanticAnalysis &analysis) const;
    /* [basic.scope.param]: it is a function's parameter */
    bool parameter(const SemanticAnalysis &analysis) const;

  protected:
    using Declared::Declared;

  private:
    friend class cplusplus::SemanticAnalysis;
};

} // namespace cplusplus::sema

#endif
