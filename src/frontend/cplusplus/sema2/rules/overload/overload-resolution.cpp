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

bool OverloadResolution::has_sequences(
    const ScratchFrame<ConversionSequence> &sequences, uint32_t f) const
{
    uint32_t width = arguments.size();
    for (uint32_t i = 0; i < width; i++)
        if (sequences[f * width + i].form == ConversionSequence::Form::Bad)
            return false;
    return true;
}

/* [over.match.best]/2: "a viable function F1 is defined to be a better
   function than another viable function F2 if for all arguments i,
   ICSi(F1) is not a worse conversion sequence than ICSi(F2), and then
   (2.1) for some argument j, ICSj(F1) is a better conversion sequence
   than ICSj(F2)" (/2.2 and after order what the model has none of:
   user-defined conversions, templates, constraints, rewritten
   candidates) */
bool OverloadResolution::better(
    const ScratchFrame<ConversionSequence> &sequences, uint32_t f1, uint32_t f2)
{
    uint32_t width = arguments.size();
    bool some = false;
    for (uint32_t i = 0; i < width; i++) {
        int c = ranking.compare(sequences[f1 * width + i],
                                sequences[f2 * width + i]);
        if (c > 0)
            return false;
        if (c < 0)
            some = true;
    }
    return some;
}

Analysed<Function> OverloadResolution::best_viable_function()
{
    /* [over.match]/3: with no viable function the call is ill-formed */
    if (viable.empty())
        return context.ill_formed(at, "over.match.viable",
                                  "no matching function for call to '{}'",
                                  name);
    /* [over.match.best]/3: one viable function alone has no rival, by
       whatever conversions or ellipsis (initializing its parameters
       converts the arguments, [expr.call]/7, or finds there is no
       implicit conversion sequence, [over.match.viable]/3, and says
       why) */
    if (viable.size() == 1)
        return viable[0];
    /* [over.match.viable]/3: "for F to be a viable function, there shall
       exist for each argument an implicit conversion sequence
       ([over.best.ics]) that converts that argument to the corresponding
       parameter of F"; [over.ics.ellipsis]/1: an argument past the
       parameters is matched by the ellipsis.  One row of sequences per
       candidate */
    ScratchFrame<ConversionSequence> sequences(context.scratch);
    for (Function f : viable) {
        uint32_t i = 0;
        for (Parameter parameter : f.parameters()) {
            auto sequence = ranking.implicit(arguments[i++], parameter.type);
            if (!sequence)
                return sequence.failure();
            sequences.append(*sequence);
        }
        for (; i < arguments.size(); i++) {
            ConversionSequence ellipsis;
            ellipsis.form = ConversionSequence::Form::Ellipsis;
            sequences.append(ellipsis);
        }
    }
    /* [over.match.best]/3: "If there is exactly one viable function that
       is a better function than all other viable functions, then it is
       the one selected by overload resolution; otherwise the call is
       ill-formed": the one left after each is compared with the best so
       far is the only candidate it can be */
    Optional<uint32_t> best;
    for (uint32_t f = 0; f < viable.size(); f++)
        if (has_sequences(sequences, f) &&
            (!best || better(sequences, f, *best)))
            best = f;
    if (!best)
        return context.ill_formed(at, "over.match.viable",
                                  "no matching function for call to '{}'",
                                  name);
    for (uint32_t f = 0; f < viable.size(); f++)
        if (f != *best && has_sequences(sequences, f) &&
            !better(sequences, *best, f))
            return context.ill_formed(at, "over.match.best",
                                      "call to '{}' is ambiguous", name);
    return viable[*best];
}

} // namespace cplusplus::sema2
