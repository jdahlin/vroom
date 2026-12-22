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
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* [except.spec]/2: "In a noexcept-specifier, the constant-expression, if
   supplied, shall be a contextually converted constant expression of type
   bool ([expr.const]); that constant expression is the exception
   specification of the function type in which the noexcept-specifier
   appears. ... The noexcept-specifier noexcept without a
   constant-expression is equivalent to the noexcept-specifier
   noexcept(true)." */
Checked DeclarationRules::noexcept_specifier(SyntaxElement written,
                                             FunctionParameters &list)
{
    list.noexcept_written = true;
    if (!syntax::is_noexcept_specifier(written))
        return context.not_yet(written, "except.spec",
                               "a dynamic-exception-specification");
    /* (noexcept alone; [diff.cpp17.except]/1: throw ( ), which clang still
       takes as noexcept(true) [impl.clang]) */
    SyntaxElement argument = syntax::noexcept_argument(written);
    if (!argument) {
        list.non_throwing = true;
        return done;
    }
    auto analysed = ExpressionRules(context).expression(argument);
    if (!analysed)
        return analysed.failure();
    /* [temp.dep.constexpr]: known when instantiated */
    if (analysed->is_type_dependent() || analysed->is_value_dependent()) {
        list.noexcept_operand = analysed->index();
        return done;
    }
    auto value = exception_specification(context.location(argument), *analysed);
    if (!value)
        return value.failure();
    list.non_throwing = *value;
    return done;
}

/* ... the value of its constant-expression, written at `argument` */
Analysed<bool> DeclarationRules::exception_specification(Location argument,
                                                         Expression operand)
{
    InitializationRules initialization(context);
    auto prvalue = initialization.pointer_value(operand);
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

/* [temp.inst]/15: "The noexcept-specifier of a function template
   specialization is not instantiated along with the function declaration; it
   is instantiated when needed": when `used` is called or named */
Checked DeclarationRules::exception_specification_needed(Function used)
{
    auto pattern = used.parameters().noexcept_operand();
    if (!pattern || used.scope().is_templated())
        return done;
    /* (its value needed for itself: none yet) */
    context.set_exception_specification(used, false);
    auto operand =
        TemplateRules(context).function_default_argument(used, *pattern);
    if (!operand)
        return operand.failure();
    auto value = exception_specification(used.where(), *operand);
    if (!value)
        return value.failure();
    context.set_exception_specification(used, *value);
    return done;
}

} // namespace cplusplus::sema2
