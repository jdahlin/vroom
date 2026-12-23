/*
 * noexcept.cpp: [expr.unary.noexcept]
 *
 *     noexcept-expression:
 *         noexcept ( expression )
 *
 * and [except.spec]/6, which expressions are potentially-throwing.
 */
#include "../class/defaulted-comparison.h"
#include "../../context/exception-specification.h"
#include "../../context/restore.h"
#include "expressions.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"

namespace cplusplus::sema2
{

/* [except.spec]/13.1: the exception specification of a function that `found`
   calls is needed: whether it is known now, `found` to be asked again (one
   is not when that failed or is still to come) */
static bool made_known(Context &context, const OperandEffects &found)
{
    /* (a failure is diagnosed) */
    if (found.uninstantiated)
        return static_cast<bool>(
            TemplateRules(context).member_initializer(*found.uninstantiated));
    if (!found.unknown || found.unknown->parameters().exception_state() !=
                              ExceptionState::Uninstantiated)
        return false;
    /* (a failure is in the state) */
    (void)TemplateRules(context).exception_needed(*found.unknown);
    return found.unknown->parameters().exception_state() !=
           ExceptionState::Uninstantiated;
}

/* what `e` does, `temporary`: destroying the temporary object it may be
   too */
static OperandEffects known_effects(Context &context, Expression e,
                                    bool temporary)
{
    for (;;) {
        OperandEffects found;
        if (temporary)
            found = temporary_effects(e);
        else
            found = operand_effects(e);
        if (!made_known(context, found))
            return found;
    }
}

Analysed<bool> ExpressionRules::nothrow_destructible(Location at, Class c)
{
    OperandEffects found = destructor_effects(c);
    while (made_known(context, found))
        found = destructor_effects(c);
    if (found.unknown)
        return exception_unknown(at, *found.unknown);
    return !found.throwing;
}

Analysed<bool> ExpressionRules::potentially_throwing(Expression e)
{
    /* (a prvalue operand is a temporary object: noexcept(T{})) */
    OperandEffects found = known_effects(context, e, true);
    if (found.unknown)
        return exception_unknown(e.where(), *found.unknown);
    return found.throwing;
}

Analysed<bool> ExpressionRules::initialization_throws(Expression e)
{
    OperandEffects found = known_effects(context, e, false);
    if (found.unknown)
        return exception_unknown(e.where(), *found.unknown);
    return found.throwing;
}

bool ExpressionRules::may_have_side_effects(Context &context, Expression e)
{
    OperandEffects found = known_effects(context, e, false);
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
    Restore<uint32_t> operand_of(context.within.unevaluated,
                                 context.within.unevaluated + 1);
    SyntaxElement written_operand = syntax::noexcept_operand(written);
    if (!written_operand)
        return context.not_yet(written, "expr.unary.noexcept",
                               "this noexcept-expression");
    auto operand = expression(written_operand);
    if (!operand)
        return operand.failure();
    /* (the exception specification of a defaulted comparison is its
       definition's: [except.spec]/11) */
    Expression called = *operand;
    while (called.kind() == ExpressionKind::Unary ||
           called.kind() == ExpressionKind::Conversion)
        called = called.operand();
    if (called.kind() == ExpressionKind::Call ||
        called.kind() == ExpressionKind::MemberCall)
        ComparisonRules::needed(context, called.called(), operand->where());
    /* [impl.clang] -Wunevaluated-expression: an effect the unevaluated
       operand does not have */
    if (temporary_effects(*operand).side_effects)
        context.warning(operand->where(), "unevaluated-expression",
                        "expression with side effects has no effect in an "
                        "{} context",
                        "unevaluated");
    return noexcept_of(context.location(written), *operand);
}

Analysed<Expression> ExpressionRules::noexcept_of(Location at,
                                                  Expression operand)
{
    OperandEffects found = known_effects(context, operand, true);
    if (found.unknown && !operand.is_type_dependent() &&
        found.unknown->parameters().exception_state() !=
            ExceptionState::Dependent)
        return exception_unknown(at, *found.unknown);
    return new (context) NoexceptResult(
        at, Type::fundamental(FundamentalType::Bool), operand, !found.throwing);
}

/* clang's messages of an exception specification needed before it is
   known */
Failed ExpressionRules::exception_unknown(Location at, Function needed)
{
    switch (needed.parameters().exception_state()) {
    case ExceptionState::Unparsed:
        return context.ill_formed(at, "class.mem",
                                  "exception specification is not available "
                                  "until end of class definition");
    case ExceptionState::Finding:
        return context.ill_formed(at, "except.spec",
                                  "exception specification of '{}' uses itself",
                                  needed.name());
    case ExceptionState::Diagnosed:
        return Failed{Failure::Diagnosed};
    case ExceptionState::Unsupported:
        return Failed{Failure::Unsupported};
    case ExceptionState::Dependent:
    case ExceptionState::Uninstantiated:
    case ExceptionState::Known:
        break;
    }
    return context.not_yet(at, "except.spec",
                           "this function's exception specification here");
}

/* [except.spec]/13: "An exception specification is considered to be needed
   when: ... in an expression, the function is the unique lookup result or
   the selected member of a set of overloaded functions" (a template's own
   may stay dependent) */
Analysed<Type> ExpressionRules::needed_type(Location at, Function named)
{
    if (Checked known = TemplateRules(context).exception_needed(named); !known)
        return known.failure();
    ExceptionState state = named.parameters().exception_state();
    if (state != ExceptionState::Known && state != ExceptionState::Dependent)
        return exception_unknown(at, named);
    return context.type_of(named);
}

} // namespace cplusplus::sema2
