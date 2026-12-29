/*
 * decltype-operand.cpp: [dcl.type.decltype] (the header's).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_expression;
import :rules_class;
import :rules_template;

extern "C++" {

namespace cplusplus::sema2
{

static Checked complete_result(Context &context, const CallResult &result)
{
    auto c = result.type.as_class();
    if (!c)
        return done;
    /* [basic.def.odr]/12.9: "A class type T must be complete if ... a
       function with a return type or argument type of type T is defined
       ... or called" */
    if (Checked made = TemplateRules(context).complete(*c); !made)
        return made.failure();
    /* ([temp.res]/8: a member class of the current instantiation defined
       later) */
    if (!c->is_defined() && !result.type.is_instantiation_dependent()) {
        if (!result.chosen)
            return context.ill_formed(
                result.incomplete_at, "expr.call",
                "calling function with incomplete return type '{}'",
                result.type);
        Failed failed =
            context.ill_formed(result.incomplete_at, "expr.call",
                               "calling '{}' with incomplete return type '{}'",
                               result.chosen->name(), result.type);
        context.note(result.chosen->where(), "'{}' declared here",
                     result.chosen->name());
        /* (used all the same: its definition's errors follow) */
        (void)TemplateRules(context).use(*result.chosen, result.incomplete_at);
        return failed;
    }
    return AccessRules(context).destructor_accessible(
        result.at, *c, AccessRules::Destroyed::Temporary);
}

Checked call_result(Context &context, const CallResult &result)
{
    if (context.within.decltype_unevaluated == 0 ||
        context.within.unevaluated != context.within.decltype_unevaluated)
        return complete_result(context, result);
    if (result.type.as_class())
        context.decltype_calls.append(result);
    return done;
}

/* the function `call` calls (none: through a pointer) */
static Optional<Function> called_function(Expression call)
{
    if (call.kind() == ExpressionKind::IndirectCall)
        return none_value;
    return call.called();
}

Expression call_made(Context &context, Expression call)
{
    if (context.within.decltype_unevaluated == 0 ||
        context.within.unevaluated != context.within.decltype_unevaluated ||
        !call.type().as_class())
        return call;
    /* (the calls its arguments' conversions made have theirs) */
    for (uint32_t i = context.decltype_calls.size(); i-- > 0;) {
        CallResult result = context.decltype_calls[i];
        if (result.call || !(result.at == call.where()) ||
            !(result.chosen == called_function(call)))
            continue;
        result.call = call.index();
        context.decltype_calls[i] = result;
        break;
    }
    return call;
}

DecltypeOperand::DecltypeOperand(Context &context)
    : context(context),
      unevaluated(context.within.unevaluated, context.within.unevaluated + 1),
      of_operand(context.within.decltype_unevaluated,
                 context.within.unevaluated),
      first(context.decltype_calls.size())
{
}

DecltypeOperand::~DecltypeOperand()
{
    context.decltype_calls.truncate(first);
}

Checked DecltypeOperand::finish(Expression e)
{
    while (e.kind() == ExpressionKind::Comma)
        e = e.right();
    /* (completing a class may find more calls) */
    for (uint32_t i = first; i < context.decltype_calls.size(); i++) {
        CallResult result = context.decltype_calls[i];
        if (result.call == Optional<ExpressionIndex>(e.index()))
            continue;
        if (Checked checked = complete_result(context, result); !checked)
            return checked;
    }
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"
