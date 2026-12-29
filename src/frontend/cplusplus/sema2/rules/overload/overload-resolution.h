/*
 * overload-resolution.h: [over.match] Overload resolution, as one
 * operation (doc/PLAN-sema2.md): the rule that found the candidates
 * ([over.call.func]) hands each to consider(), then asks for the best
 * viable function; initializing the parameters from the arguments is the
 * caller's, after.  What the model's subset cannot rank yet is refused.
 */
#pragma once

#include "better-function.h"

namespace cplusplus::sema2
{

/* the constraint failures since an operation began, forgotten at its end */
class ConstraintFailuresSince
{
  public:
    explicit ConstraintFailuresSince(Context &context)
        : failures(context.constraint_failures),
          assignments(failures.assignments.size()),
          deductions(failures.deductions), on_diagnosed(failures.on_diagnosed)
    {
    }
    ~ConstraintFailuresSince()
    {
        failures.deductions = deductions;
        failures.on_diagnosed = on_diagnosed;
        if (failures.assignments.size() > assignments)
            failures.assignments.truncate(assignments);
    }
    ConstraintFailuresSince(const ConstraintFailuresSince &) = delete;
    ConstraintFailuresSince &
    operator=(const ConstraintFailuresSince &) = delete;
    bool any_deduction() const
    {
        return failures.deductions != deductions;
    }
    bool any_on_diagnosed() const
    {
        return failures.on_diagnosed != on_diagnosed;
    }
    uint32_t first_assignment() const
    {
        return assignments;
    }

  private:
    Context::ConstraintFailures &failures;
    uint32_t assignments, deductions, on_diagnosed;
};

class OverloadResolution
{
    friend struct ViableOrder;

