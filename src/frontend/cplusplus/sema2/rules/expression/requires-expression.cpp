/*
 * requires-expression.cpp: [expr.prim.req] Requires expressions.
 *
 *     requires-expression:
 *         requires requirement-parameter-list_opt requirement-body
 *     requirement-parameter-list:
 *         ( parameter-declaration-clause_opt )
 *     requirement-body:
 *         { requirement-seq }
 *
 * Each requirement is analysed where it is written, its parameters
 * variables of a block of its own ([expr.prim.req]/4: "Each name
 * introduced by a local parameter is in scope from the point of its
 * declaration until the closing brace of the requirement-body").  One that
 * depends on a template parameter makes the requires-expression a
 * Requires node, decided when the arguments are substituted
 * (Substitution::requirements); with none, it is decided here.
 */
#include "../../context/restore.h"
#include "expressions.h"
#include "../declaration/declarations.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* `scope` is in a class template's definition */
static bool in_class_pattern(Scope scope)
{
    for (Optional<Scope> s = scope; s; s = s->enclosing())
        if (auto owner = s->owner())
            if (auto c = owner->as_class(); c && c->is_pattern())
                return true;
    return false;
}

/* a requirement's expression.  [temp.res] leaves one in a template that no
   arguments can make valid undiagnosed, and clang accepts some of those in
   a class template (a failure through `this` waits for the arguments);
   not told apart yet */
Analysed<Expression> ExpressionRules::required_expression(SyntaxElement written)
{
    if (!in_class_pattern(context.scope()))
        return expression(written);
    {
        Diagnostics::Trap trap(context);
        auto made = expression(written);
        if (made || made.failure().why != Failure::Diagnosed)
            return made;
    }
    return context.not_yet(written, "expr.prim.req",
                           "an invalid requirement in a class template's "
                           "member");
}

/* a requirement that waits for a template's arguments */
static bool dependent_requirement(Context &context, Expression requirement)
{
    switch (requirement.requirement_kind()) {
    case RequirementKind::Type:
        return requirement.requirement_type().is_dependent();
    case RequirementKind::Nested:
        return requirement.requirement_expression().is_value_dependent();
    case RequirementKind::Simple:
    case RequirementKind::Compound:
        break;
    }
    Expression e = requirement.requirement_expression();
    bool dependent = e.is_type_dependent() || e.is_value_dependent();
    if (auto constraint = requirement.requirement_constraint()) {
        Specialization written =
            context.specialization(constraint->written_variable());
        for (uint32_t i = 1; i < written.argument_count(); i++)
            dependent = dependent || context.is_dependent(written.argument(i));
    }
    return dependent;
}

/* what the constrained alias templates of `at` require, the obligations
   since `mark`, as requirements checked before it */
static bool imply(Context &context, SyntaxElement at, uint32_t mark,
                  ScratchFrame<Expression> &requirements)
{
    bool any = context.obligations.size() != mark;
    for (uint32_t i = mark; i < context.obligations.size(); i++)
        requirements.append(new (context) RequirementNode(
            at, RequirementNode::Implied{context.obligations[i].type}));
    context.obligations.truncate(mark);
    return any;
}

/* [expr.prim.req]/2: "A requires-expression is a prvalue of type bool
   whose value is described below." */
