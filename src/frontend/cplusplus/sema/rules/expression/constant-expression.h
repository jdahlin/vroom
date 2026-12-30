/*
 * constant-expression.h: [expr.const] (doc/PLAN-sema-constexpr.md): what
 * the evaluation of an expression (context/evaluation/) means for the
 * program, and its diagnostics.
 */
#pragma once

namespace cplusplus::sema
{

class ConstantExpressionRules
{
  public:
    explicit ConstantExpressionRules(Context &context) : context(context)
    {
    }
    /* what is reported of an expression with no value: what is not
       analysed yet, nothing, or a note at the first operation that has no
       value, as clang's */
    enum class Report : uint8_t { Refusals, Nothing, Notes };
    /* [expr.const]: the value of a constant expression */
    Analysed<Optional<ConstantValue>> evaluate(Expression prvalue,
                                               Report report);
    /* ... of one that is not manifestly constant-evaluated */
    Analysed<Optional<ConstantValue>> evaluate_operand(Expression prvalue,
                                                       Report report);
    /* ... of any constant expression ([expr.const]/11): a glvalue's is the
       ConstantAddress it designates, a class prvalue's its kept object */
    Analysed<Optional<ConstantValue>> result(Expression e, Report report);
    /* [impl.clang]: whether __builtin_constant_p's operand has a value */
    bool probe(Expression operand);
    /* clang's notes of why `prvalue`, initializing a `declared`, is no
       constant expression (no `declared`: not a variable's initializer) */
    void explain(Expression prvalue, Optional<Type> declared);
    /* [dcl.constexpr]/6: a function without parameters whose one
       evaluation is never constant */
    Checked definition(Function f, Statement body);
    /* [expr.prim.id]: `named`, whose address is taken, may be a consteval
       function outside an immediate function context */
    void addressed(Expression named);
    /* [expr.const]/13: what is analysed now is in an immediate function
       context, in a constant expression or not evaluated */
    bool in_immediate_context() const;
    /* ... not when it is in `e`, an immediate invocation or a constant
       expression */
    void constant_evaluated(Expression e);
    /* the rest, of the function `in`: ill-formed (a failure for an immediate
       invocation) */
    Checked check_addressed(Optional<Function> in);
    /* [expr.const]/13: immediate invocations without a value that none
       contains, of the statement or declaration just analysed in `in` */
    Checked check_invocations(Optional<Function> in);
    /* ... those in `init`, the initializer of `variable`, when constant */
    void initializes(Variable variable, Expression init);
    /* ... of a consteval constructor's call, which stays */
    Analysed<Expression>
    immediate_construction(Location place, Expression construction, Function f);
    /* ... of the implicitly-defined default constructor of `c`, which a
       default member initializer makes an immediate function */
    Checked immediate_default(Location place, Class c);
    /* [dcl.constexpr]/10, [expr.const]/2: whether the initialization of
       `variable` with `init` is constant (explain() says why not); its
       value is then the variable's */
    Analysed<bool> variable(Variable variable, Expression init);
    /* [expr.const]/13: `call` of the consteval function `f`: its value in
       its place, or the call itself in an immediate function context */
    Analysed<Expression> immediate(Location place, Expression call, Function f);
    /* `member`'s default member initializer is used in the function `in`:
       its immediate invocations without a value are ill-formed there */
    Checked default_initialized(DataMember member, Optional<Function> in);
    /* `e`, of a template's definition, in a specialization: what makes that an
       immediate function; `same`: as the definition has it */
    Analysed<Expression> used_again(Expression e, bool same);
    /* `use` calls `called`, or takes its address: when that has no
       definition yet, checked at the end of the translation unit */
    void await_definition(Expression use, Function called);
    void check_awaited();
    /* the default argument `value` as a call uses it: the same */
    Analysed<Expression> default_argument_used(Expression value);
    /* a refusal was left unreported (Report::Nothing or Notes) since it was
       last forgotten: "not constant" was then not the whole answer */
    bool refused_quietly() const
    {
        return refused;
    }
    /* [impl.clang]: where the variable last asked about is not constant, when
       that alone is what clang says: a variably sized type's size */
    Optional<Location> variable_size() const
    {
        if (!failed || failure->violation != Violation::None || !failure->at ||
            failure->at->kind() != ExpressionKind::VariableSize)
            return none_value;
        return failure->at->where();
    }
    /* whether the variable last asked about is not constant for its
       destruction alone ([expr.const]/11) */
    bool not_destroyed() const
    {
        return failed && failure->in_destruction;
    }
    void forget_refusals()
    {
        refused = false;
    }

  private:
    Analysed<Optional<ConstantValue>>
    answered(Expression e, const EvaluationResult &result, Report report);
    Optional<uint32_t> lost_initializer(const EvaluationResult &result) const;
    /* whether what is not constant is so for an error diagnosed in the
       function called */
    static bool diagnosed_function(const EvaluationResult &result);
    /* `kind`: "consteval", or "immediate" of one that escalated */
    Failed not_constant(Location place, Function f,
                        const EvaluationResult &result,
                        const char *kind = "consteval");
    bool check_awaited(Context::AwaitedImmediate awaited);
    /* the function `enclosing` takes an immediate-escalating expression,
       and is an immediate one then */
    bool escalates(Optional<Function> enclosing);
    /* a subobject of `c`, or `c`, whose implicit default constructor is an
       immediate function, and why its call is no constant expression */
    struct ImmediateDefault {
        Expression made;
        EvaluationResult result;
    };
    Optional<ImmediateDefault> immediate_subobject(Location place, Class c);
    void address_not_taken(Expression named);
    void taken(Expression e, bool object);
    /* what `in` has of the two, names only when asked for */
    Checked check_uses(Optional<Function> in, bool names);
    bool invokes_in_initializer(Class c) const;
    Failed default_not_constant(Location place, Class c,
                                const EvaluationResult &result);
    Analysed<Expression> invoked(Location place, Expression call, Function f);
    [[gnu::cold, gnu::noinline]] void note(const EvaluationResult &result,
                                           Optional<Type> declared);
    template <typename... Arguments>
    void note_at(const EvaluationResult &result, const char *pattern,
                 const Arguments &...arguments);
    void note_calls();
    [[gnu::cold, gnu::noinline]] void
    note_memory_function(const EvaluationResult &result);
    [[gnu::cold, gnu::noinline]] void note_fault(const EvaluationResult &result,
                                                 Optional<Type> declared);
    [[gnu::cold, gnu::noinline]] void
    note_not_constant(const EvaluationResult &result);
    /* a note at the read, `pattern`'s {} the variable's name, then "declared
       here" at the variable */
    [[gnu::cold, gnu::noinline]] void note_read(const EvaluationResult &result,
                                                const char *pattern);
    /* OPTIMIZATION: made where something is evaluated: most of these rules
       are made to ask whether anything is to be */
    Evaluator &evaluator()
    {
        if (!made_evaluator)
            made_evaluator.emplace(context, EvaluationPurpose::Language);
        return *made_evaluator;
    }
    Context &context;
    std::optional<Evaluator> made_evaluator;
    bool refused = false;
    /* the last expression found to have no value and what was found, so
       that explaining it evaluates nothing again (there when `failed` is) */
    Optional<Expression> failed;
    std::optional<EvaluationResult> failure;
};

} // namespace cplusplus::sema
