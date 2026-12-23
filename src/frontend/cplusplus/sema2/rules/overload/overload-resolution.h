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

class OverloadResolution
{
    friend struct ViableOrder;

  public:
    /* a resolution of a call of `name` written at `at` with these
       arguments */
    OverloadResolution(Context &context, Location at, Name name,
                       const ScratchFrame<Expression> &arguments)
        : context(context), at(at), name(name), arguments(arguments),
          candidates(context.scratch), ranking(context),
          assignments(context.unsatisfied_assignments)
    {
    }
    OverloadResolution(const OverloadResolution &) = delete;
    OverloadResolution &operator=(const OverloadResolution &) = delete;

    /* [over.match.funcs]/2: the candidates are non-static member
       functions, called for `object` (the implied object argument, before
       the arguments) */
    void implied_object(Expression implied)
    {
        object = implied;
    }
    /* [over.match.oper]/7: "The argument list contains all of the
       operands of the operator": a member candidate's implicit object
       parameter is matched by the first ([over.match.funcs]/2) */
    void operands()
    {
        operator_form = true;
    }
    /* [over.match.oper]/3.3: no operand is of class type, so the built-in
       candidates compete with those considered: the best of them takes
       `types`, the operands' types converted (void: no built-in candidate
       takes an operand of enumeration type, [over.built]) */
    void built_in(std::array<Type, 2> types)
    {
        built_in_types = types;
    }
    /* [over.match.class.deduct]/4: the candidates are the guides of a class
       template, which are never called */
    void guides()
    {
        of_guides = true;
    }
    Analysed<Optional<Function>>
    best_guide(ScratchFrame<ConversionSequence> &sequences)
    {
        return choose(sequences);
    }
    Location where() const
    {
        return at;
    }
    Optional<Expression> implied() const
    {
        return object;
    }
    bool has_candidates() const
    {
        return !candidates.empty();
    }
    /* [over.match.oper]/3.3: whether a candidate takes the operands (of
       no class): none does, one as they are, or converted alone */
    enum class Taken : uint8_t { Not, Converted, AsWritten };
    Analysed<Taken> operands_taken();
    /* the call's closing parenthesis and its arguments as written, where
       clang reports a lone member function's argument count */
    void written(Location parenthesis, const ScratchFrame<SyntaxElement> &list)
    {
        closing = parenthesis;
        written_arguments = &list;
    }
    /* [over.match.viable]: a candidate function */
    void consider(Function candidate,
                  Optional<Declaration> introduction = none_value);
    void consider(Candidate candidate);
    /* [expr.ass]/1: = and the compound assignment operators */
    /* [over.match.viable]/2 of a call's one function type (as clang: too
       few at the closing parenthesis, too many at the first argument past
       the parameters, `written`: empty of an instantiation's) */
    static Checked count_matches(Context &context, Location closing,
                                 uint32_t given,
                                 const ScratchFrame<SyntaxElement> &written,
                                 uint32_t required, uint32_t parameters,
                                 bool variadic, Optional<Function> declared);
    /* [over.match.best]/3: the one viable function better than all
       others; none after a diagnostic (none viable, ambiguous) or a
       refusal.  `sequences` (a frame opened after the last consider())
       is left holding the chosen function's implicit conversion
       sequences, the implied object's first: what initialization applies
       to the arguments.  It is left empty when a lone viable function is
       taken without ranking: initialization classifies its arguments
       itself (once), and says why one does not convert */
    /* [temp.inst]/4: a specialization chosen is defined (its body
       instantiated, once) */
    Analysed<Function>
    best_viable_function(ScratchFrame<ConversionSequence> &sequences);
    /* the same of a resolution with built-in candidates: none when a
       built-in one is chosen, or no candidate considered is viable */
    Analysed<Optional<Function>>
    best_operator(ScratchFrame<ConversionSequence> &sequences);
    /* [dcl.fct.def.coroutine]/4, /9: whether any candidate is viable (other
       arguments are tried when none is) */
    Analysed<bool> any_viable();
    /* the candidate best_operator() chose */
    Candidate chosen() const
    {
        return *selected;
    }

    /* the function template `f` is a specialization of, if it is one */
    static Optional<Template> template_of(Function f);

