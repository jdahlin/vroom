/*
 * overload-resolution.cpp: [over.match] Overload resolution:
 * [over.match.viable] viable functions, [over.ics.scs] the conversion
 * sequences the subset has, [over.match.best] the best viable function.
 */
#include "overload-resolution.h"

namespace cplusplus::sema2
{

/* [over.match.viable]/2: "If there are m arguments in the list, all
   candidate functions having exactly m parameters are viable"; with an
   ellipsis, those of fewer (/2.2); default arguments (/2.3) are not
   analysed yet */
bool OverloadResolution::viable_by_count(Function f) const
{
    ParameterList parameters = f.parameters();
    if (parameters.size() == arguments.size())
        return true;
    return parameters.variadic() && parameters.size() < arguments.size();
}

void OverloadResolution::consider(Function candidate)
{
    if (viable_by_count(candidate))
        viable.append(candidate);
}

/* [over.ics.scs]/3: every argument's implicit conversion sequence to its
   parameter is the identity (the same type: [over.best.ics]/6, an
   lvalue-to-rvalue conversion is an exact match too); the arguments past
   the parameters go through the ellipsis ([over.ics.ellipsis]) */
bool OverloadResolution::exact_match(Function f)
{
    uint32_t at_argument = 0;
    for (Parameter parameter : f.parameters()) {
        /* [over.ics.ref]: binding a reference parameter is a conversion
           sequence of its own, not the identity of the same type */
        if (parameter.type.as_reference()) {
            reference_parameter = true;
            return false;
        }
        /* (an argument's cv-qualifiers go with the lvalue-to-rvalue
           conversion, [conv.lval]/1; a parameter's top-level ones are
           not the function type's, [dcl.fct]/5) */
        if (!(parameter.type.unqualified() ==
              arguments[at_argument++].type().unqualified()))
            return false;
    }
    return true;
}

/* [over.ics.ellipsis]/1: an argument past the parameters is matched by
   the ellipsis */
bool OverloadResolution::uses_ellipsis(Function f) const
{
    return f.parameters().size() < arguments.size();
}

Analysed<Function> OverloadResolution::best_viable_function()
{
    /* [over.match]/3: with no viable function the call is ill-formed
       (clang: "no matching function for call") */
    if (viable.empty())
        return context.ill_formed(at, "over.match.viable",
                                  "no matching function for the call");
    /* [over.match.best]/2: a function whose every argument is an exact
       match, through no ellipsis, is not worse than any other for any
       argument ([over.ics.rank]/2: an ellipsis conversion sequence is the
       worst), and better than one that needs a conversion or the
       ellipsis; two such have the same conversion sequences, so neither
       is better (f(int) and f(int, ...) called with one int) */
    Optional<Function> exact;
    uint32_t exact_count = 0;
    for (Function f : viable)
        if (!uses_ellipsis(f) && exact_match(f)) {
            if (!exact)
                exact = f;
            exact_count++;
        }
    if (reference_parameter)
        return context.not_yet(at, "over.ics.ref",
                               "a call of a function with a reference "
                               "parameter");
    /* [over.match.best]/3: "If there is exactly one viable function that
       is a better function than all other viable functions, then it is
       the one selected by overload resolution; otherwise the call is
       ill-formed" (clang: "call to 'f' is ambiguous") */
    if (exact_count > 1)
        return context.ill_formed(at, "over.match.best",
                                  "the call is ambiguous");
    if (exact)
        return *exact;
    /* [over.match.best]/3: one viable function alone has no rival, by
       whatever conversions or ellipsis (initializing its parameters
       converts the arguments, [expr.call]/7, or finds there is no
       implicit conversion sequence, [over.match.viable]/3) */
    if (viable.size() == 1 && (exact_match(viable[0]) || !reference_parameter))
        return viable[0];
    if (reference_parameter)
        return context.not_yet(at, "over.ics.ref",
                               "a call of a function with a reference "
                               "parameter");
    return context.not_yet(at, "over.match.best",
                           "overload resolution that ranks conversion "
                           "sequences");
}

} // namespace cplusplus::sema2
