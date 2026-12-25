/*
 * template-parameters.h: [temp.param] a template-head's parameters, and those the
 * placeholders of a function's parameters invent ([dcl.fct]/18).
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class TemplateParameterRules
{
  public:
    explicit TemplateParameterRules(DeclarationRules &rules)
        : rules(rules), context(rules.context)
    {
    }
    /* [expr.prim.lambda.closure]/3 (rules/expression/lambda-expression.cpp):
       a generic lambda's template parameters, and a lambda-declarator's
       parameter-declaration-clause and noexcept-specifier */
    Checked
    lambda_template_parameters(TemplateParameterList written,
                               const ScratchFrame<PlaceholderParameter> &auto_,
                               ScratchFrame<TemplateParameter> *parameters);
    /* [dcl.fct]/18 (abbreviated-template.cpp): the parameters a
       parameter-declaration-clause's placeholders invent */
    void placeholder_parameters(SyntaxRef clause,
                                ScratchFrame<PlaceholderParameter> *found);
    Checked
    invented_parameters(const ScratchFrame<PlaceholderParameter> &placeholders,
                        ScratchFrame<TemplateParameter> *parameters);
    Checked
    invented_constraints(const ScratchFrame<PlaceholderParameter> &placeholders,
                         ScratchFrame<TemplateParameter> &parameters,
                         TemplateConstraints &constraints);
    Checked default_arguments(TemplateParameterList written,
                              ScratchFrame<TemplateParameter> *parameters);
    Checked template_head(syntax::TemplateHead written,
                          ScratchFrame<TemplateParameter> *parameters);

  private:
    Checked
    template_template_parameter(syntax::TypeParameter written,
                                TemplateParameter parameter,
                                ScratchFrame<TemplateParameter> *parameters);
    Checked template_parameter(syntax::TemplateParameter written,
                               ScratchFrame<TemplateParameter> *parameters);
    Checked type_parameter(syntax::TypeParameter written,
                           ScratchFrame<TemplateParameter> *parameters);
    Checked non_type_parameter(syntax::ParameterDeclaration written,
                               ScratchFrame<TemplateParameter> *parameters);
    Checked
    parameters_distinct(const ScratchFrame<TemplateParameter> &parameters);
    DeclarationRules &rules;
    Context &context;
};

} // namespace cplusplus::sema2
