/*
 * cleanup-attribute.h: [ext:gnu_attributes] cleanup: the function a variable's
 * cleanup attribute names.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class CleanupRules
{
  public:
    explicit CleanupRules(Context &context) : context(context)
    {
    }
    /* [ext:gnu_attributes]: cleanup (cleanup-attribute.cpp): the function
       `written` names, for `variable`; its parameter checked; and an
       instantiation's of its pattern's */
    Checked cleanup_of(Variable variable, SyntaxElement written);
    Checked cleanup_instantiated(Variable pattern, Variable made);

  private:
    Checked cleanup_compatible(Variable variable, Function f, Location at);
    Context &context;
};

} // namespace cplusplus::sema2
