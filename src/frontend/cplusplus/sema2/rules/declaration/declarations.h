/*
 * declarations.h: the rules of [dcl] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* [dcl.meaning]: what a declarator declares, so far a name or "D1 ( )", a
   function of no parameters */
struct DeclaratorMeaning {
    SyntaxElement id; /* [dcl.meaning]/1: the declarator-id */
    bool function;    /* [dcl.fct]/1 */
};

class DeclarationRules
{
  public:
    explicit DeclarationRules(Context &context) : context(context)
    {
    }
    /* [dcl.pre]/1: a declaration of the translation unit */
    void declaration(syntax::Declaration written);
    /* [dcl.pre]: a simple-declaration */
    void simple_declaration(syntax::SimpleDeclaration written);
    /* [dcl.fct.def.general] */
    Analysed<Function> function_definition(syntax::FunctionDefinition written);
    /* [namespace.def] */
    void named_namespace_definition(syntax::NamedNamespaceDefinition written);
    void nested_namespace_definition(syntax::NestedNamespaceDefinition written);

  private:
    /* [dcl.spec]: the type the decl-specifier-seq specifies */
    Analysed<Type> decl_specifier_seq(syntax::DeclSpecifierSeq written);
    /* [dcl.type.simple]: one keyword of a simple-type-specifier */
    Analysed<Type> simple_type_specifier(SyntaxElement keyword);
    /* [dcl.decl], [dcl.meaning] */
    Analysed<DeclaratorMeaning> declarator(SyntaxElement written);
    /* [dcl.fct]/4: parameters-and-qualifiers */
    bool parameters_and_qualifiers(syntax::ParametersAndQualifiers written);
    /* [dcl.decl]/3: one init-declarator of a declaration whose
       decl-specifiers specify `type` */
    void init_declarator(Type type, SyntaxElement written);
    /* [dcl.fct]: the function a function declarator declares, new or
       redeclared */
    Analysed<Function> function_declaration(SyntaxElement id, Type returns);
    /* [dcl.pre]/11: the variable an object declaration defines */
    Analysed<Variable> variable_definition(SyntaxElement id, Type type,
                                           SyntaxElement initializer);
    /* [dcl.fct.def.general]/1: function-body */
    Analysed<Statement> function_body(syntax::FunctionBody written,
                                      Type return_type);

    /* [namespace.def]/2, /5: the namespace a definition of this name
       extends, or a new one */
    Analysed<Namespace> namespace_named(SyntaxElement identifier, bool inline_);
    /* [namespace.def]/2: a namespace of this name introduced in the
       current namespace or in a member of its inline namespace set */
    Optional<Namespace> previous_namespace(Scope region, Name name);
    void nested_namespace(const OwnedArray<syntax::NestedNamespace> &path,
                          uint32_t i, Optional<syntax::DeclarationSeq> body);
    /* [namespace.def]/3: the declarations of a namespace-body */
    void namespace_body(Namespace entered,
                        Optional<syntax::DeclarationSeq> declarations);

    Context &context;
};

} // namespace cplusplus::sema2
