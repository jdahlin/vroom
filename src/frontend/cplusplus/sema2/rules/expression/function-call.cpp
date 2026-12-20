/*
 * function-call.cpp: [expr.call] Function call.
 *
 *     postfix-expression:
 *         postfix-expression ( expression-list_opt )
 */
#include "expressions.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [expr.post]: the postfix-expressions analysed so far */
Analysed<Expression>
ExpressionRules::postfix_operation(PostfixOperation written)
{
    if (auto call = written.call())
        return function_call(call);
    return context.not_yet(written, "expr.post", "a postfix-expression");
}

/* [over.match.viable]/2: "If there are m arguments in the list, all
   candidate functions having exactly m parameters are viable"; with an
   ellipsis, those of fewer (/2.2); default arguments (/2.3) are not
   analysed yet */
static bool viable_by_count(Function f, uint32_t arguments)
{
    ParameterList parameters = f.parameters();
    if (parameters.size() == arguments)
        return true;
    return parameters.variadic() && parameters.size() < arguments;
}

/* [over.ics.scs]/3: every argument's implicit conversion sequence to its
   parameter is the identity (the same type: [over.best.ics]/6, an
   lvalue-to-rvalue conversion is an exact match too); the arguments past
   the parameters go through the ellipsis ([over.ics.ellipsis]) */
static bool exact_match(Function f, const OwnedArray<Expression> &arguments)
{
    uint32_t at = 0;
    for (Parameter parameter : f.parameters())
        if (!(parameter.type == arguments[at++].type()))
            return false;
    return true;
}

static bool uses_ellipsis(Function f, uint32_t arguments)
{
    return f.parameters().size() < arguments;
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

    OwnedArray<SyntaxElement> written_arguments;
    syntax::expression_list_items(written.arguments(), &written_arguments);
    OwnedArray<Expression> arguments;
    for (SyntaxElement argument : written_arguments) {
        if (argument.is(PreprocessingOpOrPunc::Ellipsis))
            return context.not_yet(argument, "temp.variadic",
                                   "a pack expansion");
        auto analysed = expression(argument);
        if (!analysed)
            return none_value;
        arguments.append(*analysed);
    }
    /* [basic.lookup.argdep]/1: an argument of class type adds the
       functions of its associated namespaces */
    for (Expression argument : arguments)
        if (argument.type().as_class())
            return context.not_yet(callee, "basic.lookup.argdep",
                                   "a call with an argument of class type");

    /* [over.call.func]/3: "the name is looked up in the context of the
       function call following the normal rules for name lookup": the
       candidates are the functions it finds, in one scope */
    Name name = context.name(callee);
    auto region = context.lookup_scope(name);
    if (!region)
        return context.ill_formed(callee, "basic.lookup.unqual",
                                  "a name that is not declared");
    OwnedArray<Function> viable;
    for (Declaration d : *region) {
        if (!(d.name() == name))
            continue;
        if (d.as_template())
            return context.not_yet(callee, "temp.over",
                                   "a call of a function template");
        auto function = d.as_function();
        if (!function)
            return context.not_yet(callee, "expr.call",
                                   "a call of anything but a function");
        if (viable_by_count(*function, arguments.size()))
            viable.append(*function);
    }
    /* [over.match]/3: "If a best viable function exists and is
       unique, overload resolution succeeds"; else the program is
       ill-formed (clang: "no matching function for call") */
    if (viable.empty())
        return context.ill_formed(callee, "over.match.viable",
                                  "no matching function for the call");
    /* [over.match.best]/2: a function whose every argument is an exact
       match, through no ellipsis, is not worse than any other for any
       argument ([over.ics.rank]/2: an ellipsis conversion sequence is the
       worst), and better than one that needs a conversion or the
       ellipsis; two such have the same conversion sequences, so neither
       is better (f(int) and f(int, ...) called with one int).  One alone
       through an ellipsis has no rival */
    OwnedArray<Function> exact;
    for (Function f : viable)
        if (!uses_ellipsis(f, arguments.size()) && exact_match(f, arguments))
            exact.append(f);
    /* [over.match.best]/3: "If there is exactly one viable function that
       is a better function than all other viable functions, then it is
       the one selected by overload resolution; otherwise the call is
       ill-formed" (clang: "call to 'f' is ambiguous") */
    if (exact.size() > 1)
        return context.ill_formed(callee, "over.match.best",
                                  "the call is ambiguous");
    Optional<Function> best;
    if (exact.size() == 1)
        best = exact[0];
    else if (viable.size() == 1 && exact_match(viable[0], arguments))
        best = viable[0];
    if (!best)
        return context.not_yet(callee, "over.match.best",
                               "overload resolution that ranks "
                               "conversion sequences");
    /* [expr.const]/13: "An expression or conversion is an immediate
       invocation if it is a potentially-evaluated explicit or implicit
       invocation of an immediate function" */
    if (best->constexpr_kind() == ConstexprKind::Consteval)
        return context.not_yet(callee, "expr.const", "an immediate invocation");

    /* [expr.call]/7: "each parameter shall be initialized with its
       corresponding argument"; /12: the rest through the ellipsis, after
       "the lvalue-to-rvalue, array-to-pointer, and function-to-pointer
       standard conversions" (int is not promoted further) */
    InitializationRules initialization(context);
    OwnedArray<Expression> converted;
    uint32_t at = 0;
    for (Parameter parameter : best->parameters()) {
        auto value =
            initialization.copy_initialize(parameter.type, arguments[at++]);
        if (!value)
            return none_value;
        converted.append(*value);
    }
    for (; at < arguments.size(); at++) {
        Expression argument = arguments[at];
        if (!argument.type().is_int())
            return context.not_yet(written_arguments[at], "expr.call",
                                   "passing this type through an ellipsis");
        if (argument.is_prvalue())
            converted.append(argument);
        else
            converted.append(context.lvalue_to_rvalue(argument));
    }
    return context.call(context.location(callee), *best, converted);
}

} // namespace cplusplus::sema2
