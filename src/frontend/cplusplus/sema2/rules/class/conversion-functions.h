/*
 * conversion-functions.h: [class.conv.fct] conversion functions, as their
 * conversion-function-id declares them.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class ConversionFunctionRules
{
  public:
    explicit ConversionFunctionRules(DeclarationRules &rules)
        : rules(rules), context(rules.context)
    {
    }
    /* [class.conv.fct]/1: the type a conversion-function-id converts to */
    Analysed<Type> conversion_type(ConversionFunctionId written);
    /* a declaration of the conversion function to `type`: that type */
    Analysed<Type> conversion_function(ConversionFunctionId written, Type type,
                                       FunctionParameters parameters,
                                       bool qualified);
    Checked conversion_specifiers(const DeclSpecifiers &specifiers,
                                  SyntaxElement id);

  private:
    DeclarationRules &rules;
    Context &context;
};

} // namespace cplusplus::sema2
