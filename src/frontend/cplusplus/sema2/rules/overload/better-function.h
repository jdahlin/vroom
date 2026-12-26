/*
 * better-function.h: [over.match.best]/2 which of two viable functions is
 * the better one: the one order that every choice among functions uses (a
 * call's, an operator's, a user-defined conversion's, a constructor's).
 */
#pragma once

#include "implicit-conversion-sequence.h"

namespace cplusplus::sema2
{

/* a candidate function of [over.match]: of a comparison operator perhaps a
   rewritten one ([over.match.oper]/3.4), or a synthesized one "with
   reversed order of parameters" (/3.4.2) */
struct Candidate {
    Function function;
    bool rewritten = false;
    bool reversed = false;
    /* [over.match.class.deduct]: it is a guide */
    GuideKind guide = GuideKind::None;
    /* [ext:gnu_attributes]: the message of the enable_if condition that
       makes it not viable */
    Optional<Name> disabled;
    /* the using-declaration member lookup found it through */
    Optional<Declaration> introduction;
};

/* the comparison of two viable functions F1 and F2: each argument's
   implicit conversion sequences are given first, then the functions */
class BetterFunction
{
  public:
    /* of a call with `given` arguments, and an implied object argument
       (`of_object`) */
    BetterFunction(Context &context, uint32_t given, bool of_object = false)
        : context(context), ranking(context), given(given), of_object(of_object)
    {
    }
    /* /2.1: ICSi(F1) and ICSi(F2) */
    void argument(const ConversionSequence &first,
                  const ConversionSequence &second);
    /* /2.2: "the standard conversion sequence from the return type of F1 to
       the destination type", and F2's */
    void result(const ConversionSequence &first,
                const ConversionSequence &second)
    {
        result_order = ranking.compare(first, second);
    }
    /* [impl.clang] CWG2327: ... or, of an initialization by constructor, the
       constructor (`first`: F1) before the conversion function */
    void constructs(bool first)
    {
        result_order = 1;
        if (first)
            result_order = -1;
    }
    /* F1 is better than F2 */
    bool better(const Candidate &first, const Candidate &second);

    /* the function template `f` is a specialization of, if it is one */
    static Optional<Template> template_of(Function f);
    static bool same_parameters(Function a, Function b);

  private:
    int template_order(const Candidate &first, const Candidate &second);
    static int inherited_order(Function f1, Function f2);

    Context &context;
    ConversionSequenceRules ranking;
    uint32_t given;
    bool of_object;
    /* some argument's sequence is better for F1, for F2 */
    bool first_better = false;
    bool second_better = false;
    bool first_writes = false;
    bool second_writes = false;
    int result_order = 0;
};

} // namespace cplusplus::sema2
