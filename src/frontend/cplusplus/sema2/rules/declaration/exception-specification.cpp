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
    std::array<SyntaxElement, 4> parts{};
    uint32_t count = 0;
    for (SyntaxElement e : written.elements()) {
        if (count == parts.size())
            return context.not_yet(written, "except.spec",
                                   "this noexcept-specifier");
        parts[count++] = e;
    }
    if (count == 1 && parts[0].keyword() == StandardKeyword::Noexcept)
        return true;
    /* [diff.cpp17.except]/1: throw ( ), which the parser keeps as a
       noexcept-specifier, is noexcept(true) [impl.clang] */
    if (count == 3 && parts[0].keyword() == StandardKeyword::Throw)
        return true;
    if (count != 4 || parts[0].keyword() != StandardKeyword::Noexcept)
        return context.not_yet(written, "except.spec",
                               "a dynamic-exception-specification");
    SyntaxElement argument = parts[2];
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
    if (type.fundamental_type() != FundamentalType::Bool && v > 1) {
        common::Int128 shown = v;
        if (context.is_signed(type.fundamental_type()))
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
