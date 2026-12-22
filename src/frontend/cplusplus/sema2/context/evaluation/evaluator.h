/*
 * evaluator.h: the execution of constant evaluation (doc/PLAN-sema2-constexpr.md).
 * It runs analysed nodes and says what happened; whether that satisfies a
 * language requirement, and every diagnostic, is its caller's
 * (rules/expression/constant-expression.h), and so is what to do with no
 * value (lowering emits the code instead).
 */
#pragma once

#include "../context.h"
#include "layout.h"
#include "../restore.h"

namespace cplusplus::sema2
{

/* what the caller asks of an evaluation */
enum class EvaluationPurpose : uint8_t {
    /* [expr.const]: a core constant expression's value; what is found of a
       variable is published on it */
    Language,
    /* lowering's fold: the value the code would compute, so without the
       operations only [expr.const]/5 forbids; nothing is published, and a
       node with no value is marked so that a tree is walked once */
    Folding,
};

enum class EvaluationStatus : uint8_t {
    Value,
    /* no core constant expression */
    NotConstant,
    /* sema2 does not evaluate it yet: no claim either way */
    Unsupported,
};

/* why there is no value, where a note can say it */
enum class Violation : uint8_t {
    None,
    NonConstantVariable,    /* [expr.const]/5.8 */
    UnknownInitializer,     /* [expr.const]/4 */
    OutsideLifetime,        /* [basic.life]/1 */
    InitializerNotConstant, /* [expr.const]/4 */
    Modification,           /* [expr.const]/5.16 */
    ReinterpretCast,        /* [expr.const]/5.15 */
    NonConstexprCall,       /* [expr.const]/5.2 */
    EnumerationRange,       /* [expr.static.cast]/10 */
    Operation,              /* [expr.const]/5.7, `operation.fault` */
    UndefinedFunction,      /* [expr.const]/5.3 */
    NoReturn,               /* [stmt.return]/2, of a call */
    DepthExceeded,          /* [implimits] */
    StepsExceeded,          /* [implimits] */
    NullDereference,        /* [expr.unary.op]/1 */
    Expired,                /* [basic.life]: through a pointer or reference */
    NullArgument,           /* a nonnull function's */
    MutableRead,            /* /5.9 */
};

struct EvaluationResult {
    EvaluationStatus status = EvaluationStatus::Value;
    Violation violation = Violation::None;
    /* a Value's bits, of the expression's type */
    uint64_t value = 0;
    /* the violation's expression */
    Optional<Expression> at;
    Optional<Variable> variable;
    /* an Operation's fault and its right or only operand's value; an
       EnumerationRange's operand */
    OperationValue operation{};
    uint64_t operand = 0;
    /* an EnumerationRange's values */
    uint64_t low = 0, high = 0;
    /* an Unsupported's place and rule */
    Optional<Location> unsupported_at;
    const char *subclause = "";
    const char *what = "";
};

class Evaluator
{
  public:
    Evaluator(Context &context, EvaluationPurpose purpose)
        : context(context), purpose(purpose)
    {
    }
    /* a prvalue's value */
    EvaluationResult evaluate(Expression prvalue);
    /* [dcl.constexpr]/6: the one evaluation of a function without
       parameters, at its definition */
    EvaluationResult definition(Function f, Statement body);
    /* whether an object of class `type` initializes from `init` in a
       constant expression (no value: the object's members are read where
       they are used).  One that is also `destroyed` in it has a destructor
       to run, which is not evaluated yet ([expr.const]/13: an immediate
       invocation is the constructor's call alone) */
    EvaluationResult object(Type type, Expression init, bool destroyed = true);
    /* the values of the scalars of that object, in the order of its bases
       and members; false when it is not constant or one has no value */
    bool object_values(Type type, Expression init, OwnedArray<uint64_t> &out);
    /* the nodes asked for, of -fcxx-sema2-statistics */
    uint64_t visits() const
    {
        return visit_count;
    }

