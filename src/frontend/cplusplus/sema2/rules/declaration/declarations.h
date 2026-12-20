/*
 * declarations.h: the rules of [dcl] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* [dcl.fct]/1: what a function declarator declares: "D1 ( parameter-
   declaration-clause ) ..." with D1 the declarator-id */
struct FunctionDeclarator {
    TokenIndex name;
};

class DeclarationRules
{
  public:
    explicit DeclarationRules(Context &context) : context(context)
    {
    }
    /* [dcl.pre]/1: a declaration of the translation unit */
    void declaration(syntax::Declaration written);
    /* [dcl.fct.def.general] */
    Analysed<Function> function_definition(syntax::FunctionDefinition written);

  private:
    /* [dcl.spec]: the type the decl-specifier-seq specifies */
    Analysed<Type> decl_specifier_seq(syntax::DeclSpecifierSeq written);
    /* [dcl.type.simple]: one keyword of a simple-type-specifier */
    Analysed<Type> simple_type_specifier(SyntaxElement keyword);
    /* [dcl.decl], [dcl.fct]: a function definition's declarator */
    Analysed<FunctionDeclarator> function_declarator(SyntaxElement written);
    /* [dcl.fct]/4: parameters-and-qualifiers */
    bool parameters_and_qualifiers(syntax::ParametersAndQualifiers written);
    /* [dcl.fct.def.general]/1: function-body */
    Analysed<Statement> function_body(syntax::FunctionBody written,
                                      Type return_type);

    Context &context;
};

} // namespace cplusplus::sema2
