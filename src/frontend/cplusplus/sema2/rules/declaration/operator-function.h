/*
 * operator-function.h: [over.oper], [over.literal] what the parameters of an
 * operator function may be.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class OperatorFunctionRules
{
  public:
    explicit OperatorFunctionRules(Context &context) : context(context)
    {
    }
    Checked operator_function(Location id, Name name, ParameterList parameters,
                              bool member, bool static_);
    /* ... /7: a parameter of class or enumeration type, or a reference */
    static bool has_class_operand(ParameterList parameters);
    Checked postfix_parameter(Name name, ParameterList parameters, bool member);

  private:
    /* [over.oper]: an operator function's declaration */
    Checked literal_operator(Location id, ParameterList parameters,
                             bool member);
    Context &context;
};

} // namespace cplusplus::sema2