  private:
    /* `run` with the objects of the evaluation, made for the outermost */
    template <class Run> auto with_objects(Run run)
    {
        if (bindings)
            return run();
        ScratchFrame<Binding> objects(context.scratch);
        Restore<Optional<ScratchFrame<Binding> &>> active(bindings, objects);
        Restore<uint32_t> base(frame_base, 0);
        steps = 0;
        return run();
    }
    EvaluationResult evaluate_node(Expression prvalue);
    EvaluationResult probe(Expression prvalue);
    /* an object of automatic storage duration of an active call */
    struct Binding {
        DeclarationIndex variable;
        bool initialized = false;
        /* a reference, whose value designates its object */
        bool reference = false;
        /* a scalar of an object of static storage duration, read in */
        bool constant = false;
        /* a mutable member of one: not read ([expr.const]/5.9) */
        bool unreadable = false;
        /* a union member's: a write through a pointer does not make it the
           active one ([class.union]/6) */
        bool union_member = false;
        /* the first slot of an object to destroy when its scope ends */
        Optional<Class> destroyed_class;
        /* which object of the slot: a designator of an earlier one is of
           an object that has ended */
        uint32_t serial = 0;
        uint64_t value = 0;
    };
    /* how a statement ended: on to the next, by a jump, or with the
       call's result (a return's value, or why there is none) */
    enum class Jump : uint8_t { None, Break, Continue, Done };
    struct Flow {
        Jump jump = Jump::None;
        EvaluationResult result;
    };
    /* the object a glvalue designates, or why it has none */
    struct Located {
        Optional<uint32_t> slot;
        /* an assigned object's value before */
        uint64_t before = 0;
        EvaluationResult failure;
    };
    /* the assignment being evaluated: its right operand's value, and its
       object, which Assigned reads */
    struct Assignment {
        Expression operand;
        uint64_t right;
        Expression object;
        uint32_t slot;
    };
    EvaluationResult call(Expression call);
    EvaluationResult builtin_call(Expression call, BuiltinId builtin);
    EvaluationResult called(Expression call, Function f, Statement body);
    EvaluationResult invoke(Expression call, Function f, Statement body,
                            bool arguments);
    void set_value(uint32_t slot, uint64_t value);
    void copy_slots(uint32_t to, uint32_t from, uint32_t count);
    void end_lifetime(uint32_t slot, uint32_t count);
    void activate(uint32_t object, Class c, Declaration member);
    void mark_mutable(uint32_t slot, Class c);
    void mark_union(uint32_t slot, Class c);
    EvaluationResult aggregate(uint32_t slot, Class c, Expression init);
    EvaluationResult construct(uint32_t slot, Expression init);
    EvaluationResult default_initialize(uint32_t slot, Class c, Expression at);
    /* the serials of the temporaries made */
    OwnedArray<uint32_t> temporaries;
    EvaluationResult member_initializers(Function f, Class c, uint32_t slot,
                                         Expression at);
    EvaluationResult destroy(uint32_t slot, Class c);
    Flow leave(uint32_t mark, Flow flow);
    Located temporary(Expression materialize);
    EvaluationResult out_of_steps() const;
    Flow execute(Statement s);
    static Flow failed_flow(const EvaluationResult &result);
    Flow block(Statement s);
    Flow selection(Statement s);
    Flow iteration(Statement s);
    Flow switched(Statement s);
    Flow declare(Variable variable, Location at, bool initialize);
    EvaluationResult discard(Expression e);
    EvaluationResult read(Expression prvalue);
    uint32_t push(Binding binding);
    /* a class object's scalars, one slot each; the first names it */
    void push_object(uint32_t count, DeclarationIndex variable, bool constant);
    EvaluationResult initialize(uint32_t slot, Type type, Expression init);
    Located locate_member(Expression glvalue);
    /* a constexpr object of static storage duration, for its members */
    Optional<Located> constant_object(Expression glvalue, Variable variable);
    /* a pointer's or a reference's value: the slot and which object of it
       (0: the null pointer) */
    uint64_t designator(uint32_t slot) const;
    Located designated(uint64_t value, Expression at) const;
    /* the current call's object of `variable`, if it has one */
    Optional<Located> local(Expression glvalue, Variable variable) const;
    EvaluationResult load(Expression glvalue, uint32_t slot);
    EvaluationResult read_designated(Expression glvalue);
    Located locate(Expression glvalue);
    /* the designator of a glvalue's object, to bind or to point to */
    EvaluationResult address(Expression glvalue);
    Located assign(Expression assignment);
    Located assign_class(Expression assignment, Class c);
    void activate_assigned(Expression object, uint32_t slot);
    EvaluationResult conversion(Expression prvalue);
    EvaluationResult within_enumeration(Expression conversion, uint64_t operand,
                                        uint64_t converted);
    bool folding() const
    {
        return purpose == EvaluationPurpose::Folding;
    }
    Context &context;
    EvaluationPurpose purpose;
    /* inside a variable's initializer, where a failed read may depend on
       which variable is being evaluated ([expr.const]/5.8): no marks */
    bool in_initializer = false;
    uint64_t visit_count = 0;
    /* the outermost call's: the objects of the active calls, the current
       call's from frame_base on */
    Optional<ScratchFrame<Binding> &> bindings;
    uint32_t frame_base = 0;
    /* inside a __builtin_constant_p probe: the first object it may write */
    uint32_t probe_floor = 0;
    /* the active calls, and the calls and statements since the outermost */
    uint32_t depth = 0;
    uint32_t steps = 0;
    /* (clang's -fconstexpr-depth and -fconstexpr-steps defaults) */
    /* the case label a switch is going to, the innermost call and the
       assignment being evaluated */
    Optional<Statement> seeking;
    Optional<Expression> calling;
    Optional<Assignment> assigning;
    /* the innermost call returns a reference */
    bool returns_reference = false;
    /* [class.this]: the innermost member function's object */
    Optional<uint64_t> this_value;
    /* the object a call returning a class initializes, and the one the
       constructor being entered makes */
    Optional<uint64_t> result_object;
    Optional<uint64_t> constructing;
    uint32_t serials = 0;
    static constexpr uint32_t depth_limit = 512;
    static constexpr uint32_t step_limit = 1048576;
};

} // namespace cplusplus::sema2
