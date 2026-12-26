/*
 * variable-template.h: [temp.pre]/3 variable templates and static data member
 * templates, and their specializations and explicit instantiations.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class VariableTemplateRules
{
  public:
    explicit VariableTemplateRules(DeclarationRules &rules,
                                   const DeclarationPlace &place = {})
        : rules(rules), context(rules.context), place(place)
    {
    }
    Checked initialized_in_class(Template of,
                                 CheckedSpan<const TemplateArgument> arguments,
                                 SyntaxElement at);
    /* variable-template.cpp: [temp.pre]/3 a variable template or static
       data member template, a partial specialization of one ([temp.class.
       spec]), an explicit specialization ([temp.expl.spec]) and an
       explicit instantiation ([temp.explicit]) (`member`: a static data
       member's, in its class) */
    Checked variable_template(const DeclaratorMeaning &meaning,
                              const DeclSpecifiers &specifiers,
                              SyntaxElement initializer,
                              const ScratchFrame<TemplateParameter> &parameters,
                              const TemplateConstraints &constraints,
                              bool member = false);
    Checked template_variable_type(const DeclaratorMeaning &meaning,
                                   const DeclSpecifiers &specifiers,
                                   bool initialized, bool defines, Type &type);
    Checked explicit_variable_specialization(const DeclaratorMeaning &meaning,
                                             const DeclSpecifiers &specifiers,
                                             SyntaxElement initializer);
    Checked explicitly_instantiated_variable(const DeclaratorMeaning &meaning,
                                             bool definition);

  private:
    Checked explicit_variable(Template of,
                              CheckedSpan<const TemplateArgument> arguments,
                              const DeclaratorMeaning &meaning,
                              const DeclSpecifiers &specifiers,
                              SyntaxElement initializer);
    DeclarationRules &rules;
    Context &context;
    const DeclarationPlace place;
};

} // namespace cplusplus::sema2
