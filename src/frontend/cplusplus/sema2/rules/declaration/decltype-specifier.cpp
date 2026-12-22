/*
 * decltype-specifier.cpp: [dcl.type.decltype] the type an expression's
 * form and value category denote.
 *
 *     decltype-specifier:
 *         decltype ( expression )
 *
 * A structured binding and a non-type template-parameter (/1.1, /1.2)
 * are not in the model yet: no expression names one.
 */
#include "../../context/restore.h"
#include "../expression/decltype-type.h"
#include "declarations.h"
#include "../expression/expressions.h"

namespace cplusplus::sema2
{

/* whether a lambda-expression is in `e` */
static bool holds_lambda(Expression e)
{
    if (e.kind() == ExpressionKind::Lambda)
        return true;
    if (e.kind() == ExpressionKind::Noexcept)
        return holds_lambda(e.operand());
    bool holds = false;
    for (Expression operand : e.operands())
        holds = holds || holds_lambda(operand);
    return holds;
}

Analysed<Type> DeclarationRules::decltype_specifier(DecltypeSpecifier written)
{
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    /* [dcl.type.decltype]/1: "The operand of the decltype specifier is an
       unevaluated operand" */
    SyntaxElement operand = syntax::decltype_operand(written);
    ExpressionRules expressions(context);
    auto e = expressions.expression(operand);
    if (!e)
        return e.failure();
    /* (its type alone would leave out whether E is valid with a template's
       arguments, [temp.deduct]/8) */
    bool names = e->kind() == ExpressionKind::Name ||
                 e->kind() == ExpressionKind::TemplateParameterValue;
    if (!names && e->is_value_dependent() &&
        !(e->type() == context.dependent_type()))
        return context.not_yet(operand, "temp.deduct",
                               "decltype of this dependent expression");
    /* [temp.over.link]/5: two lambda-expressions are never equivalent, which
       a declared type without them would not say */
    if (context.scope().is_templated() && e->kind() != ExpressionKind::Lambda &&
        holds_lambda(*e))
        return context.not_yet(operand, "temp.over.link",
                               "decltype of an expression with a "
                               "lambda-expression in a template");
    /* /1.3: "if E is an unparenthesized id-expression or an
       unparenthesized class member access, decltype(E) is the type of the
       entity named by E" */
    if (e->parentheses() == 0) {
        /* (E1.E2 of a static member or enumerator, E1 evaluated first) */
        if (e->kind() == ExpressionKind::Comma && !operand.is_token() &&
            PostfixOperation::accepts(operand.kind()))
            e = e->right();
        switch (e->kind()) {
        case ExpressionKind::Name:
            if (auto variable = e->named().as_variable())
                return variable->type();
            return e->type();
        case ExpressionKind::Enumerator:
            return e->type();
        case ExpressionKind::Member:
            return e->accessed_member().type();
        default:
            break;
        }
    }
    /* [impl.clang]: several components are an lvalue where the vector is */
    if (e->kind() == ExpressionKind::VectorOperation &&
        e->vector_operator() == VectorOperator::Swizzle)
        return context.not_yet(operand, "ext:clang_ext_vector_type",
                               "decltype of several vector components");
    return decltype_of_expression(context, *e);
}

} // namespace cplusplus::sema2
