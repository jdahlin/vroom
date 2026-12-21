/*
 * evaluator.h: the execution of constant evaluation (doc/PLAN-sema2-constexpr.md).
 * It runs analysed nodes and says what happened; whether that satisfies a
 * language requirement, and every diagnostic, is its caller's
 * (rules/expression/constant-expression.h), and so is what to do with no
 * value (lowering emits the code instead).
 */
#pragma once

#include "../context.h"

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
    /* the nodes asked for, of -fcxx-sema2-statistics */
    uint64_t visits() const
    {
        return visit_count;
    }

  private:
    EvaluationResult evaluate_node(Expression prvalue);
    /* an object of automatic storage duration of an active call */
    struct Binding {
        DeclarationIndex variable;
        bool initialized = false;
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
        Optional<Variable> variable;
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
        Variable variable;
        uint32_t slot;
    };
    EvaluationResult call(Expression call);
    EvaluationResult invoke(Expression call, Function f, Statement body);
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
    Optional<uint32_t> object_of(Variable variable) const;
    EvaluationResult load(Expression glvalue, Variable variable, uint32_t slot);
    Located locate(Expression glvalue);
    Located assign(Expression assignment);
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
    ScratchFrame<Binding> *bindings = nullptr;
    uint32_t frame_base = 0;
    /* the active calls, and the calls and statements since the outermost */
    uint32_t depth = 0;
    uint32_t steps = 0;
    /* (clang's -fconstexpr-depth and -fconstexpr-steps defaults) */
    /* the case label a switch is going to, the innermost call and the
       assignment being evaluated */
    Optional<Statement> seeking;
    Optional<Expression> calling;
    Optional<Assignment> assigning;
    static constexpr uint32_t depth_limit = 512;
    static constexpr uint32_t step_limit = 1048576;
};

} // namespace cplusplus::sema2
