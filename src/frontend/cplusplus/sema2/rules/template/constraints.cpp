/*
 * constraints.cpp: [temp.concept] concepts, [temp.constr] constraints and
 * their satisfaction, ported from the old analysis's rules
 * (sema/template/constraints.cpp) onto sema2's model.
 *
 *     concept-definition:
 *         concept concept-name = constraint-expression ;
 *
 * [temp.concept]/1: "A concept is a template that defines constraints on
 * its template arguments."  Here a concept is a template whose pattern is a bool variable, its
 * initializer the constraint-expression analysed as far as it depends on
 * no parameter.  A concept-id with dependent arguments is a dependent
 * template-id (VariableTemplateId); with none, its satisfaction, a bool
 * prvalue ([temp.names]/8).  Satisfaction ([temp.constr.constr]) follows
 * the expression: && and || are conjunctions and disjunctions, evaluated
 * left to right with the right one skipped when the left decides
 * ([temp.constr.op]/3, /4); any other expression is an atomic constraint,
 * substituted, where a substitution failure is "not satisfied"
 * ([temp.constr.atomic]/3), then evaluated.
 */

#include "templates.h"
#include "../expression/decltype-type.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../../context/expression-nodes.h"
#include "../../syntax/syntax.h"
#include "../../context/specializations.h"
#include "../basic/name-lookup.h"
#include "../basic/qualified-lookup.h"
#include "../../context/encodable.h"

