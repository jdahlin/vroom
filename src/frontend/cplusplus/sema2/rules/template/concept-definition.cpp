/*
 * concept-definition.cpp: [temp.concept] a concept's declaration, and
 * [temp.constr.decl] the constraints a template declaration introduces.
 *
 *     concept-definition:
 *         concept concept-name = constraint-expression ;
 *
 * Their satisfaction is rules/template/constraints.cpp's.
 */
#include "unexpanded-packs.h"
#include "constraint-expressions.h"
#include "template-declaration.h"
#include "template-arguments.h"
#include "template-parameters.h"
#include "templates.h"
#include "implied-checks.h"

#include <array>

#include "../declaration/declarations.h"
#include "../../syntax/lambda-expression.h"
#include "../expression/expressions.h"
#include "../../context/expression-nodes.h"
#include "../../syntax/syntax.h"
#include "../../context/specializations.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"

namespace cplusplus::sema2
{

/* [temp.concept]/2: its pattern a bool variable */
void ConstraintRules::concept_definition(
    ConceptDefinition written,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Restore<bool> observable(context.constraint_observable, true);
    Restore<bool> collecting(context.collecting_obligations, true);
    SyntaxElement name = syntax::concept_name(written);
    /* [temp.concept]/4: "A concept shall not have associated constraints." */
    if (constraints.joined) {
        context.ill_formed(name, "temp.concept",
                           "concept cannot have associated constraints");
        return;
    }
    /* [temp.concept]/2: "A concept-definition declares a concept." */
    /* (an invalid one is still a concept, of no pattern: each concept-id
       of it fails without another error) */
    Analysed<Expression> constraint = Failed{Failure::Diagnosed};
    if (SyntaxElement expression = syntax::concept_constraint(written))
        constraint = clause_expression(expression);
    if (!constraint && constraint.failure().why != Failure::Diagnosed)
        return;
    Checked valid = done;
    if (constraint)
        valid = atomic_constraints_bool(context, *constraint);
    auto declared = TemplateDeclarationRules(rules).template_named(
        name, DeclarationKind::Variable, parameters, constraints, true);
    if (!declared)
        return;
    declared->mark_concept(context);
    if (SyntaxElement list = syntax::concept_attributes(written))
        if (AttributeEffects asked;
            attributes(context, list, AttributeSubject::Variable, asked))
            Declaration(*declared).add_symbol_attributes(context, asked.symbol);
    if (!constraint || !valid)
        return;
    Variable pattern = context.declare_hidden_variable(
        context.scope(), context.location(name), context.name(name),
        Type::fundamental(FundamentalType::Bool),
        {.duration = StorageDuration::Static,
         .constexpr_ = true,
         .internal = false,
         .defined = true,
         .inline_ = true});
    context.initialize_variable(pattern, *constraint);
    declared->set_pattern(context, pattern);
}

/* [temp.param]/4: "If Q is of the form C<A_1, ..., A_n>, then let E' be
   C<T, A_1, ..., A_n>.  Otherwise, let E' be C<T>." */
Analysed<Expression>
ConstraintRules::type_constraint(TypeConstraint written, Type constrained,
                                 Optional<TemplateParameterPosition> of)
{
    TypeConstraintNamed named = written.named();
    SyntaxElement id = named.concept_name();
    Name name = context.name(id);
    /* [basic.lookup.qual]: of a nested-name-specifier, in what it
       nominates */
    Optional<LookupResult> found;
    WrittenQualifier written_qualifier;
    if (SyntaxElement nested = named.nested_name_specifier()) {
        ScratchFrame<SyntaxElement> names(context.scratch);
        syntax::NestedNameParts parts =
            syntax::nested_name_components(SyntaxRef(nested), &names);
        written_qualifier = {.levels = static_cast<uint8_t>(names.size()),
                             .global = parts.global};
        auto region = qualifier(context, NestedNameSpecifier(nested));
        if (!region)
            return region.failure();
        if (region->dependent)
            return context.not_yet(written, "temp.param",
                                   "a type-constraint of a dependent "
                                   "nested-name-specifier");
        auto looked_up =
            QualifiedNameRules(context).lookup(*region->region, name, id);
        if (!looked_up)
            return looked_up.failure();
        if (looked_up->empty())
            return not_found_in(context, id, *region->region, "member");
        found = *looked_up;
    } else {
        auto looked_up = NameLookup(context).unqualified(name, id);
        if (!looked_up)
            return looked_up.failure();
        found = *looked_up;
        /* [basic.scope.pdecl]/12: "The point of declaration for a template
           parameter is immediately after its complete template-parameter.":
           `template <C<T> C>` names the concept (the constraints are
           analysed once all are declared) */
        Optional<TemplateParameterPosition> parameter;
        if (auto first = found->first(); first && of)
            parameter = first->template_parameter_position();
        if (parameter && parameter->depth == of->depth &&
            parameter->index >= of->index) {
            EnteredScope outside(context, *found->first()->scope().enclosing());
            looked_up = NameLookup(context).unqualified(name, id);
            if (!looked_up)
                return looked_up.failure();
            found = *looked_up;
        }
    }
    Optional<Template> concept_;
    if (auto first = found->first())
        concept_ = first->as_template();
    if (!concept_ || !concept_->is_concept())
        return context.ill_formed(id, "temp.param",
                                  "'{}' does not name a concept", name);
    /* [temp.concept]/7: "A type concept is a concept whose prototype
       parameter is a type template-parameter" */
    if (concept_->parameter(0).kind != TemplateParameterKind::Type)
        return context.ill_formed(id, "temp.param",
                                  "concept named in type constraint is not a "
                                  "type concept");
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (SyntaxElement list = named.arguments())
        template_argument_items(list, &items);
    ScratchFrame<TemplateArgument> given(context.scratch);
    given.append(TemplateArgument::of_type(constrained));
    uint32_t values = context.written_values.size();
    if (Checked checked = TemplateArgumentRules(rules).template_arguments(
            *concept_, items, written, &given, false, 1);
        !checked)
        return checked.failure();
    Expression made = new (context) VariableTemplateIdNode(
        written, Type::fundamental(FundamentalType::Bool),
        Specializations(context).written(
            *concept_, given.span(),
            TemplateArgumentRules(rules).defaulted_arguments(*concept_, items,
                                                             1)),
        ValueCategory::Prvalue, written_qualifier);
    return context.keep_written_values(made, values);
}

/* left && right, the associated constraints so far */
Checked ConstraintRules::conjoin(TemplateConstraints &constraints,
                                 Expression constraint)
{
    if (!constraints.joined) {
        constraints.joined = constraint;
        return done;
    }
    auto joined = ExpressionRules(context).logical_values(
        constraint.where(), true, *constraints.joined, constraint);
    if (!joined)
        return joined.failure();
    constraints.joined = *joined;
    return done;
}

/* [temp.pre]/1: a requires-clause's expression, its operators the
   built-in && and || ([expr.log.and], [expr.log.or]) over its
   primary-expressions (syntax::constraint_operands) */
Analysed<Expression> ConstraintRules::clause_expression(SyntaxElement written,
                                                        bool nested)
{
    bool and_ = false;
    ScratchFrame<SyntaxElement> operands(context.scratch);
    if (!syntax::constraint_operands(written, &and_, &operands) &&
        !syntax::expression_operands(written, &and_, &operands)) {
        ImpliedChecks implied(context, context.obligations);
        /* [temp.pre]/9, [temp.concept]/6: "an unevaluated operand" */
        Deeper operand_of(context.within.unevaluated);
        auto atom = ExpressionRules(context, true).expression(written);
        if (!atom)
            return atom;
        if (!nested)
            if (Checked checked =
                    expanded(context, *atom, atom->where(), "requires clause");
                !checked)
                return checked.failure();
        return with_implied(*atom, implied);
    }
    Optional<Expression> joined;
    for (SyntaxElement e : operands) {
        auto operand = clause_expression(e, nested);
        if (!operand)
            return operand;
        if (!joined) {
            joined = *operand;
            continue;
        }
        auto made = ExpressionRules(context).logical_values(
            operand->where(), and_, *joined, *operand);
        if (!made)
            return made;
        joined = *made;
    }
    return *joined;
}

Analysed<Expression> ConstraintRules::with_implied(Expression atom,
                                                   ImpliedChecks &checks)
{
    if (checks.empty())
        return atom;
    Expression implied = checks.requires_expression(atom.where());
    if (!atom.is_type_dependent())
        return ExpressionRules(context).logical_values(atom.where(), true,
                                                       implied, atom);
    std::array<const Expression, 2> both{implied, atom};
    return ExpressionRules(context).made_dependent(
        atom.where(), DependentForm::Logical, 1, {both.data(), both.size()},
        none_value);
}

/* [temp.param]/4: the constraint-expression that the type-constraint of
   template parameter `i` introduces, added to `constraints` */
Checked ConstraintRules::parameter_constraint(
    TypeConstraint written, uint32_t i,
    ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints &constraints)
{
    TemplateParameter parameter = parameters[i];
    Type constrained = context.template_parameter_type(parameter.position);
    if (parameter.kind == TemplateParameterKind::NonType) {
        /* [temp.param]/11: "the immediately-declared constraint of the
           type-constraint for the invented type parameter corresponding to
           the placeholder", the type deduced: decltype(V) where that is
           all of V's type ([impl.clang] too refuses another) */
        if (!context.bound_type(parameter.type)
                 .unqualified()
                 .is_placeholder()) {
            context.refused_constraints.append(parameter.where);
            context.ill_formed(
                written, "temp.param",
                "constrained placeholder types other than simple 'auto' on "
                "non-type template parameters not supported yet");
            return done;
        }
        Expression value = new (context) TemplateParameterValueNode(
            parameter.where, parameter, context.value_type(parameter));
        constrained = context.dependent_decltype(value);
    }
    ImpliedChecks checks(context, context.obligations);
    auto constraint = type_constraint(written, constrained, parameter.position);
    if (!constraint)
        return constraint.failure();
    /* (a concept in error constrains nothing) */
    if (!context.specialization(constraint->written_variable()).of().pattern())
        return done;
    /* (and the parameter is declared without it) */
    if (SyntaxElement list = written.named().arguments();
        list && !parameter.pack) {
        ScratchFrame<SyntaxElement> items(context.scratch);
        template_argument_items(list, &items);
        if (!items.empty() &&
            !expanded(context, *constraint, context.location(items[0]),
                      "type constraint"))
            return done;
    }
    /* (the concept-id as written, which symbols name; what it implies is a
       part of the constraint only) */
    parameter.type_constraint = constraint->index();
    parameters.set(i, parameter);
    constraint = with_implied(*constraint, checks);
    if (!constraint)
        return constraint.failure();
    /* "If T is not a pack, then E is E', otherwise E is (E' && ...)." */
    Expression introduced = *constraint;
    if (parameter.pack) {
        std::array<const Expression, 1> repeated{*constraint};
        introduced = ExpressionRules(context).made_dependent(
            constraint->where(), DependentForm::Fold,
            FoldOperator{.form = DependentForm::Logical, .op = 1}.packed(),
            {repeated.data(), repeated.size()}, none_value);
    }
    return conjoin(constraints, introduced);
}

/* [temp.constr.decl]/3: "Otherwise, the associated constraints are the
   normal form of a logical AND expression ([expr.log.and]) whose operands
   are in the following order: the constraint-expression introduced by
   each type-constraint ([temp.param]) in the declaration's
   template-parameter-list, in order of appearance, and the
   constraint-expression introduced by a requires-clause following a
   template-parameter-list ([temp.pre])" (a function's later ones not
   yet) */
Checked
ConstraintRules::head_constraints(TemplateParameterList list,
                                  RequiresClause clause,
                                  ScratchFrame<TemplateParameter> &parameters,
                                  TemplateConstraints &constraints)
{
    Restore<bool> observable(context.constraint_observable, true);
    Restore<bool> collecting(context.collecting_obligations, true);
    uint32_t i = 0;
    for (syntax::TemplateParameter p : list.template_parameters()) {
        i++;
        TypeConstraint written;
        if (TypeParameter::accepts(p.kind())) {
            written = TypeParameter(p).type_constraint();
        } else if (syntax::ParameterDeclaration::accepts(p.kind())) {
            SyntaxElement placeholder =
                syntax::placeholder_parameter(syntax::ParameterDeclaration(p));
            if (placeholder && !placeholder.is_token())
                written =
                    PlaceholderTypeSpecifier(placeholder).type_constraint();
        }
        if (!written)
            continue;
        if (Checked checked =
                parameter_constraint(written, i - 1, parameters, constraints);
            !checked)
            return checked.failure();
    }
    if (!clause)
        return done;
    auto constraint =
        clause_expression(syntax::requires_clause_expression(clause));
    if (!constraint)
        return constraint.failure();
    constraints.requires_clause = *constraint;
    return conjoin(constraints, *constraint);
}

/* [temp.constr.decl]/3: "the constraint-expression introduced by a
   trailing requires-clause ([dcl.decl]) of a function declaration
   ([dcl.fct])", the last; analysed in the scope of the function's
   parameters ([basic.scope.param]/1), which are dropped with a declaration
   that fails */
Checked ConstraintRules::trailing_constraint(SyntaxElement written,
                                             const DeclaratorMeaning &meaning,
                                             TemplateConstraints &constraints)
{
    Restore<bool> observable(context.constraint_observable, true);
    Restore<bool> collecting(context.collecting_obligations, true);
    if (auto head = rules.abbreviated_head) {
        /* (a type-constraint may name the parameters before it) */
        rules.abbreviated_head = none_value;
        Scope region = context.scope();
        if (auto declared =
                context.parameter_list(meaning.parameters).declarator_scope())
            region = *declared;
        DeclaratorScope in(context, region,
                           rules.declarator_object(meaning.parameters));
        if (Checked checked =
                TemplateParameterRules(rules).invented_constraints(
                    head->placeholders, head->parameters, constraints);
            !checked) {
            context.drop_parameters(meaning.parameters);
            return checked;
        }
    }
    if (!written)
        return done;
    RequiresClause clause(written);
    /* [dcl.decl]/4: "The optional requires-clause ([temp.pre]) in an
       init-declarator or member-declarator shall be present only if the
       declarator declares a templated function ([dcl.fct])." */
    if (!meaning.function)
        return context.ill_formed(clause, "dcl.decl",
                                  "trailing requires clause can only be used "
                                  "when declaring a function");
    auto analysed = [&] {
        Scope region = context.scope();
        if (auto declared =
                context.parameter_list(meaning.parameters).declarator_scope())
            region = *declared;
        DeclaratorScope in(context, region,
                           rules.declarator_object(meaning.parameters));
        return clause_expression(syntax::requires_clause_expression(clause));
    }();
    /* ([impl.clang]: the function is declared without one in error) */
    if (!analysed && analysed.failure().why == Failure::Diagnosed &&
        !context.is_trapping())
        return done;
    if (!analysed) {
        context.drop_parameters(meaning.parameters);
        return analysed.failure();
    }
    constraints.trailing = *analysed;
    return conjoin(constraints, *analysed);
}

Analysed<DeclaratorMeaning>
ConstraintRules::constrained(SyntaxElement written, DeclaratorMeaning meaning)
{
    if (!written)
        return meaning;
    TemplateConstraints constraints;
    if (Checked analysed = trailing_constraint(written, meaning, constraints);
        !analysed)
        return analysed.failure();
    /* [dcl.decl]/4 (clang's words) */
    /* (nor is a function a template's function declares) */
    if (!context.scope().is_templated() || context.scope().is_block()) {
        context.drop_parameters(meaning.parameters);
        return context.ill_formed(
            syntax::requires_clause_expression(RequiresClause(written)),
            "dcl.decl",
            "non-templated function cannot have a "
            "requires clause");
    }
    meaning.trailing_requires_clause = constraints.trailing;
    return meaning;
}

/* [over.load]/1 with [temp.over.link]/7: functions of one
   parameter-type-list are one only when their trailing requires-clauses are
   equivalent */
Analysed<bool>
ConstraintRules::same_constraint(Function earlier,
                                 const DeclaratorMeaning &meaning)
{
    switch (TemplateRules(context).equivalent(
        earlier.trailing_requires_clause(), meaning.trailing_requires_clause)) {
    case Equivalence::Same:
        return true;
    case Equivalence::Different:
        return false;
    default:
        return context.not_yet(meaning.id, "temp.over.link",
                               "a redeclaration whose requires-clause has "
                               "this dependent expression");
    }
}

} // namespace cplusplus::sema2
