/*
 * main-function.h: [basic.start.main] main function (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class MainFunction
{
  public:
    explicit MainFunction(Context &context) : context(context)
    {
    }
    /* [basic.start.main]/1: "A program shall contain a global function
       called main": the declarator-id names main and analysis is in the
       global namespace */
    bool names(SyntaxElement declarator_id);
    /* [basic.start.main]/2: main "shall have a declared return type of type
       int" */
    Checked check_return_type(Location at, Type return_type);
    /* [basic.start.main]/2: its forms, (), (int, char **) and the
       environment clang takes after them */
    Checked check_parameters(Location at, ParameterList parameters);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
