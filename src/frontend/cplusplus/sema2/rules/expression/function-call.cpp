/*
 * function-call.cpp: [expr.call] Function call.
 *
 *     postfix-expression:
 *         postfix-expression ( expression-list_opt )
 */
#include "expressions.h"
#include "../conversion/standard-conversions.h"
#include "../initialization/initialization.h"
#include "../overload/overload-resolution.h"

namespace cplusplus::sema2
{

/* [expr.post]: the postfix-expressions analysed so far */
Analysed<Expression>
ExpressionRules::postfix_operation(PostfixOperation written)
{
    if (auto call = written.call()) {
        if (call.callee().keyword() != StandardKeyword::None ||
            call.callee().extension_keyword() != ExtensionKeyword::None)
            return type_conversion(written, call.callee(), call.arguments());
        /* [expr.type.conv]/1: a simple-type-specifier followed by a
           parenthesized expression-list is a type conversion (of an
           enumeration or a typedef-name here; a class's is refused there) */
        if (call.callee().is_identifier())
            if (auto named =
                    context.unqualified_lookup(context.name(call.callee()))
                        .first();
                named && (named->as_enumeration() || named->as_type_alias()))
                return type_conversion(written, call.callee(),
                                       call.arguments());
        return function_call(call);
    }
    if (auto cast = written.named_cast())
        return named_cast(written, cast);
    if (auto conversion = written.type_conversion()) {
        if (conversion.braced())
            return context.not_yet(written, "expr.type.conv",
                                   "a type conversion of a "
                                   "braced-init-list");
        return type_conversion(written, conversion.type(),
                               conversion.arguments());
    }
    return context.not_yet(written, "expr.post", "a postfix-expression");
}

/* [expr.call]/1: "A function call is a postfix expression followed by
   parentheses containing a possibly empty, comma-separated list of
   initializer-clauses which constitute the arguments to the function."
   Of a callee that is an unqualified name of functions alone */
Analysed<Expression>
ExpressionRules::function_call(PostfixOperationCall written)
{
    SyntaxElement callee = written.callee();
    if (!callee.is_identifier())
        return context.not_yet(callee, "expr.call",
                               "a call of anything but a name");

    ScratchFrame<SyntaxElement> written_arguments(context.scratch);
    syntax::expression_list_items(written.arguments(), &written_arguments);
    ScratchFrame<Expression> arguments(context.scratch);
    for (SyntaxElement argument : written_arguments) {
        if (argument.is(PreprocessingOpOrPunc::Ellipsis))
            return context.not_yet(argument, "temp.variadic",
                                   "a pack expansion");
        auto analysed = expression(argument);
        if (!analysed)
            return analysed.failure();
        /* [expr.call]/7, [conv.array]/1: an array argument is converted
           to a pointer (overload resolution compares the arguments'
           types as values; [over.ics.scs]/3: the array-to-pointer
           conversion is an Exact Match) */
        Type type = analysed->type();
        if (type.as_array()) {
            auto decayed =
                InitializationRules(context).pointer_value(*analysed);
            if (!decayed)
                return decayed.failure();
            analysed = *decayed;
            type = analysed->type();
        }
        /* [basic.lookup.argdep]/1: an argument of class type adds the
           functions of its associated namespaces */
        if (type.as_class())
            return context.not_yet(callee, "basic.lookup.argdep",
                                   "a call with an argument of class type");
        arguments.append(*analysed);
    }

    /* [over.call.func]/3: "the name is looked up in the context of the
       function call following the normal rules for name lookup": the
       candidates are the functions it finds, in one scope */
    Name name = context.name(callee);
    LookupResult found = context.unqualified_lookup(name);
    if (found.empty()) {
        /* [lex.name]/3: a reserved name is the implementation's: a
           builtin, which sema2 declares none of yet */
        if (context.is_reserved(name))
            return context.not_yet(callee, "lex.name",
                                   "a builtin of the implementation");
        return undeclared(callee, name);
    }
    OverloadResolution resolution(context, context.location(callee), name,
                                  arguments);
    for (Declaration d : found) {
        if (d.as_template())
            return context.not_yet(callee, "temp.over",
                                   "a call of a function template");
        auto function = d.as_function();
        if (!function)
            return context.not_yet(callee, "expr.call",
                                   "a call of anything but a function");
        resolution.consider(*function);
    }
    auto best = resolution.best_viable_function();
    if (!best)
        return best.failure();
    /* [expr.const]/13: "An expression or conversion is an immediate
       invocation if it is a potentially-evaluated explicit or implicit
       invocation of an immediate function" */
    if (best->constexpr_kind() == ConstexprKind::Consteval)
        return context.not_yet(callee, "expr.const", "an immediate invocation");

    /* [expr.call]/7: "When a function is called, each parameter
       ([dcl.fct]) is initialized ([dcl.init], [class.copy.ctor]) with its
       corresponding argument"; /12: the rest through the ellipsis: "The
       lvalue-to-rvalue ([conv.lval]), array-to-pointer ([conv.array]), and
       function-to-pointer ([conv.func]) standard conversions are performed
       on the argument expression", then the integral promotion */
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Argument, .written = callee});
    ScratchFrame<Expression> converted(context.scratch);
    uint32_t at = 0;
    for (Parameter parameter : best->parameters()) {
        auto value =
            initialization.copy_initialize(parameter.type, arguments[at++]);
        if (!value)
            return value.failure();
        converted.append(*value);
    }
    ConversionRules conversions(context);
    for (; at < arguments.size(); at++) {
        Expression argument = arguments[at];
        Type type = argument.type();
        if (!type.is_arithmetic() && !type.as_pointer() && !type.as_array() &&
            !type.as_function_type())
            return context.not_yet(written_arguments[at], "expr.call",
                                   "passing this type through an ellipsis");
        auto value = initialization.pointer_value(argument);
        if (!value)
            return value.failure();
        auto promoted = conversions.promote(*value);
        if (!promoted)
            return promoted.failure();
        converted.append(*promoted);
    }
    return context.call(context.location(callee), *best, converted);
}

} // namespace cplusplus::sema2
