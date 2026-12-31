/*
 * candidate-functions.cpp: [over.match.funcs]/7, see candidate-functions.h.
 */
module;

module cplusplus;

import :internal;
import :rules_overload;

extern "C++" {

#include <stdio.h>
#ifdef HACK_TIMED
static struct HackC { unsigned long long t[2] = {}, n[2] = {}, inner = 0; ~HackC() { fprintf(stderr, "CAND none %llu M in %llu, some %llu M in %llu\n", t[0] / 1000000, n[0], t[1] / 1000000, n[1]); } } hack_c;
template <typename F> static auto hack_time(F f) { unsigned long long t0 = __builtin_ia32_rdtsc(), outer = hack_c.inner; hack_c.inner = 0; auto r = f(); unsigned long long t = __builtin_ia32_rdtsc() - t0; int k = r && *r; hack_c.t[k] += t - hack_c.inner; hack_c.n[k]++; hack_c.inner = outer + t; return r; }
#else
template <typename F> static auto hack_time(F f) { return f(); }
#endif
namespace cplusplus::sema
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
    return hack_time([&] { return deduction.settled(
        templates.call_candidate(t, matched(t, all), specified)); });
}

Analysed<Optional<Function>> CandidateFunctions::of_written(
    Template t, CheckedSpan<const TemplateArgument> written, Location at)
{
    JudgedCandidate judged(context, t);
    ScratchFrame<Expression> all(context.scratch);
    Diagnostics::Question deduction(context);
    return hack_time([&] { return deduction.settled(
        templates.written_candidate(t, matched(t, all), written, at)); });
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

} // namespace cplusplus::sema

} // extern "C++"
