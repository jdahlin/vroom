/*
 * flow-warnings.h: [impl.clang] the warnings that ask what a function's body
 * runs before what: -Wreturn-type, -Winvalid-noreturn and the -Wuninitialized
 * family, over the graph of frontend/flow.h that C uses too.
 */
#pragma once

namespace cplusplus::sema
{

class FlowWarningRules
{
  public:
    explicit FlowWarningRules(Context &context) : context(context)
    {
    }
    /* the body of `f`, which is defined, its return type deduced; `lambda`:
       it is a lambda-expression's */
    void body(Function f, bool lambda = false);

  private:
    Context &context;
};

} // namespace cplusplus::sema
