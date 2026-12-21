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

Analysed<Type> DeclarationRules::decltype_specifier(DecltypeSpecifier written)
{
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    /* [dcl.type.decltype]/1: "The operand of the decltype specifier is an
       unevaluated operand" */
    SyntaxElement operand = written.identifier();
    if (!operand)
        operand = written.expression();
    ExpressionRules expressions(context);
    auto e = expressions.expression(operand);
    if (!e)
        return e.failure();
    /* /1.3: "if E is an unparenthesized id-expression or an
       unparenthesized class member access, decltype(E) is the type of the
       entity named by E" */
    if (e->parentheses() == 0) {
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
    return decltype_of_expression(context, *e);
}

} // namespace cplusplus::sema2
