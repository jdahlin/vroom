/*
 * overload-resolution.h: [over.match] Overload resolution, as one
 * operation (doc/PLAN-sema2.md): the rule that found the candidates
 * ([over.call.func]) hands each to consider(), then asks for the best
 * viable function; initializing the parameters from the arguments is the
 * caller's, after.  What the model's subset cannot rank yet is refused.
 */
#pragma once

#include "implicit-conversion-sequence.h"

namespace cplusplus::sema2
{

class OverloadResolution
{
  public:
    /* a resolution of a call of `name` written at `at` with these
       arguments */
    OverloadResolution(Context &context, Location at, Name name,
                       const ScratchFrame<Expression> &arguments)
        : context(context), at(at), name(name), arguments(arguments),
          viable(context.scratch), ranking(context)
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
    /* [over.match.best]/2: the viable function of row `f1` of
       `sequences` is better than that of row `f2` */
    bool better(const ScratchFrame<ConversionSequence> &sequences, uint32_t f1,
                uint32_t f2);
    /* [over.match.viable]/3: row `f` has an implicit conversion sequence
       for each argument */
    bool has_sequences(const ScratchFrame<ConversionSequence> &sequences,
                       uint32_t f) const;

    Context &context;
    Location at;
    Name name;
    const ScratchFrame<Expression> &arguments;
    ScratchFrame<Function> viable;
    ConversionSequenceRules ranking;
};

} // namespace cplusplus::sema2
