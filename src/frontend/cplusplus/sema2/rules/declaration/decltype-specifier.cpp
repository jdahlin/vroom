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
#include "../expression/decltype-operand.h"
#include "../expression/decltype-type.h"
#include "declarations.h"
#include "../expression/expressions.h"
#include "../../context/unexpanded.h"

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
    /* [dcl.type.decltype]/1: "The operand of the decltype specifier is an
       unevaluated operand" */
    SyntaxElement operand = syntax::decltype_operand(written);
    const Restore<bool> parenthesized(
        context.parenthesized_decltype,
        syntax::without_parentheses(operand).is_identifier() &&
            !operand.is_identifier());
    ExpressionRules expressions(context);
    DecltypeOperand analysed(context);
    auto e = expressions.expression(operand);
    if (!e)
        return e.failure();
    if (Checked checked = analysed.finish(*e); !checked)
        return checked.failure();
    /* [temp.over.link]/5: two lambda-expressions are never equivalent, which
       a declared type without them would not say (in a block no type is
       compared with another declaration's) */
    if (context.scope().is_templated() &&
        context.scope().kind() != ScopeKind::Block &&
        e->kind() != ExpressionKind::Lambda && holds_lambda(*e))
        return context.dependent_decltype(*e);
    /* [impl.clang] a statement expression's statements are known in each
       instantiation */
    if (context.scope().is_templated() &&
        e->kind() == ExpressionKind::StatementExpression)
        return context.dependent_decltype(*e);
    /* [temp.type]/4: "If an expression e is type-dependent, decltype(e)
       denotes a unique dependent type."; in a signature, one of any
       operand that involves a template parameter is kept to be substituted,
       which may fail ([temp.deduct]/8: decltype((void)f(T()))).  A
       parameter's or variable's name elsewhere is of its own type */
    bool named = e->kind() == ExpressionKind::Name && e->parentheses() == 0 &&
                 !e->type().is_undeduced() && !e->type().as_deduced_class();
    /* ([impl.clang]: `decltype(requires { ... })` is no bool until the
       requirements are known, two of them different types) */
    bool required = e->kind() == ExpressionKind::Requires &&
                    e->is_value_dependent() &&
                    context.scope().kind() != ScopeKind::Block;
    if ((e->is_type_dependent() && !named) || required ||
        (context.collecting_obligations && e->involves_template_parameter()) ||
        (context.pack_named && has_unexpanded_pack(context, *e)))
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
    Type kept = decltype_of_operand(context, *e, e->parentheses() != 0);
    context.keeps_written_parameters(kept);
    context.carry_pointer(kept);
    return kept;
}

} // namespace cplusplus::sema2