  private:
    Failed unexplained(Failed failed);
    Analysed<Optional<Function>>
    choose(ScratchFrame<ConversionSequence> &sequences);
    Checked rank(ScratchFrame<ConversionSequence> &sequences);
    /* [over.match.best]/2: the built-in candidate against the best of
       those considered, whose sequences are `sequences`' first row */
    Analysed<bool>
    built_in_is_better(Function best,
                       const ScratchFrame<ConversionSequence> &sequences);
    bool viable_by_count(Function f) const;
    Checked check_constraints();
    /* [ext:gnu_attributes]: the enable_if conditions of the candidates that
       have a sequence for each argument */
    Checked check_conditions(const ScratchFrame<ConversionSequence> &sequences);
    /* clang's word for a candidate in its notes */
    const char *candidate_kind() const
    {
        if (name.is_constructor())
            return "constructor";
        return "function";
    }
    /* the viable function of row `row` of the sequences */
    Candidate viable(uint32_t row) const;
    /* the operand candidate `c`'s parameter `i` takes, its implicit object
       parameter counted ([over.match.oper]/3.4.2: the other one of a
       reversed candidate's) */
    static uint32_t operand_of(const Candidate &c, uint32_t i)
    {
        if (c.reversed)
            return 1 - i;
        return i;
    }
    /* Context::named_early: the closures among the arguments */
    void name_closures_early(Specialization of);
    void name_closures_early(TemplateArgument argument);
    /* the sequences of `c`'s row, appended to `sequences` */
    Checked append_sequences(const Candidate &c,
                             ScratchFrame<ConversionSequence> &sequences);

  public:
    static bool same_parameters(Function a, Function b);

  private:
    void
    warn_ambiguous_reversed(uint32_t best, uint32_t count,
                            const ScratchFrame<ConversionSequence> &sequences);
    /* [over.match.best]/2: the viable function of row `f1` of
       `sequences` is better than that of row `f2` */
    int inherited_order(Function f1, Function f2) const;
    void candidate_note(Function f);
    /* clang: "candidate disabled: MESSAGE" */
    [[gnu::cold]] void disabled_note(const Candidate &c);
    bool better(const ScratchFrame<ConversionSequence> &sequences, uint32_t f1,
                uint32_t f2);
    /* [over.match.viable]/3: row `f` has an implicit conversion sequence
       for each argument */
    bool has_sequences(const ScratchFrame<ConversionSequence> &sequences,
                       uint32_t f) const;
    /* a row's sequences: the implied object's first, when there is one */
    uint32_t width() const;
    /* of an operator's operands, 1 for a member candidate (the first
       operand is its implied object), else 0 */
    uint32_t object_operand(Function f) const;
    /* 1 when `f`'s first parameter takes the implied object, which is not
       among the arguments (P0847R7) */
    uint32_t explicit_object(Function f) const;
    /* the implied object argument of `f`, if it has one */
    Optional<Expression> object_of(const Candidate &c) const;
    /* clang: "'this' argument to member function 'f' has type 'const S',
       but function is not marked const" */
    [[gnu::cold, gnu::noinline]] Failed object_not_bound(Function f);
    /* clang: "candidate function not viable: requires 2 arguments, but 1
       was provided" */
    [[gnu::cold, gnu::noinline]] void count_note(Function f);
    /* clang: "candidate function not viable: no known conversion from
       'float *' to 'int *' for 1st argument", of row `row` */
    [[gnu::cold, gnu::noinline]] void
    conversion_note(const Candidate &c,
                    const ScratchFrame<ConversionSequence> &sequences,
                    uint32_t row);
    /* [dcl.fct.def.delete]/2: the best viable function is deleted */
    [[gnu::cold, gnu::noinline]] Failed
    deleted_chosen(Function chosen,
                   const ScratchFrame<ConversionSequence> &sequences);
    /* no viable function, and why each candidate is not (by its row of
       `sequences` when it has one) */
    [[gnu::cold, gnu::noinline]] Failed
    none_viable(const char *message,
                const ScratchFrame<ConversionSequence> &sequences);

    Context &context;
    Location at;
    Name name;
    const ScratchFrame<Expression> &arguments;
    Optional<Expression> object;
    Optional<Location> closing;
    const ScratchFrame<SyntaxElement> *written_arguments = {};
    bool operator_form = false;
    bool of_guides = false;
    /* a viable candidate has enable_if conditions */
    bool conditional = false;
    Optional<std::array<Type, 2>> built_in_types;
    Optional<Candidate> selected;
    /* every candidate considered (the viable ones are chosen from them
       when the best is asked for) */
    ScratchFrame<Candidate> candidates;
    ConversionSequenceRules ranking;
    /* context.unsatisfied_assignments before the candidates were
       gathered */
    uint32_t assignments;
};

/* [expr.ass]/1: = and the compound assignment operators */
bool is_assignment_operator(PreprocessingOpOrPunc op);

} // namespace cplusplus::sema2
