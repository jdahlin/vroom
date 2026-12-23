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

Analysed<Type>
DeclarationRules::decltype_specifier(DecltypeSpecifier written,
                                     Optional<AliasAlignment &> alias)
{
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    /* [dcl.type.decltype]/1: "The operand of the decltype specifier is an
       unevaluated operand" */
    SyntaxElement operand = syntax::decltype_operand(written);
    ExpressionRules expressions(context);
    Restore<uint32_t> of_operand(context.decltype_unevaluated,
                                 context.unevaluated);
    Restore<Context::CallResult> unchecked(context.unchecked_result, {});
    auto e = expressions.expression(operand);
    if (!e)
        return e.failure();
    if (Checked checked = expressions.decltype_result(*e); !checked)
        return checked.failure();
    /* [temp.over.link]/5: two lambda-expressions are never equivalent, which
       a declared type without them would not say */
    if (context.scope().is_templated() && e->kind() != ExpressionKind::Lambda &&
        holds_lambda(*e))
        return context.not_yet(operand, "temp.over.link",
                               "decltype of an expression with a "
                               "lambda-expression in a template");
    /* (a lambda's return type or a redeclaration of such a type in a
       template is not yet what clang makes it) */
    if (context.scope().is_templated() &&
        e->kind() == ExpressionKind::StatementExpression)
        return context.not_yet(operand, "ext:gnu_statement_expressions",
                               "decltype of a statement expression in a "
                               "template");
    /* [temp.type]/4: "If an expression e is type-dependent, decltype(e)
       denotes a unique dependent type."; in a signature, one of any
       operand that involves a template parameter is kept to be substituted,
       which may fail ([temp.deduct]/8: decltype((void)f(T()))).  A
       parameter's or variable's name elsewhere is of its own type */
    bool named = e->kind() == ExpressionKind::Name && e->parentheses() == 0 &&
                 !(e->type() == context.dependent_type());
    if ((e->is_type_dependent() && !named) ||
        (context.collecting_obligations && e->involves_template_parameter()))
        return context.dependent_decltype(*e);
    /* (E1.E2 of a static member or enumerator, E1 evaluated first) */
    if (e->kind() == ExpressionKind::Comma && e->parentheses() == 0 &&
        !operand.is_token() && PostfixOperation::accepts(operand.kind()))
        e = e->right();
    /* [impl.clang]: several components are an lvalue where the vector is */
    if (e->kind() == ExpressionKind::VectorOperation &&
        e->vector_operator() == VectorOperator::Swizzle)
        return context.not_yet(operand, "ext:clang_ext_vector_type",
                               "decltype of several vector components");
    if (alias) {
        auto carried = expression_alias(context, *e);
        if (!carried)
            return context.not_yet(operand, "ext:gnu_attributes",
                                   "decltype of an expression that may be "
                                   "of a typedef-name of another alignment");
        *alias = *carried;
    }
    return decltype_of_operand(context, *e, e->parentheses() != 0);
}

} // namespace cplusplus::sema2
