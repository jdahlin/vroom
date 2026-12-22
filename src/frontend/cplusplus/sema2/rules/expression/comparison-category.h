/*
 * comparison-category.h: [cmp.categories] The comparison category types,
 * classes of namespace std that <compare> defines, and their values as the
 * built-in <=> ([expr.spaceship]) and a defaulted one ([class.spaceship])
 * make them.
 */
#pragma once

#include "../../context/context.h"
#include "../../model/expression.h"

namespace cplusplus::sema2
{

enum class ComparisonCategory : uint8_t { Partial, Weak, Strong };

class ComparisonCategoryRules
{
  public:
    explicit ComparisonCategoryRules(Context &context) : context(context)
    {
    }
    /* the class std::strong_ordering, ...; none when <compare> is not
       included */
    Optional<Class> type(ComparisonCategory category);
    /* ... reported at `at` when there is none ([expr.spaceship]/8) */
    Analysed<Class> needed(Location at, ComparisonCategory category);
    /* the category `type` is, if it is one */
    Optional<ComparisonCategory> of(Type type);
    /* `c`'s static data member `name` (less, equal, ...) as an lvalue */
    Analysed<Expression> value(Location at, Class c, const char *name);
    /* the signed integer type of `c`'s object representation, by which a
       value is made ([bit.cast]) */
    Optional<Type> representation(Class c);
    /* ... of c::name */
    Analysed<int64_t> represented(Location at, Class c, const char *name);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
