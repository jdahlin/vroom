/*
 * exception-specification.cpp: [except.spec] a function declarator's
 * noexcept-specifier, the exception specification of its function type
 * ([dcl.fct]/8).
 *
 *     noexcept-specifier:
 *         noexcept ( constant-expression )
 *         noexcept
 *
 * (C++20 has no dynamic-exception-specification; [diff.cpp17.except]/1
 * removed throw ( ), which clang still takes as noexcept(true) [impl.clang])
 */
#include "declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [except.spec]/2: "In a noexcept-specifier, the constant-expression, if
   supplied, shall be a contextually converted constant expression of type
   bool ([expr.const]); that constant expression is the exception
   specification of the function type in which the noexcept-specifier
   appears. ... The noexcept-specifier noexcept without a
   constant-expression is equivalent to the noexcept-specifier
   noexcept(true)." */
Analysed<bool> DeclarationRules::noexcept_specifier(SyntaxElement written)
{
    if (!syntax::is_noexcept_specifier(written))
        return context.not_yet(written, "except.spec",
                               "a dynamic-exception-specification");
    /* (noexcept alone; [diff.cpp17.except]/1: throw ( ), which clang still
       takes as noexcept(true) [impl.clang]) */
    SyntaxElement argument = syntax::noexcept_argument(written);
    if (!argument)
        return true;
    /* [basic.scope.param]/1: it may name a parameter, which this analysis
       does not declare before the body */
    Restore<bool> later(context.after_first_parameter, true);
    auto analysed = ExpressionRules(context).expression(argument);
    if (!analysed)
        return analysed.failure();
    InitializationRules initialization(context);
    auto prvalue = initialization.pointer_value(*analysed);
    if (!prvalue)
        return prvalue.failure();
    Type type = prvalue->type();
    if (!type.is_integral())
        return context.not_yet(argument, "except.spec",
                               "a noexcept-specifier of other than an "
                               "integral value");
    auto value = initialization.constant_value(*prvalue);
    if (!value)
        return value.failure();
    if (!*value) {
        Failed failed = context.ill_formed(
            argument, "except.spec", "noexcept specifier argument is not a {}",
            "constant expression");
        initialization.explain_not_constant(*prvalue, type);
        return failed;
    }
    /* [expr.const]/10: a converted constant expression allows no
       narrowing conversion ([dcl.init.list]/7.4: an integer to bool is
       one, unless its value fits) */
    uint64_t v = **value;
    if (type.representation() != FundamentalType::Bool && v > 1) {
        common::Int128 shown = v;
        if (context.is_signed(type.representation()))
            shown = static_cast<int64_t>(v);
        return context.ill_formed(argument, "except.spec",
                                  "noexcept specifier argument evaluates to "
                                  "{}, which cannot be narrowed to type '{}'",
                                  shown,
                                  Type::fundamental(FundamentalType::Bool));
    }
    return v != 0;
}

} // namespace cplusplus::sema2
