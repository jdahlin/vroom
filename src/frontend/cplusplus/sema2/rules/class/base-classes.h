/*
 * base-classes.h: [class.derived] the direct base classes a class has.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class BaseClassRules
{
  public:
    explicit BaseClassRules(Context &context) : context(context)
    {
    }
    static bool is_dependent_base(Class derived, Type type);
    Checked direct_base(Class derived, Class base, Location at);
    Checked add_base_class(Class derived,
                           const syntax::BaseSpecifierParts &parts, Type type,
                           MemberAccess access, uint32_t &written_before);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
