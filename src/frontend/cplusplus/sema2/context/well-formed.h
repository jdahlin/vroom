/*
 * well-formed.h: an analysis tried for its answer alone: "the expression
 * is well-formed" of [meta.unary.prop]/9, and whether a defaulted special
 * member function's overload resolution finds a usable function
 * ([class.copy.ctor]/10, [class.copy.assign]/7).
 */
#pragma once

#include "context.h"
#include "restore.h"

namespace cplusplus::sema2
{

/* [meta.unary.prop]/9: "the expression is well-formed": none, when the
   analysis of it reports an error; a refusal is no answer, and stays one.
   `chose_none`: the error is that overload resolution found no function */
template <typename Analyse>
Analysed<Optional<Expression>> well_formed(Context &context, Analyse analyse,
                                           bool &chose_none)
{
    Restore<uint32_t> operand_of(context.within.unevaluated,
                                 context.within.unevaluated + 1);
    /* (access is part of the answer, also in a template argument or a
       decl-specifier, whose own names' access is checked later) */
    Restore<bool> immediate(context.defer_access, false);
    Diagnostics::Trap trap(context);
    uint32_t refused = context.refusals();
    Analysed<Expression> made = analyse();
    bool failed = trap.sprung() && context.refusals() == refused;
    chose_none = trap.chose_none();
    trap.answered();
    if (failed)
        return Optional<Expression>(none_value);
    if (!made)
        return made.failure();
    return Optional<Expression>(*made);
}

template <typename Analyse>
Analysed<Optional<Expression>> well_formed(Context &context, Analyse analyse)
{
    bool chose_none = false;
    return well_formed(context, analyse, chose_none);
}

} // namespace cplusplus::sema2
