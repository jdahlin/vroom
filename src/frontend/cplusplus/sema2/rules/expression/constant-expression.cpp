/*
 * constant-expression.cpp: [expr.const] (constant-expression.h).
 */
#include "constant-expression.h"
#include "../../context/expression-nodes.h"

#include <bit>

namespace cplusplus::sema2
{

/* [impl.clang] the significant digits clang prints of a float's or a
   double's value in a note: APFloat's default, 2 + p * 59 / 196 of a
   significand of p bits */
static unsigned note_digits(FundamentalType type)
{
    if (type == FundamentalType::Float)
        return 2 + 24 * 59 / 196;
    return 2 + 53 * 59 / 196;
}

Analysed<Optional<uint64_t>>
ConstantExpressionRules::evaluate(Expression prvalue, Report report)
{
    EvaluationResult result = evaluator.evaluate(prvalue);
    if (result.status == EvaluationStatus::Value)
        return Optional<uint64_t>(result.value);
    if (result.status == EvaluationStatus::Unsupported) {
        if (report == Report::Refusals)
            return context.not_yet(*result.unsupported_at, result.subclause,
                                   result.what);
        refused = true;
    }
    failed = prvalue;
    failure = result;
    if (report == Report::Notes)
        note(result, none_value);
    return Optional<uint64_t>();
}

void ConstantExpressionRules::explain(Expression prvalue,
                                      Optional<Type> declared)
{
    if (!failed || *failed != prvalue) {
        EvaluationResult result = evaluator.evaluate(prvalue);
        if (result.status == EvaluationStatus::Value)
            return;
        failed = prvalue;
        failure = result;
    }
    note(failure, declared);
}

/* clang's notes of why an evaluation has no value */
void ConstantExpressionRules::note(const EvaluationResult &result,
                                   Optional<Type> declared)
{
    switch (result.violation) {
    case Violation::None:
        return;
    case Violation::NonConstantVariable:
        note_not_constant(result);
        return;
    case Violation::UnknownInitializer:
        note_read(result, "initializer of '{}' is unknown");
        return;
    case Violation::OutsideLifetime:
    case Violation::Expired:
        context.note(result.at->where(),
                     "read of object outside its lifetime is not "
                     "allowed in a {}",
                     "constant expression");
        if (result.variable)
            context.note(result.variable->where(), "declared here");
        return;
    case Violation::Throw:
        context.note(result.at->where(),
                     "subexpression not valid in a constant expression");
        return;
    case Violation::MutableRead:
        context.note(result.at->where(),
                     "read of mutable member is not allowed in a {}",
                     "constant expression");
        return;
    case Violation::NullArgument:
        context.note(result.at->where(),
                     "null passed to a callee that requires a non-null "
                     "{}",
                     "argument");
        return;
    case Violation::NullDereference:
        context.note(result.at->where(),
                     "read of dereferenced null pointer is not allowed in a "
                     "{}",
                     "constant expression");
        return;
    case Violation::InitializerNotConstant:
        note_read(result, "initializer of '{}' is not a constant expression");
        return;
    case Violation::Modification:
        context.note(result.at->where(),
                     "a constant expression cannot modify an object "
                     "that is visible outside that {}",
                     "expression");
        return;
    case Violation::ReinterpretCast:
        context.note(result.at->where(),
                     "{} is not allowed in a constant expression",
                     "reinterpret_cast");
        return;
    case Violation::NonConstexprCall:
        context.note(result.at->where(),
                     "non-constexpr function '{}' cannot be used in "
                     "a constant expression",
                     result.at->called().name());
        context.note(result.at->called().where(), "declared here");
        return;
    case Violation::EnumerationRange: {
        Type type = result.at->type();
        bool from_signed =
            context.is_signed(result.at->operand().type().representation());
        bool range_signed = type.as_enumeration()->has_signed_values();
        context.note(
            result.at->where(),
            "integer value {} is outside the valid range of values "
            "[{}, {}] for the enumeration type '{}'",
            ModelInteger{.value = result.operand, .is_signed = from_signed},
            ModelInteger{.value = result.low, .is_signed = range_signed},
            ModelInteger{.value = result.high, .is_signed = range_signed},
            type);
        return;
    }
    case Violation::UndefinedFunction:
        context.note(result.at->where(),
                     "undefined function '{}' cannot be used in a constant "
                     "expression",
                     result.at->called().name());
        context.note(result.at->called().where(), "declared here");
        return;
    case Violation::NoReturn:
        context.note(result.at->where(), "control reached end of {} function",
                     "constexpr");
        return;
    case Violation::DepthExceeded:
        context.note(result.at->where(),
                     "constexpr evaluation exceeded maximum depth of {} calls",
                     common::Int128{512});
        return;
    case Violation::StepsExceeded:
        context.note(result.at->where(),
                     "constexpr evaluation hit maximum step limit; possible "
                     "infinite {}?",
                     "loop");
        return;
    case Violation::Operation:
        note_fault(result, declared);
        return;
    }
}

/* clang's notes of an operation that is no constant expression */
void ConstantExpressionRules::note_fault(const EvaluationResult &result,
                                         Optional<Type> declared)
{
    Expression operation = *result.at;
    Location at = operation.where();
    switch (result.operation.fault) {
    case OperationFault::DivisionByZero:
        context.note(at, "division by zero");
        return;
    case OperationFault::Overflow:
        context.note(at,
                     "value {} is outside the range of representable values "
                     "of type '{}'",
                     result.operation.exact, operation.type());
        return;
    case OperationFault::ShiftCountNegative:
        context.note(at, "negative shift count {}",
                     ModelInteger{.value = result.operand, .is_signed = true});
        return;
    case OperationFault::ShiftCountTooLarge: {
        Type left = operation.left().type();
        context.note(at, "shift count {} >= width of type '{}' ({} bits)",
                     common::Int128{result.operand}, left,
                     common::Int128{context.width(left.representation())});
        return;
    }
    /* (a conversion's: the operand's value, the type the declared one's,
       cv-qualifiers kept, as clang's, of an implicit conversion; a
       cast's shows its own type) */
    case OperationFault::OutOfRange: {
        FundamentalType from = operation.operand().type().representation();
        Type shown = operation.type();
        if (declared && !operation.is_explicit())
            shown = *declared;
        context.note(
            at,
            "value {} is outside the range of representable values "
            "of type '{}'",
            FloatingValue{.value = std::bit_cast<double>(result.operand),
                          .digits = note_digits(from)},
            shown);
        return;
    }
    case OperationFault::NotANumber:
        context.note(at, "floating point arithmetic produces a NaN");
        return;
    case OperationFault::None:
    case OperationFault::NotModelled:
        return;
    }
}

void ConstantExpressionRules::note_read(const EvaluationResult &result,
                                        const char *pattern)
{
    context.note(result.at->where(), pattern, result.variable->name());
    context.note(result.variable->where(), "declared here");
}

/* clang's notes of a read of a variable that is not usable in constant
   expressions ([expr.const]/4) */
void ConstantExpressionRules::note_not_constant(const EvaluationResult &result)
{
    Variable variable = *result.variable;
    if (variable.type().is_volatile()) {
        context.note(result.at->where(),
                     "read of volatile-qualified type '{}' is not allowed in "
                     "a constant expression",
                     variable.type());
        return;
    }
    if (variable.scope().kind() == ScopeKind::FunctionParameters) {
        note_read(result, "function parameter '{}' with unknown value cannot "
                          "be used in a constant expression");
        return;
    }
    note_read(result, "read of non-const variable '{}' is not allowed in a "
                      "constant expression");
}

Checked ConstantExpressionRules::definition(Function f, Statement body)
{
    Evaluator once(context, EvaluationPurpose::Language);
    EvaluationResult result = once.definition(f, body);
    /* (only what no later declaration can make constant) */
    if (result.violation != Violation::Modification &&
        result.violation != Violation::NonConstantVariable &&
        result.violation != Violation::Throw)
        return done;
    /* (what a reference declared here is bound to elsewhere may be) */
    if (result.at && result.at->kind() == ExpressionKind::Name) {
        auto variable = result.at->named().as_variable();
        if (variable && variable->type().as_reference())
            return done;
    }
    /* (clang's error is -Winvalid-constexpr's, which a pragma turns off) */
    if (result.violation == Violation::Throw)
        return context.not_yet(f.where(), "dcl.constexpr",
                               "a constexpr function that always throws");
    Failed never =
        context.ill_formed(f.where(), "dcl.constexpr",
                           "constexpr function never produces a constant "
                           "expression");
    note(result, none_value);
    return never;
}

Analysed<Expression>
ConstantExpressionRules::immediate(Location place, Expression call, Function f)
{
    /* /13: a subexpression of an immediate function context is none; a
       dependent one is made again at instantiation ([temp.inst]) */
    auto enclosing = context.enclosing_function();
    if (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval)
        return call;
    if (call.is_value_dependent())
        return call;
    Type type = call.type();
    if (!type.is_integral() && !type.is_enumeration())
        return context.not_yet(place, "expr.const",
                               "an immediate invocation of this type");
    forget_refusals();
    auto value = evaluate(call, Report::Nothing);
    if (!value)
        return value.failure();
    if (!*value) {
        /* (an unevaluated operand is not invoked) */
        if (context.unevaluated)
            return call;
        /* (in a default member initializer, where and whether it is
           evaluated is its class's use's) */
        /* (a lambda's operator is immediate-escalating, [expr.const] of
           C++23's P2564, which clang applies to C++20: not decided) */
        if (refused_quietly() || context.enclosing_initializer_class() ||
            context.active_lambda())
            return context.not_yet(place, "expr.const",
                                   "this immediate invocation");
        Failed never = context.ill_formed(
            place, "expr.const",
            "call to consteval function '{}' is not a constant expression",
            f.name());
        explain(call, none_value);
        return never;
    }
    LiteralCategory category = LiteralCategory::Integer;
    if (type.fundamental_type() == FundamentalType::Bool)
        category = LiteralCategory::Boolean;
    return new (context) LiteralExpression(place, type, **value, category);
}

Analysed<bool> ConstantExpressionRules::object(Type type, Expression init,
                                               bool destroyed)
{
    EvaluationResult result = evaluator.object(type, init, destroyed);
    if (result.status == EvaluationStatus::Value)
        return true;
    if (result.status == EvaluationStatus::Unsupported)
        return context.not_yet(*result.unsupported_at, result.subclause,
                               result.what);
    failed = init;
    failure = result;
    return false;
}

Analysed<Expression> ConstantExpressionRules::immediate_construction(
    Location place, Expression construction, Function f)
{
    auto enclosing = context.enclosing_function();
    if (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval)
        return construction;
    if (construction.is_value_dependent() || context.unevaluated)
        return construction;
    if (context.enclosing_initializer_class())
        return context.not_yet(place, "expr.const",
                               "an immediate invocation in a default member "
                               "initializer");
    forget_refusals();
    auto constant = object(construction.type(), construction, false);
    if (!constant)
        return constant.failure();
    if (*constant)
        return construction;
    if (context.active_lambda())
        return context.not_yet(place, "expr.const",
                               "this immediate invocation");
    Failed never = context.ill_formed(
        place, "expr.const",
        "call to consteval function '{}' is not a constant expression",
        f.name());
    explain(construction, none_value);
    return never;
}

Checked ConstantExpressionRules::addressed(Location at, Expression named)
{
    if (named.kind() != ExpressionKind::Name || context.unevaluated ||
        context.constant_condition)
        return done;
    auto f = named.named().as_function();
    if (!f || f->constexpr_kind() != ConstexprKind::Consteval)
        return done;
    auto enclosing = context.enclosing_function();
    if (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval)
        return done;
    return context.ill_formed(
        at, "expr.prim.id",
        "cannot take address of consteval function '{}' outside of an "
        "immediate invocation",
        f->name());
}

} // namespace cplusplus::sema2