namespace cplusplus::sema2
{

/* [temp.constr.op]/2: "A conjunction is a constraint taking two
   operands"; /3 a disjunction: the && or || of a constraint-expression,
   its operands, as Logical or (of a type-dependent operand) Dependent
   nodes keep them */
static bool connective(Expression e, bool &and_, Expression &left,
                       Expression &right)
{
    if (e.kind() == ExpressionKind::Logical) {
        and_ = e.is_logical_and();
        left = e.left();
        right = e.right();
        return true;
    }
    if (e.kind() == ExpressionKind::Dependent &&
        e.dependent_form() == DependentForm::Logical) {
        and_ = e.dependent_operator() != 0;
        left = e.operand(0);
        right = e.operand(1);
        return true;
    }
    return false;
}

/* [temp.constr.atomic]/3: "E shall be a constant expression of type
   bool": of each atomic constraint whose type no argument decides, checked
   at the concept's definition (as clang does) */
Checked atomic_constraints_bool(Context &context, Expression e)
{
    bool and_ = false;
    Expression left = e;
    Expression right = e;
    if (connective(e, and_, left, right)) {
        if (Checked checked = atomic_constraints_bool(context, left); !checked)
            return checked;
        return atomic_constraints_bool(context, right);
    }
    if (e.is_type_dependent())
        return done;
    Type type = e.type().unqualified();
    if (type == Type::fundamental(FundamentalType::Bool))
        return done;
    return context.ill_formed(e.where(), "temp.constr.atomic",
                              "atomic constraint must be of type 'bool' "
                              "(found '{}')",
                              type);
}

/* [temp.names]/8: "A concept-id evaluates to true if the concept's
   normalized constraint-expression ([temp.constr.decl]) is satisfied
   ([temp.constr.constr]) by the specified template arguments and false
   otherwise." */
Analysed<bool>
TemplateRules::concept_satisfied(Template concept_,
                                 CheckedSpan<const TemplateArgument> arguments,
                                 Location at)
{
    Optional<Declaration> pattern = concept_.pattern();
    /* (an invalid concept's: its error reported at its definition) */
    if (!pattern || !pattern->as_variable() ||
        !pattern->as_variable()->initializer())
        return Failed{Failure::Diagnosed};
    /* (the substitution copies `arguments` before it evaluates anything,
       so a scratch frame's span is read while it is valid) */
    return constraint_satisfied(*pattern->as_variable()->initializer(),
                                concept_.depth(), arguments, at);
}

/* [temp.constr.constr]: whether `constraint`, of a template of `depth`, is
   satisfied by `arguments` */
Analysed<bool> TemplateRules::constraint_satisfied(
    Expression constraint, uint16_t of_depth,
    CheckedSpan<const TemplateArgument> arguments, Location at)
{
    Substitution substitution(context, at, of_depth, arguments);
    return substitution.satisfied(constraint);
}

Analysed<bool> Substitution::satisfied(Expression constraint)
{
    bool and_ = false;
    Expression left = constraint;
    Expression right = constraint;
    if (connective(constraint, and_, left, right)) {
        /* [temp.constr.op]/2: "To determine if a conjunction is
           satisfied, the satisfaction of the first operand is checked.
           If that is not satisfied, the conjunction is not satisfied.";
           /3: "If that is satisfied, the disjunction is satisfied." */
        auto first = satisfied(left);
        if (!first)
            return first;
        if (*first != and_)
            return *first;
        return satisfied(right);
    }
    /* [temp.constr.atomic]/3: "To determine if an atomic constraint is
       satisfied, the parameter mapping and template arguments are first
       substituted into its expression.  If substitution results in an
       invalid type or expression, the constraint is not satisfied." */
    auto substituted = trapped(constraint);
    if (!substituted)
        return substituted.failure();
    if (!*substituted)
        return false;
    /* "Otherwise, the lvalue-to-rvalue conversion ([conv.lval]) is
       performed if necessary, and E shall be a constant expression of
       type bool." */
    InitializationRules initialization(context);
    auto value = initialization.pointer_value(**substituted);
    if (!value)
        return value.failure();
    Type type = value->type().unqualified();
    if (!(type == Type::fundamental(FundamentalType::Bool)))
        return context.ill_formed(point, "temp.constr.atomic",
                                  "atomic constraint must be of type 'bool' "
                                  "(found '{}')",
                                  type);
    auto constant = initialization.constant_value(*value);
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(point, "temp.constr.atomic",
                                  "substitution into constraint expression "
                                  "resulted in a non-constant expression");
    return **constant != 0;
}

Analysed<Optional<Expression>> Substitution::trapped(Expression pattern)
{
    Diagnostics::Trap trap(context);
    auto made = expression(pattern);
    if (!made && made.failure().why == Failure::Diagnosed && trap.sprung())
        return Optional<Expression>();
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

/* [expr.prim.req]/6: "The substitution of template arguments
   into a requires-expression may result in the formation of invalid
   types or expressions in its requirements or the violation of the
   semantic constraints of those requirements.  In such cases, the
   requires-expression evaluates to false; it does not cause the program
   to be ill-formed." */
Analysed<bool> Substitution::requirements(Expression pattern)
{
    /* [expr.prim.req]/4: its parameters, of the substituted types */
    BlockScope block(context);
    Scope written = pattern.requirement_scope();
    for (Parameter parameter :
         context.parameter_list(pattern.requirement_parameters())) {
        /* (named or not: each parameter's type is valid, /6) */
        auto substituted = parameter_type(parameter.type);
        if (!substituted)
            return substituted.failure();
        if (!*substituted)
            return false;
        if (!parameter.name)
            continue;
        Variable made = context.declare_variable(
            parameter.where, *parameter.name, **substituted,
            {.duration = StorageDuration::Automatic,
             .constexpr_ = false,
             .internal = false,
             .defined = true,
             .inline_ = false});
        if (Optional<Declaration> local = written.find(*parameter.name))
            rename(*local, made);
    }
    /* "The substitution and semantic constraint checking proceeds in
       lexical order and stops when a condition that determines the result
       of the requires-expression is encountered." */
    for (Expression requirement_ : pattern.operands()) {
        auto held = requirement(requirement_);
        if (!held)
            return held;
        if (!*held)
            return false;
    }
    return true;
}

Analysed<bool> Substitution::requirement(Expression pattern)
{
    switch (pattern.requirement_kind()) {
    /* [expr.prim.req.type]/1: "The enclosing requires-expression will
       evaluate to false if substitution of template arguments fails." */
    case RequirementKind::Type: {
        auto substituted = type(pattern.requirement_type());
        if (!substituted)
            return substituted.failure();
        return substituted->has_value();
    }
    /* [expr.prim.req.nested]/1: "The constraint-expression shall be
       satisfied ([temp.constr.decl]) by the substituted template
       arguments, if any." */
    case RequirementKind::Nested:
        return satisfied(pattern.requirement_expression());
    case RequirementKind::Simple:
    case RequirementKind::Compound:
        break;
    }
    auto substituted = trapped(pattern.requirement_expression());
    if (!substituted)
        return substituted.failure();
    if (!*substituted)
        return false;
    if (pattern.requirement_kind() == RequirementKind::Simple)
        return true;
    Expression e = **substituted;
    /* [expr.prim.req.compound]/1: "If the noexcept specifier is present,
       E shall not be a potentially-throwing expression ([except.spec])." */
    if (pattern.requirement_noexcept() &&
        ExpressionRules::potentially_throwing(e))
        return false;
    Optional<Expression> constraint = pattern.requirement_constraint();
    if (!constraint)
        return true;
    /* /1: the type-constraint's immediately-declared constraint for
       decltype((E)) */
    Type decltype_ = decltype_of_expression(context, e);
    ScratchFrame<TemplateArgument> made(context.scratch);
    made.append(TemplateArgument::of_type(decltype_));
    auto valid = substituted_arguments(constraint->written_variable(), made, 1);
    if (!valid)
        return valid.failure();
    if (!*valid)
        return false;
    Template concept_ =
        context.specialization(constraint->written_variable()).of();
    return TemplateRules(context).concept_satisfied(concept_, made.span(),
                                                    point);
}

Checked TemplateRules::constraints_hold(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    Optional<Expression> constraint = of.constraint();
    if (!constraint)
        return done;
    auto satisfied =
        constraint_satisfied(*constraint, of.depth(), arguments, at);
    if (!satisfied)
        return satisfied.failure();
    if (*satisfied)
        return done;
    const char *what = "class";
    if (of.templated() == DeclarationKind::Variable)
        what = "variable";
    if (of.templated() == DeclarationKind::TypeAlias)
        what = "alias";
    Specialization written =
        context.specialization(*Specializations(context)
                                    .written(of, arguments)
                                    .as_dependent_specialization());
    return context.ill_formed(at, "temp.names",
                              "constraints not satisfied for {} template "
                              "'{}' [with {}]",
                              what, of.name(), TemplateBindings{written});
}

/* [temp.pre]/1: a requires-clause's expression, its operators the
   built-in && and || ([expr.log.and], [expr.log.or]) over its
   primary-expressions (syntax::constraint_operands) */
static Analysed<Expression> requires_expression_of(Context &context,
                                                   SyntaxElement written)
{
    bool and_ = false;
    ScratchFrame<SyntaxElement> operands(context.scratch);
    if (!syntax::constraint_operands(written, &and_, &operands))
        return ExpressionRules(context).expression(written);
    Optional<Expression> joined;
    for (SyntaxElement e : operands) {
        auto operand = requires_expression_of(context, e);
        if (!operand)
            return operand;
        if (!joined) {
            joined = *operand;
            continue;
        }
        auto made = HeadConstraint::logical(context, and_, *joined, *operand);
        if (!made)
            return made;
        joined = *made;
    }
    return *joined;
}

/* [abi:mangle.template-arg]: a concept-id's dependent non-type
   arguments, each of the expressions the mangler encodes */
static bool encodable_arguments(Context &context, Expression e)
{
    if (e.kind() == ExpressionKind::VariableTemplateId) {
        Specialization written = context.specialization(e.written_variable());
        bool all = true;
        for (TemplateArgument argument : written.arguments())
            all =
                all &&
                (argument.kind != TemplateArgumentKind::Expression ||
                 encodable_expression(context.expression(*argument.dependent)));
        return all;
    }
    if (e.kind() == ExpressionKind::Logical)
        return encodable_arguments(context, e.left()) &&
               encodable_arguments(context, e.right());
    if (e.kind() == ExpressionKind::TypeTrait ||
        e.kind() == ExpressionKind::SizeOf)
        return true;
    if (e.kind() == ExpressionKind::Conversion)
        return encodable_arguments(context, e.operand());
    bool all = true;
    if (e.kind() == ExpressionKind::Binary ||
        e.kind() == ExpressionKind::Unary ||
        e.kind() == ExpressionKind::Dependent)
        for (Expression operand : e.operands())
            all = all && encodable_arguments(context, operand);
    return all;
}

/* [temp.constr.decl]/3: "Otherwise, the associated constraints are the
   normal form of a logical AND expression ([expr.log.and]) whose operands
   are in the following order: the constraint-expression introduced by
   each type-constraint ([temp.param]) in the declaration's
   template-parameter-list, in order of appearance, and the
   constraint-expression introduced by a requires-clause following a
   template-parameter-list ([temp.pre])" (a function's later ones not
   yet) */
Checked HeadConstraint::analyse(DeclarationRules &rules,
                                syntax::TemplateHead written,
                                ScratchFrame<TemplateParameter> &parameters)
{
    uint32_t i = 0;
    for (syntax::TemplateParameter p :
         written.template_parameter_list().template_parameters()) {
        TemplateParameter parameter = parameters[i++];
        if (!TypeParameter::accepts(p.kind()))
            continue;
        TypeParameter type(p);
        if (!type.type_constraint())
            continue;
        if (parameter.pack)
            return context.not_yet(type.type_constraint(), "temp.param",
                                   "a type-constraint of a parameter pack");
        auto constraint = rules.type_constraint(
            type.type_constraint(),
            context.template_parameter_type(parameter.position));
        if (!constraint)
            return constraint.failure();
        if (!encodable_arguments(context, *constraint))
            return context.not_yet(type.type_constraint(),
                                   "abi:mangle.template-arg",
                                   "a type-constraint with this argument");
        parameter.type_constraint = constraint->index();
        parameters.set(i - 1, parameter);
        if (Checked joined = conjoin(context, *constraint); !joined)
            return joined;
    }
    RequiresClause clause = written.requires_clause();
    if (!clause)
        return done;
    auto constraint = requires_expression_of(
        context, syntax::requires_clause_expression(clause));
    if (!constraint)
        return constraint.failure();
    context.head_constraint.requires_clause = *constraint;
    return conjoin(context, *constraint);
}

/* [temp.constr.decl]/3: "the constraint-expression introduced by a
   trailing requires-clause ([dcl.decl]) of a function declaration
   ([dcl.fct])", the
   last; analysed in the template parameters' scope (one naming a
   function parameter is refused) */
Checked HeadConstraint::trailing(Context &context, RequiresClause clause)
{
    Optional<Expression> constraint;
    {
        Diagnostics::Trap trap(context);
        auto analysed = requires_expression_of(
            context, syntax::requires_clause_expression(clause));
        if (!analysed && trap.sprung())
            return context.not_yet(clause, "temp.constr.decl",
                                   "a trailing requires-clause naming a "
                                   "function parameter");
        if (!analysed)
            return analysed.failure();
        constraint = *analysed;
    }
    context.head_constraint.trailing = *constraint;
    return conjoin(context, *constraint);
}

Analysed<Expression> HeadConstraint::logical(Context &context, bool and_,
                                             Expression left, Expression right)
{
    return ExpressionRules(context).logical_values(right.where(), and_, left,
                                                   right);
}

Checked HeadConstraint::conjoin(Context &context, Expression constraint)
{
    if (!context.head_constraint.joined) {
        context.head_constraint.joined = constraint;
        return done;
    }
    auto joined =
        logical(context, true, *context.head_constraint.joined, constraint);
    if (!joined)
        return joined.failure();
    context.head_constraint.joined = *joined;
    return done;
}

/* [abi:mangle.template-arg]: a function template's constraints are
   part of its specializations' names (Mangler::constraint): of those the
   mangler encodes alone */
Checked HeadConstraint::encodable(Context &context, SyntaxElement at)
{
    Optional<Expression> clause = context.head_constraint.requires_clause;
    Optional<Expression> trailing = context.head_constraint.trailing;
    bool encodable = (!clause || (encodable_constraint(*clause) &&
                                  encodable_arguments(context, *clause))) &&
                     (!trailing || (encodable_constraint(*trailing) &&
                                    encodable_arguments(context, *trailing)));
    if (!encodable)
        return context.not_yet(at, "abi:mangle.template-arg",
                               "a function template whose constraint has "
                               "this expression");
    return done;
}

} // namespace cplusplus::sema2
