/*
 * noexcept.cpp: [expr.unary.noexcept]
 *
 *     noexcept-expression:
 *         noexcept ( expression )
 *
 * and [except.spec]/6, which expressions are potentially-throwing.
 */
#include "expressions.h"

namespace cplusplus::sema2
{

/* [except.spec]/6: "An expression E is potentially-throwing if ... E is a
   function call ([expr.call]) whose postfix-expression has a function
   type, or a pointer-to-function type, with a potentially-throwing
   exception specification, or ... any of the immediate subexpressions
   ([intro.execution]) of E is potentially-throwing."  (The model has no
   throw-expression, dynamic_cast, typeid or implicit call: no class has a
   user-provided special member, no conversion calls a function.) */
static bool potentially_throwing(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Literal:
    case ExpressionKind::Name:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
        return false;
    case ExpressionKind::Call: {
        if (!e.called().parameters().non_throwing())
            return true;
        bool throwing = false;
        for (Expression argument : e.arguments())
            throwing = throwing || potentially_throwing(argument);
        return throwing;
    }
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
        return potentially_throwing(e.operand());
    case ExpressionKind::Binary:
        return potentially_throwing(e.left()) ||
               potentially_throwing(e.right());
    case ExpressionKind::Assignment:
        return potentially_throwing(e.assigned_object()) ||
               potentially_throwing(e.assigned_value());
    }
    return true;
}

/* [impl.clang] an effect the expression surely has: an assignment (a
   call's are only possible ones) */
static bool has_side_effects(Expression e)
{
    switch (e.kind()) {
    case ExpressionKind::Assignment:
        return true;
    case ExpressionKind::Literal:
    case ExpressionKind::Name:
    case ExpressionKind::Assigned:
    case ExpressionKind::TypeTrait:
    case ExpressionKind::Noexcept:
        return false;
    case ExpressionKind::Call: {
        bool effects = false;
        for (Expression argument : e.arguments())
            effects = effects || has_side_effects(argument);
        return effects;
    }
    case ExpressionKind::LvalueToRvalue:
    case ExpressionKind::Conversion:
    case ExpressionKind::AddressOf:
    case ExpressionKind::Indirection:
    case ExpressionKind::Unary:
        return has_side_effects(e.operand());
    case ExpressionKind::Binary:
        return has_side_effects(e.left()) || has_side_effects(e.right());
    }
    return false;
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
    std::array<SyntaxElement, 4> parts{};
    uint32_t count = 0;
    for (SyntaxElement e : written.elements()) {
        if (count == parts.size())
            return context.not_yet(written, "expr.unary.noexcept",
                                   "this noexcept-expression");
        parts[count++] = e;
    }
    if (count != 4)
        return context.not_yet(written, "expr.unary.noexcept",
                               "this noexcept-expression");
    auto operand = expression(parts[2]);
    if (!operand)
        return operand.failure();
    /* [impl.clang] -Wunevaluated-expression: an effect the unevaluated
       operand does not have */
    if (has_side_effects(*operand))
        context.warning(operand->where(), "unevaluated-expression",
                        "expression with side effects has no effect in an "
                        "{} context",
                        "unevaluated");
    return context.noexcept_result(context.location(written),
                                   Type::fundamental(FundamentalType::Bool),
                                   *operand, !potentially_throwing(*operand));
}

} // namespace cplusplus::sema2
