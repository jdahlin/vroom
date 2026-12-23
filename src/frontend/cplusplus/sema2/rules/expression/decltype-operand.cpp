/*
 * decltype-operand.cpp: [dcl.type.decltype] (the header's).
 */
#include "decltype-operand.h"
#include "../class/access.h"
#include "../template/templates.h"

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
    if (context.decltype_unevaluated == 0 ||
        context.unevaluated != context.decltype_unevaluated)
        return complete_result(context, result);
    if (result.type.as_class())
        context.decltype_calls.append(result);
    return done;
}

DecltypeOperand::DecltypeOperand(Context &context)
    : context(context),
      unevaluated(context.unevaluated, context.unevaluated + 1),
      of_operand(context.decltype_unevaluated, context.unevaluated),
      first(context.decltype_calls.size())
{
}

DecltypeOperand::~DecltypeOperand()
{
    context.decltype_calls.truncate(first);
}

/* `e` is the call whose result `result` is */
static bool is_call_of(Expression e, const CallResult &result)
{
    if (!(e.where() == result.at))
        return false;
    if (e.kind() == ExpressionKind::IndirectCall)
        return !result.chosen;
    return (e.kind() == ExpressionKind::Call ||
            e.kind() == ExpressionKind::MemberCall) &&
           result.chosen && e.called() == *result.chosen;
}

Checked DecltypeOperand::finish(Expression e)
{
    while (e.kind() == ExpressionKind::Comma)
        e = e.right();
    /* (completing a class may find more calls) */
    for (uint32_t i = first; i < context.decltype_calls.size(); i++) {
        CallResult result = context.decltype_calls[i];
        if (is_call_of(e, result))
            continue;
        if (Checked checked = complete_result(context, result); !checked)
            return checked;
    }
    return done;
}

} // namespace cplusplus::sema2