Analysed<Expression>
ExpressionRules::requires_expression(RequiresExpression written)
{
    Restore<bool> observable(context.constraint_observable, true);
    Restore<bool> collecting(context.collecting_obligations, true);
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    /* /4: its parameters, in a scope of their own; "The
       parameter-declaration-clause of a requirement-parameter-list shall
       not terminate with an ellipsis." */
    BlockScope block(context);
    FunctionParameters parameters = context.parameters_start();
    bool dependent = false;
    ScratchFrame<Expression> requirements(context.scratch);
    uint32_t mark = context.obligations.size();
    if (RequirementParameterList list = written.requirement_parameter_list()) {
        auto declared = DeclarationRules(context).parameter_clause(
            SyntaxRef(list), parameters);
        if (!declared)
            return declared.failure();
        parameters = *declared;
        if (declared->variadic)
            return context.not_yet(list, "expr.prim.req",
                                   "a requirement-parameter-list ending in "
                                   "an ellipsis");
        for (Parameter parameter : context.parameter_list(*declared)) {
            dependent = dependent || parameter.type.is_dependent();
        }
    }
    dependent = imply(context, written, mark, requirements) || dependent;
    /* the requirements are independent of each other */
    Failures failures;
    for (cplusplus::Requirement r :
         written.requirement_body().requirement_seq().requirements()) {
        mark = context.obligations.size();
        auto made = requirement(r);
        dependent = imply(context, r, mark, requirements) || dependent;
        if (!made) {
            if (context.is_trapping())
                return made.failure();
            failures.add(made);
            continue;
        }
        requirements.append(*made);
        dependent = dependent || dependent_requirement(context, *made);
    }
    if (failures)
        return failures.failed();
    Expression made = new (context)
        RequiresNode(written, requirements.span(), parameters, context.scope());
    if (dependent)
        return made;
    /* [expr.prim.req]/6: with no template argument in it, its value now */
    Substitution none(context, context.location(written), 0,
                      CheckedSpan<const TemplateArgument>());
    auto satisfied = none.requirements(made);
    if (!satisfied)
        return satisfied.failure();
    /* (the expression kept: [temp.over.link]/5 compares its requirements,
       which the value alone does not tell apart) */
    return new (context) ConstantResult(
        made, ConstantValue::of(static_cast<uint64_t>(*satisfied)));
}

/*
 * [expr.prim.req]/1:
 *
 *     requirement:
 *         simple-requirement
 *         type-requirement
 *         compound-requirement
 *         nested-requirement
 */
Analysed<Expression>
ExpressionRules::requirement(cplusplus::Requirement written)
{
    return written.visit(Overloaded{
        [&](cplusplus::Requirement r) -> Analysed<Expression> {
            return context.not_yet(r, "expr.prim.req", "this requirement");
        },
        /* [expr.prim.req.simple]/1: "A simple-requirement asserts the
           validity of an expression." */
        [&](SimpleRequirement r) -> Analysed<Expression> {
            auto e = required_expression(r.written().expression());
            if (!e)
                return e.failure();
            return new (context)
                RequirementNode(r, RequirementKind::Simple, *e);
        },
        /* [expr.prim.req.type]/1: "A type-requirement asserts the validity
           of a type." */
        [&](TypeRequirement r) -> Analysed<Expression> {
            auto type = DeclarationRules(context).type_requirement(r);
            if (!type)
                return type.failure();
            return new (context) RequirementNode(r, *type);
        },
        /* [expr.prim.req.compound]/1: "A compound-requirement asserts
           properties of the expression E." */
        [&](CompoundRequirement r) -> Analysed<Expression> {
            auto e = required_expression(r.written().expression());
            if (!e)
                return e.failure();
            Optional<Expression> constraint;
            if (SyntaxElement returns = r.written().return_type()) {
                /* /1: "The immediately-declared constraint ([temp.param])
                   of the type-constraint for decltype((E)) shall be
                   satisfied." (its first argument decided by
                   substitution) */
                auto made = DeclarationRules(context).type_constraint(
                    ReturnTypeRequirement(returns).type_constraint(),
                    context.dependent_type());
                if (!made)
                    return made.failure();
                constraint = *made;
            }
            return new (context) RequirementNode(
                r, *e, static_cast<bool>(r.written().noexcept_keyword()),
                constraint);
        },
        /* [expr.prim.req.nested]/1: "A nested-requirement can be used to
           specify additional constraints in terms of local parameters." */
        [&](NestedRequirement r) -> Analysed<Expression> {
            auto e = DeclarationRules(context).clause_expression(
                syntax::nested_requirement_expression(r));
            if (!e)
                return e.failure();
            return new (context)
                RequirementNode(r, RequirementKind::Nested, *e);
        },
    });
}

} // namespace cplusplus::sema2
