/*
 * candidate-functions.cpp: [over.match.funcs]/7, see candidate-functions.h.
 */
module;

module cplusplus;

import :internal;
import :rules_overload;

extern "C++" {

namespace cplusplus::sema2
{

/* [temp.deduct.call]: the arguments `t`'s parameters are matched with: an
   explicit object parameter's (P0847R7) is the object, put before the others
   in `all` */
const ScratchFrame<Expression> &
CandidateFunctions::matched(Template t, ScratchFrame<Expression> &all)
{
    auto pattern = t.pattern();
    if (!object || !pattern || !pattern->as_function() ||
        !pattern->as_function()->has_explicit_object())
        return arguments;
    all.append(*object);
    for (Expression argument : arguments)
        all.append(argument);
    return all;
}

Analysed<Optional<Function>> CandidateFunctions::of(Declaration d)
{
    if (auto t = d.as_template()) {
        if (converting_only && t->pattern() && t->pattern()->as_function() &&
            t->pattern()->as_function()->is_explicit())
            return Optional<Function>();
        return of(*t, {});
    }
    return d.as_function();
}

Analysed<Optional<Function>>
CandidateFunctions::of(Template t,
                       CheckedSpan<const TemplateArgument> specified)
{
    JudgedCandidate judged(context, t);
    ScratchFrame<Expression> all(context.scratch);
    Diagnostics::Question deduction(context);
    return deduction.settled(
        templates.call_candidate(t, matched(t, all), specified));
}

Analysed<Optional<Function>> CandidateFunctions::of_written(
    Template t, CheckedSpan<const TemplateArgument> written, Location at)
{
    JudgedCandidate judged(context, t);
    ScratchFrame<Expression> all(context.scratch);
    Diagnostics::Question deduction(context);
    return deduction.settled(
        templates.written_candidate(t, matched(t, all), written, at));
}

Checked CandidateFunctions::consider(OverloadResolution &resolution,
                                     Declaration d,
                                     Optional<Declaration> introduction)
{
    if (d.as_template() && !resolution.deduces_templates())
        return done;
    if (!resolution.considers_user_conversions())
        no_user_conversions();
    auto candidate = of(d);
    if (!candidate)
        return candidate.failure();
    if (*candidate)
        resolution.consider(**candidate, introduction);
    else
        resolution.refused_template();
    return done;
}

Checked CandidateFunctions::consider(OverloadResolution &resolution,
                                     const LookupResult &found)
{
    for (Declaration d : found)
        resolution.foresee(d);
    for (auto it = found.begin(); it != found.end(); ++it)
        if (Checked considered =
                consider(resolution, *it, it.entry().using_introduction());
            !considered)
            return considered;
    return done;
}

} // namespace cplusplus::sema2

} // extern "C++"
