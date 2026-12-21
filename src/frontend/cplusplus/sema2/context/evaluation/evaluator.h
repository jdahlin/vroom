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
    /* an Unsupported's expression and rule */
    Optional<Expression> unsupported_at;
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
    EvaluationResult read(Expression prvalue);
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
};

} // namespace cplusplus::sema2
