/*
 * overload-resolution.h: [over.match] Overload resolution, as one
 * operation (doc/PLAN-sema2.md): the rule that found the candidates
 * ([over.call.func]) hands each to consider(), then asks for the best
 * viable function; initializing the parameters from the arguments is the
 * caller's, after.  What the model's subset cannot rank yet is refused.
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

class OverloadResolution
{
  public:
    /* a resolution of a call written at `at` with these arguments */
    OverloadResolution(Context &context, Location at,
                       const ScratchFrame<Expression> &arguments)
        : context(context), at(at), arguments(arguments),
          viable(context.scratch)
    {
    }
    OverloadResolution(const OverloadResolution &) = delete;
    OverloadResolution &operator=(const OverloadResolution &) = delete;

    /* [over.match.viable]: a candidate function, kept when viable */
    void consider(Function candidate);
    /* [over.match.best]/3: the one viable function better than all
       others; none after a diagnostic (none viable, ambiguous) or a
       refusal */
    Analysed<Function> best_viable_function();

  private:
    bool viable_by_count(Function f) const;
    bool exact_match(Function f);
    bool uses_ellipsis(Function f) const;

    Context &context;
    Location at;
    const ScratchFrame<Expression> &arguments;
    ScratchFrame<Function> viable;
    /* a parameter of a reference type met in exact_match */
    bool reference_parameter = false;
};

} // namespace cplusplus::sema2