  public:
    /* [over.match.viable]/2, /3: which candidates have a parameter for each
       argument and their constraints satisfied, in the order considered:
       found once, when made */
    struct Rows {
        explicit Rows(OverloadResolution &resolution)
            : candidates(resolution.context.scratch),
              found(resolution.eligible(candidates))
        {
        }
        ScratchFrame<uint32_t> candidates;
        Checked found;
    };
    /* one choice from the candidates, made after the last consider(): each
       eligible candidate's row, and the rows' implicit conversion sequences
       (a frame grows only while it is the top one: the rows are complete
       before the sequences start) */
    struct Attempt {
        explicit Attempt(OverloadResolution &resolution)
            : rows(resolution), sequences(resolution.context.scratch)
        {
        }
        uint32_t size() const
        {
            return rows.candidates.size();
        }
        Rows rows;
        ScratchFrame<ConversionSequence> sequences;
        /* the sequences are those of every row */
        bool ranked = false;
    };
    /* a resolution of a call of `name` written at `at` with these
       arguments */
    OverloadResolution(Context &context, Location at, Name name,
                       const ScratchFrame<Expression> &arguments)
        : context(context), at(at), name(name), arguments(arguments),
          candidates(context.scratch), ranking(context), failures(context)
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
    /* ... no candidate is one */
    void without_object()
    {
        objectless = true;
    }
    /* [over.best.ics]/4: the constructors of `c` are called with the one
       element of an initializer list, itself an initializer list */
    void nested_list_for(Class c)
    {
        listed = c;
    }
    /* [over.match.copy]/1.2: the constructors of `c` are called to
       direct-initialize one with one argument, before C++17 */
    void directly_initializes(Class c)
    {
        direct_copy = c;
    }
    /* [impl.clang]: the constructor that copies a subobject for its class's
       is found without user-defined conversions of the argument */
    void no_user_conversions()
    {
        converts_by_user = false;
    }
    bool considers_user_conversions() const
    {
        return converts_by_user;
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
    Analysed<Optional<Function>> best_guide(Attempt &attempt)
    {
        return choose(attempt);
    }
    Location where() const
    {
        return at;
    }
    Optional<Expression> implied() const
    {
        return object;
    }
    /* a template named beside the candidates gives none for the call */
    void refused_template()
    {
        any_refused = true;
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
    /* [impl.clang]: `d` is to be considered: where a function takes the
       arguments exactly no specialization is better ([over.match.best]/2.4),
       and none is deduced nor its constraints checked */
    void foresee(Declaration d)
    {
        if (auto f = d.as_function())
            taken_exactly = taken_exactly || takes_exactly(*f);
    }
    bool deduces_templates() const
    {
        return !taken_exactly;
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
       refusal.  The attempt's sequences are left the chosen function's,
       the implied object's first: what initialization applies to the
       arguments.  They are left empty when a lone viable function is taken
       without ranking: initialization classifies its arguments itself
       (once), and says why one does not convert */
    /* [temp.inst]/4: a specialization chosen is defined (its body
       instantiated, once) */
    Analysed<Function> best_viable_function(Attempt &attempt);
    /* the same of a resolution with built-in candidates: none when a
       built-in one is chosen, or no candidate considered is viable */
    Analysed<Optional<Function>> best_operator(Attempt &attempt);
    /* whether any candidate is viable, for a caller that does something else
       when none is ([expr.new]/18, [dcl.fct.def.coroutine]/4, /9): what it
       ranks, the choice from the same attempt reads */
    Analysed<bool> any_viable(Attempt &attempt);
    /* the candidate best_operator() chose */
    Candidate chosen() const
    {
        return *selected;
    }

  private:
    Failed unexplained(Failed failed);
    Analysed<Optional<Function>> choose(Attempt &attempt);
    Checked rank(Attempt &attempt);
    /* [over.match.best]/2: the built-in candidate against the viable one of
       `row` */
    enum class BuiltIn : uint8_t { Worse, Better, Ambiguous };
    Analysed<BuiltIn> built_in_against(const Attempt &attempt, uint32_t row);
    bool viable_by_count(Function f) const;
    /* each argument, and the implied object, is of the type the unconstrained
       `f` takes: a value, or bound by a reference of its value category */
    bool takes_exactly(Function f) const;
    Checked check_constraints();
    /* the candidates that viable_by_count() and their constraints leave,
       appended to `rows` */
    Checked eligible(ScratchFrame<uint32_t> &rows);
    /* [ext:gnu_attributes]: the enable_if conditions of the candidates that
       have a sequence for each argument */
    Checked check_conditions(const Attempt &attempt);
    /* clang's word for a candidate in its notes */
    const char *candidate_kind() const
    {
        if (name.is_constructor())
            return "constructor";
        return "function";
    }
    /* the candidate of row `row` of the attempt */
    Candidate candidate_at(const Attempt &attempt, uint32_t row) const
    {
        return candidates[attempt.rows.candidates[row]];
    }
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

    void warn_ambiguous_reversed(uint32_t best, const Attempt &attempt);
    /* [over.match.best]/2: the viable function of row `f1` of
       `sequences` is better than that of row `f2` */
    void candidate_note(Function f);
    /* clang: "candidate disabled: MESSAGE" */
    [[gnu::cold]] void disabled_note(const Candidate &c);
    bool better(const Attempt &attempt, uint32_t f1, uint32_t f2);
    /* [over.match.viable]/3: row `f` has an implicit conversion sequence
       for each argument */
    bool has_sequences(const Attempt &attempt, uint32_t f) const;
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
    conversion_note(const Candidate &c, const Attempt &attempt, uint32_t row);
    [[gnu::cold, gnu::noinline]] bool
    address_space_note(const Candidate &c, Type parameter, Type from,
                       ModelInteger ordinal, const char *suffix);
    /* [dcl.fct.def.delete]/2: the best viable function is deleted */
    [[gnu::cold, gnu::noinline]] Failed deleted_chosen(Function chosen,
                                                       const Attempt &attempt);
    /* no viable function, and why each candidate is not (by its row of
       `sequences` when it has one) */
    void tell_used(const Candidate &c) const;
    [[gnu::cold, gnu::noinline]] Failed none_viable(const char *message,
                                                    const Attempt &attempt);

    Context &context;
    Location at;
    Name name;
    const ScratchFrame<Expression> &arguments;
    /* `argument` to the first parameter (or, not `first`, another) */
    Analysed<ConversionSequence> to_parameter(Expression argument,
                                              Type parameter, bool first);
    /* `parameter` is `listed` or a reference to it */
    static bool takes(Type parameter, Optional<Class> c);
    Optional<Class> listed;
    Optional<Class> direct_copy;
    bool converts_by_user = true;
    Optional<Expression> object;
    bool objectless = false;
    bool any_refused = false;
    Optional<Location> closing;
    const ScratchFrame<SyntaxElement> *written_arguments = {};
    bool operator_form = false;
    bool of_guides = false;
    bool taken_exactly = false;
    /* a viable candidate has enable_if conditions */
    bool conditional = false;
    Optional<std::array<Type, 2>> built_in_types;
    Optional<Candidate> selected;
    /* every candidate considered (the viable ones are chosen from them
       when the best is asked for) */
    ScratchFrame<Candidate> candidates;
    ConversionSequenceRules ranking;
    /* of the candidates */
    ConstraintFailuresSince failures;
};

/* [expr.ass]/1: = and the compound assignment operators */
bool is_assignment_operator(PreprocessingOpOrPunc op);

} // namespace cplusplus::sema2
