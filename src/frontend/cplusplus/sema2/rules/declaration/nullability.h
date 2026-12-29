/*
 * nullability.h: [ext:clang_nullability] _Nonnull, _Nullable,
 * _Nullable_result and _Null_unspecified: a promise about a pointer's value,
 * which changes neither the type's identity nor its name.  What is checked
 * is that the type can have one, of a dependent type where it is
 * instantiated ([temp.deduct]/8: a substitution failure in a signature).
 */
#ifndef VCC_FRONTEND_CPLUSPLUS_SEMA2_RULES_DECLARATION_NULLABILITY_H
#define VCC_FRONTEND_CPLUSPLUS_SEMA2_RULES_DECLARATION_NULLABILITY_H

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* the nullability specifiers of one decl-specifier-seq or ptr-operator */
class Nullability
{
  public:
    explicit Nullability(Context &context) : context(context)
    {
    }
    /* one more, `keyword`: two that differ conflict */
    Checked add(SyntaxElement keyword);
    /* the one written is _Nonnull */
    bool nonnull() const
    {
        return which == TypeTransformation::Nonnull;
    }
    /* those written qualify `type` */
    Checked qualifies(Type type);

  private:
    Context &context;
    SyntaxElement written;
    Optional<TypeTransformation> which;
};

/* whether a value of `type`, not dependent, may be null: a pointer, or a
   smart pointer's class */
bool takes_nullability(const Context &context, Type type);

} // namespace cplusplus::sema2

#endif
