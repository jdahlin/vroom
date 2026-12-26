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
#include "../template/implied-checks.h"
#include "../../context/restore.h"
#include "expressions.h"
#include "../declaration/declarations.h"
#include "../template/constraint-expressions.h"
#include "../template/templates.h"
#include "../template/unexpanded-packs.h"
#include "../../context/expression-nodes.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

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

/* whether `at` is, or is a block in, the scope of a function's parameters
   ([basic.scope.param]) */
static bool in_signature(Scope at)
{
    Optional<Scope> region = at;
    while (region && region->kind() == ScopeKind::Block)
        region = region->enclosing();
    return region && region->kind() == ScopeKind::FunctionParameters;
}

/* [temp.variadic]/7: a requirement-parameter pack is expanded in the
   requirement that names it: what is around the requires-expression, whose
   scope is the current one, cannot */
static Checked own_packs_expanded(Context &context, RequiresExpression written,
                                  Expression requirement)
{
    if (!context.pack_named)
        return done;
    UnexpandedPacks named;
    unexpanded_packs(context, requirement, named);
    UnexpandedPacks own;
    for (UnexpandedPack pack : named)
        if (pack.variable && pack.variable->scope() == context.scope())
            own.append(pack);
    if (own.empty())
        return done;
    return unexpanded_in(context, own, context.location(written),
                         "requirement");
}

/* [expr.prim.req]/2: "A requires-expression is a prvalue of type bool
   whose value is described below." */
Analysed<Expression>
ExpressionRules::requires_expression(RequiresExpression written)
{
    Restore<bool> observable(context.constraint_observable, true);
    Restore<bool> collecting(context.collecting_obligations, true);
    Deeper operand_of(context.within.unevaluated);
    /* /4: its parameters, in a scope of their own; "The
       parameter-declaration-clause of a requirement-parameter-list shall
       not terminate with an ellipsis." */
    bool of_signature = in_signature(context.scope());
    BlockScope block(context);
    FunctionParameters parameters = context.parameters_start();
    bool dependent = false;
    ScratchFrame<Expression> requirements(context.scratch);
    ImpliedChecks of_parameters(context, context.obligations);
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
    dependent = !of_parameters.empty() || dependent;
    of_parameters.require(written, requirements);
    /* the requirements are independent of each other */
    Failures failures;
    for (cplusplus::Requirement r :
         written.requirement_body().requirement_seq().requirements()) {
        /* (checked before the requirement that names them) */
        ImpliedChecks checks(context, context.obligations);
        uint32_t reported = context.errors() + context.refusals();
        OwnedArray<Context::DeferredAccess> uses;
        auto made = [&] {
            Restore<Optional<OwnedArray<Context::DeferredAccess> &>> kept(
                context.requirement_uses, uses);
            return requirement(r);
        }();
        /* [impl.clang]: one of what did not parse, or that names an ill-formed
           declaration, is not satisfied, once the template it is in is
           instantiated (one ill-formed itself fails the whole, which is no
           second error) */
        bool in_error = false;
        if (!made && context.scope().is_templated() && !context.is_trapping()) {
            Failed failed = made.failure();
            in_error = (context.after_syntax_errors &&
                        context.errors() + context.refusals() == reported) ||
                       (failed.why == Failure::Unsupported &&
                        context.stems_from_error(failed));
        }
        if (in_error) {
            Expression unknown = new (context) LiteralExpression(
                context.location(r), Type::fundamental(FundamentalType::Bool),
                0, LiteralCategory::Boolean);
            made = new (context)
                RequirementNode(r, RequirementKind::Nested, unknown);
            dependent = true;
        }
        dependent = !checks.empty() || dependent;
        checks.require(r, requirements);
        if (!made) {
            if (context.is_trapping())
                return made.failure();
            failures.add(made);
            continue;
        }
        if (Checked checked = own_packs_expanded(context, written, *made);
            !checked)
            return checked.failure();
        for (const Context::DeferredAccess &use : uses)
            context.requirement_access.append(
                {.requirement = made->index(), .use = use});
        requirements.append(*made);
        dependent =
            dependent || !uses.empty() || dependent_requirement(context, *made);
    }
    if (failures)
        return failures.failed();
    Expression made =
        new (context) RequiresNode(written, requirements.span(), parameters,
                                   context.scope(), of_signature);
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
        made, ConstantValue::of(static_cast<uint64_t>(holds(*satisfied))));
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
            auto e = expression(r.written().expression());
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
            auto e = expression(r.written().expression());
            if (!e)
                return e.failure();
            Optional<Expression> constraint;
            if (SyntaxElement returns = r.written().return_type()) {
                /* /1: "The immediately-declared constraint ([temp.param])
                   of the type-constraint for decltype((E)) shall be
                   satisfied." (its first argument decided by
                   substitution: until then a parameter of a template-head
                   of its own, as clang invents one) */
                DeclarationRules declarations(context);
                auto made =
                    ConstraintRules(declarations)
                        .type_constraint(
                            ReturnTypeRequirement(returns).type_constraint(),
                            context.template_parameter_type(
                                {.depth = context.scope().template_levels()}));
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
            DeclarationRules declarations(context);
            auto e = ConstraintRules(declarations)
                         .clause_expression(
                             syntax::nested_requirement_expression(r), true);
            if (!e)
                return e.failure();
            return new (context)
                RequirementNode(r, RequirementKind::Nested, *e);
        },
    });
}

} // namespace cplusplus::sema2
