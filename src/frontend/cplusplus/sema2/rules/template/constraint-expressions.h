/*
 * constraint-expressions.h: [temp.constr.decl], [temp.concept] concepts, and the
 * constraints a declaration's requires-clauses and type-constraints write.
 */
#pragma once

#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

class ImpliedChecks;

class ConstraintRules
{
  public:
    explicit ConstraintRules(DeclarationRules &rules)
        : rules(rules), context(rules.context)
    {
    }
    /* [temp.alias]/1: an alias template's declaration */
    /* [temp.param]/4: the constraint of the type-constraint `written` on
       the parameter `constrained` */
    /* (`of`: the template parameter it is written in) */
    Analysed<Expression>
    type_constraint(TypeConstraint written, Type constrained,
                    Optional<TemplateParameterPosition> of = none_value);
    /* [temp.constr.decl]/3: into `constraints`, those of the
       type-constraints of `written`'s parameters and its
       requires-clause, and a function template's trailing one */
    Checked parameter_constraint(TypeConstraint written, uint32_t i,
                                 ScratchFrame<TemplateParameter> &parameters,
                                 TemplateConstraints &constraints);
    Checked head_constraints(TemplateParameterList list, RequiresClause clause,
                             ScratchFrame<TemplateParameter> &parameters,
                             TemplateConstraints &constraints);
    Checked head_constraints(syntax::TemplateHead written,
                             ScratchFrame<TemplateParameter> &parameters,
                             TemplateConstraints &constraints)
    {
        return head_constraints(written.template_parameter_list(),
                                written.requires_clause(), parameters,
                                constraints);
    }
    /* (`written`: a requires-clause, or none) */
    Checked trailing_constraint(SyntaxElement written,
                                const DeclaratorMeaning &meaning,
                                TemplateConstraints &constraints);
    /* `meaning` with the requires-clause `written` (or none) of a function
       that is no template: [dcl.decl]/4 */
    Analysed<DeclaratorMeaning> constrained(SyntaxElement written,
                                            DeclaratorMeaning meaning);
    /* [over.dcl]/1: whether the declaration `meaning` has the trailing
       requires-clause of `earlier`, so that it may redeclare it */
    Analysed<bool> same_constraint(Function earlier,
                                   const DeclaratorMeaning &meaning);
    /* (`nested`: a nested-requirement's, whose packs an expansion around the
       requires-expression may expand) */
    Analysed<Expression> clause_expression(SyntaxElement written,
                                           bool nested = false);
    Checked conjoin(TemplateConstraints &constraints, Expression constraint);
    /* [temp.concept]/1 */
    void concept_definition(ConceptDefinition written,
                            const ScratchFrame<TemplateParameter> &parameters,
                            const TemplateConstraints &constraints);

  private:
    /* `atom` and what its constrained alias templates require, the
       obligations of `checks`: [temp.constr.atomic]/3 makes a failed one
       "not satisfied" */
    Analysed<Expression> with_implied(Expression atom, ImpliedChecks &checks);
    DeclarationRules &rules;
    Context &context;
};

} // namespace cplusplus::sema2
