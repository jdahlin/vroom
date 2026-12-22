/*
 * noexcept.cpp: [expr.unary.noexcept]
 *
 *     noexcept-expression:
 *         noexcept ( expression )
 *
 * and [except.spec]/6, which expressions are potentially-throwing.
 */
#include "../../context/exception-specification.h"
#include "../../context/restore.h"
#include "expressions.h"
#include "../../context/expression-nodes.h"

namespace cplusplus::sema2
{

bool ExpressionRules::potentially_throwing(Expression e)
{
    /* (a prvalue operand is a temporary object: noexcept(T{})) */
    return temporary_effects(e).throwing;
}

bool ExpressionRules::may_have_side_effects(Expression e)
{
    OperandEffects found = operand_effects(e);
    return found.side_effects || found.calls;
}

/* [expr.unary.noexcept]/1: "The noexcept operator determines whether the
   evaluation of its operand, which is an unevaluated operand
   ([expr.prop]), can throw an exception ([except.throw])."  /2: "The
   result of the noexcept operator is a prvalue of type bool."  /3: "The
   result of the noexcept operator is true unless the expression is
   potentially-throwing ([except.spec])." */
Analysed<Expression>
ExpressionRules::noexcept_expression(NoexceptExpression written)
{
    Restore<uint32_t> operand_of(context.unevaluated, context.unevaluated + 1);
    SyntaxElement written_operand = syntax::noexcept_operand(written);
    if (!written_operand)
        return context.not_yet(written, "expr.unary.noexcept",
                               "this noexcept-expression");
    auto operand = expression(written_operand);
    if (!operand)
        return operand.failure();
    /* [impl.clang] -Wunevaluated-expression: an effect the unevaluated
       operand does not have */
    OperandEffects found = temporary_effects(*operand);
    if (found.side_effects)
        context.warning(operand->where(), "unevaluated-expression",
                        "expression with side effects has no effect in an "
                        "{} context",
                        "unevaluated");
    return new (context)
        NoexceptResult(written, Type::fundamental(FundamentalType::Bool),
                       *operand, !found.throwing);
}

} // namespace cplusplus::sema2
