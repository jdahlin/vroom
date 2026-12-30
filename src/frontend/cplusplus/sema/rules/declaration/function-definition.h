/*
 * function-definition.h: [dcl.fct.def] function definitions: with a body,
 * deleted and defaulted.
 */
#pragma once

#include "declarations.h"

namespace cplusplus::sema
{

class FunctionDefinitionRules
{
  public:
    explicit FunctionDefinitionRules(DeclarationRules &rules,
                                     const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    /* [dcl.fct.def.general]/2: neither the return type nor a parameter's of
       a function being defined is abstract */
    static Checked signature_not_abstract(Context &context, Function function);
    static Checked return_type_complete(Context &context, Function function);
    /* [dcl.constexpr]/3: of a function being defined */
    static Checked literal_signature(Context &context, Function defined,
                                     ParameterList parameters);
    /* [dcl.fct.def.general] */
    Analysed<Function> function_definition(syntax::FunctionDefinition written);
    /* [dcl.fct.def.general]/2: a definition's parameters are complete */
    Checked parameters_complete(Function function);
    Checked assembly_alone(Statement body);
    /* `= default` after its first declaration */
    Analysed<Function>
    defaulted_after_declaration(syntax::FunctionBody written, Function function,
                                FunctionParameters parameters, Location at);
    /* [dcl.fct.def.delete]/1: `function` defined as deleted */
    Analysed<Function> deleted_definition(syntax::FunctionBody written,
                                          Function function, bool redeclared);
    /* [dcl.fct.def.default]/1: the error for what may not be defaulted */
    [[gnu::cold, gnu::noinline]] Failed
    not_defaulted(syntax::FunctionBody written, bool comparison = false);
    Analysed<Function> defaulted_definition(syntax::FunctionBody written,
                                            Function function, Class of,
                                            bool first = true);
    /* [dcl.fct.def.general]/1: function-body */
    /* (defined: the function the body defines; none for a template's) */
    /* (`at`: where it is defined, when not where it is declared) */
    /* whether the body `written` of `defined` is analysed later */
    bool waits(syntax::FunctionBody written, Function defined) const;
    bool waits_for_importer(Function defined) const;
    Analysed<Statement> function_body(syntax::FunctionBody written,
                                      Type return_type,
                                      FunctionParameters parameters,
                                      Optional<Function> defined,
                                      Optional<Location> at = none_value);
    /* [dcl.constexpr]/6: the function whose body was just analysed
       (`complete`: without an error) returns something */
    Checked constexpr_result(Function f, bool complete, bool diagnosed);

  private:
    Optional<Failed> misplaced_specifiers(DeclSpecifiers &specifiers,
                                          bool qualified);
    Analysed<Function> function_defined(syntax::FunctionDefinition written,
                                        QualifiedId qualified_id,
                                        DeclSpecifiers &specifiers,
                                        Type return_type,
                                        DeferredAccessCheck &access);
    /* ... `function`, explicitly defaulted, has a special member function's
       type */
    /* `at`: this declaration, the function's `first` or a later one */
    Checked special_member(syntax::FunctionBody written, Function function,
                           Class of, Location at, bool first_declared);
    Analysed<Statement> function_body_statement(syntax::FunctionBody written,
                                                Type return_type,
                                                FunctionParameters parameters,
                                                Optional<Function> defined,
                                                Location at);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema
