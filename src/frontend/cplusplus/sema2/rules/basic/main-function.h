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
       called main": the declarator-id names it (every function is global
       so far: namespaces and classes are not analysed yet) */
    bool names(TokenIndex declarator_id);
    /* [basic.start.main]/2: main "shall have a declared return type of type
       int" */
    bool check_return_type(TokenIndex declarator_id, Type return_type);

  private:
    Context &context;
};

} // namespace cplusplus::sema2
