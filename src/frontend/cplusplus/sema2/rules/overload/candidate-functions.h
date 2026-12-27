/*
 * candidate-functions.h: [over.match.funcs]/7 the candidate functions of a
 * call: what a declaration that lookup found gives for the call's arguments,
 * a function itself or the specialization of a template.  Every rule that
 * gathers candidates asks here; which declarations it asks for, and in what
 * form each competes, is the rule's.
 */
#pragma once

#include "../template/templates.h"
#include "overload-resolution.h"

namespace cplusplus::sema2
{

class CandidateFunctions
{
  public:
    /* of a call of these arguments, for `object` (the implied object
       argument, not among them); `called_at`: where, for a note */
    CandidateFunctions(Context &context,
                       const ScratchFrame<Expression> &arguments,
                       Optional<Expression> object = none_value,
                       Optional<Location> called_at = none_value)
        : context(context), templates(context), arguments(arguments),
          object(object)
    {
        templates.called_at = called_at;
    }
    CandidateFunctions(const CandidateFunctions &) = delete;
    CandidateFunctions &operator=(const CandidateFunctions &) = delete;

    /* [over.match.copy]/1.1: the converting constructors alone, so that a
       constructor template declared explicit is not deduced, nor are its
       constraints asked ([over.match.funcs.general]/8) */
    void converting(bool only)
    {
        converting_only = only;
    }
    /* [over.best.ics]/4: no user-defined conversion of an argument is
       considered */
    void no_user_conversions()
    {
        templates.converts_by_user = false;
    }
    /* the function `d`, or of a function template the specialization of
       the arguments (none: deduction fails, [temp.over]/1) */
    Analysed<Optional<Function>> of(Declaration d);
    /* ... its explicit arguments `specified` ([temp.arg.explicit]/3) */
    Analysed<Optional<Function>>
    of(Template t, CheckedSpan<const TemplateArgument> specified);
    /* ... these as written, converted for `t` (TemplateRules'
       written_candidate) */
    Analysed<Optional<Function>>
    of_written(Template t, CheckedSpan<const TemplateArgument> written,
               Location at);

    /* what `d` gives is a candidate of `resolution`, which has foreseen
       every declaration it is to consider */
    Checked consider(OverloadResolution &resolution, Declaration d,
                     Optional<Declaration> introduction = none_value);
    /* ... each of `found` */
    Checked consider(OverloadResolution &resolution, const LookupResult &found);

  private:
    const ScratchFrame<Expression> &matched(Template t,
                                            ScratchFrame<Expression> &all);

    bool converting_only = false;
    Context &context;
    TemplateRules templates;
    const ScratchFrame<Expression> &arguments;
    Optional<Expression> object;
};

} // namespace cplusplus::sema2
