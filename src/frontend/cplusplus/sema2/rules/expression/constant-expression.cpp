/*
 * constant-expression.cpp: [expr.const] (constant-expression.h).
 */
#include "source-location.h"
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
    /* (the value is shown as the double nearest) */
    if (type == FundamentalType::Float)
        return 2 + 24 * 59 / 196;
    return 2 + 53 * 59 / 196;
}

Analysed<Optional<ConstantValue>>
ConstantExpressionRules::evaluate(Expression prvalue, Report report)
{
    return answered(prvalue, evaluator.evaluate(prvalue), report);
}

Analysed<Optional<ConstantValue>> ConstantExpressionRules::result(Expression e,
                                                                  Report report)
{
    return answered(e, evaluator.evaluate_result(e), report);
}

/* [impl.sema2] the refusal that lost the initializer of the variable
   `result` could not read: nothing about its value is reported again */
Optional<uint32_t>
ConstantExpressionRules::lost_initializer(const EvaluationResult &result) const
{
    if (result.status == EvaluationStatus::Value || !result.variable)
        return none_value;
    return context.refused(result.variable->scope(), result.variable->name());
}

Analysed<Optional<ConstantValue>>
ConstantExpressionRules::answered(Expression e, const EvaluationResult &result,
                                  Report report)
{
    if (result.status == EvaluationStatus::Value)
        return Optional<ConstantValue>(result.value);
    if (result.status == EvaluationStatus::Unsupported) {
        if (report == Report::Refusals)
            return context.not_yet(result.unsupported_at.value_or(e.where()),
                                   result.subclause, result.what);
        refused = true;
    }
    if (auto origin = lost_initializer(result))
        return context.refused_quietly(*origin);
    failed = e;
    failure = result;
    if (report == Report::Notes)
        note(result, none_value);
    return Optional<ConstantValue>();
}

bool ConstantExpressionRules::probe(Expression operand)
{
    failed = none_value;
    EvaluationResult result = evaluator.probe_operand(operand);
    refused = refused || result.status == EvaluationStatus::Unsupported;
    if (result.status != EvaluationStatus::Value)
        return false;
    /* (a pointer is constant to it when null or a string literal's
       start) */
    if (!operand.type().as_pointer() || result.value == ConstantValue{})
        return true;
    ConstantAddress address = ConstantAddress::from_value(result.value.low);
    return address.base() == ConstantAddress::Base::StringLiteral &&
           address.offset() == 0;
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

/* the note of a failure where clang puts it, then the calls it is in */
template <typename... Arguments>
void ConstantExpressionRules::note_at(const EvaluationResult &result,
                                      const char *pattern,
                                      const Arguments &...arguments)
{
    context.note(result.place.value_or(result.at->where()), pattern,
                 arguments...);
    note_calls();
}

/* clang's backtrace: ten calls, the innermost and the outermost five */
void ConstantExpressionRules::note_calls()
{
    static constexpr uint32_t half = 5;
    auto calls = evaluator.traced_calls();
    uint32_t count = calls.size();
    for (uint32_t i = 0; i < count; i++) {
        const Evaluator::TracedCall &traced = calls[i];
        if (i == half && count > 2 * half) {
            uint32_t skipped = count - 2 * half;
            context.note(traced.call.where(),
                         "(skipping {} calls in backtrace; use "
                         "-fconstexpr-backtrace-limit=0 to see all)",
                         common::Int128{skipped});
            i += skipped - 1;
            continue;
        }
        if (!traced.spelled)
            continue;
        DiagnosticText text;
        context.format(text, "in call to '{}(", traced.function.name());
        auto parameter = traced.function.definition_parameters().begin();
        for (uint32_t n = 0; n < traced.count; n++, ++parameter) {
            if (n)
                text.append(", ");
            Type type = (*parameter).type;
            ConstantValue value = evaluator.traced_value(traced.first + n);
            if (type.fundamental_type() != FundamentalType::Bool)
                context.format(
                    text, "{}",
                    context.shown_integer(value, type.representation()));
            else if (value.low)
                text.append("true");
            else
                text.append("false");
        }
        text.append(")'");
        context.note(traced.call.where(), text.text());
    }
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
        note_at(result,
                "read of object outside its lifetime is not "
                "allowed in a {}",
                "constant expression");
        if (result.variable)
            context.note(result.variable->where(), "declared here");
        return;
    case Violation::InitializerNotConstant:
        note_read(result, "initializer of '{}' is not a constant expression");
        return;
    case Violation::Modification:
        note_at(result,
                "a constant expression cannot modify an object "
                "that is visible outside that {}",
                "expression");
        return;
    case Violation::ReinterpretCast:
        if (result.at->written_cast() == WrittenCast::Reinterpret)
            context.note(result.at->where(),
                         "{} is not allowed in a constant expression",
                         "reinterpret_cast");
        else
            context.note(result.at->where(),
                         "cast that performs the conversions of a {} is not "
                         "allowed in a constant expression",
                         "reinterpret_cast");
        return;
    case Violation::CastFromVoid:
        context.note(result.at->where(),
                     "cast from '{}' is not allowed in a constant expression "
                     "in C++ standards before C++2c",
                     result.at->operand().type());
        return;
    case Violation::NonConstexprCall: {
        const char *kind = "function";
        if (result.function->is_constructor())
            kind = "constructor";
        note_at(result,
                "non-constexpr {} '{}' cannot be used in a constant "
                "expression",
                kind, result.function->name());
        context.note(result.function->where(), "declared here");
        return;
    }
    case Violation::EnumerationRange: {
        Type type = result.at->type();
        bool range_signed = type.as_enumeration()->has_signed_values();
        note_at(result,
                "integer value {} is outside the valid range of values "
                "[{}, {}] for the enumeration type '{}'",
                context.shown_integer(
                    result.value, result.at->operand().type().representation()),
                ModelInteger{.value = result.low, .is_signed = range_signed},
                ModelInteger{.value = result.high, .is_signed = range_signed},
                type);
        return;
    }
    case Violation::UndefinedFunction:
        note_at(result,
                "undefined function '{}' cannot be used in a constant "
                "expression",
                result.function->name());
        context.note(result.function->where(), "declared here");
        return;
    case Violation::Stated:
        note_at(result, "{}", result.what);
        return;
    case Violation::StatedOfType:
        note_at(result, result.what, result.at->type());
        return;
    case Violation::Uninitialized:
        note_at(result, "read of uninitialized object is not allowed in a {}",
                "constant expression");
        if (result.variable)
            context.note(result.variable->where(), "declared here");
        return;
    case Violation::MutableMember:
        note_at(result,
                "read of mutable member '{}' is not allowed in a constant "
                "expression",
                result.member->name());
        context.note(result.member->where(), "declared here");
        return;
    case Violation::InactiveMember:
        if (result.active)
            note_at(result,
                    "read of member '{}' of union with active member '{}' is "
                    "not allowed in a constant expression",
                    result.member->name(), result.active->name());
        else
            note_at(result,
                    "read of member '{}' of union with no active member is "
                    "not allowed in a constant expression",
                    result.member->name());
        return;
    case Violation::ElementRange: {
        const char *plural = "s";
        if (result.high == 1)
            plural = "";
        note_at(result,
                "cannot refer to element {} of array of {} element{} in "
                "a constant expression",
                ModelInteger{.value = result.value.low, .is_signed = true},
                ModelInteger{.value = result.high, .is_signed = false}, plural);
        return;
    }
    case Violation::PointerToVariable:
        note_read(result, "pointer to '{}' is not a constant expression");
        return;
    case Violation::DepthExceeded:
        note_at(result,
                "constexpr evaluation exceeded maximum depth of {} calls",
                common::Int128{512});
        return;
    case Violation::StepsExceeded:
        note_at(result,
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
    switch (result.fault) {
    case OperationFault::DivisionByZero:
        note_at(result, "division by zero");
        return;
    case OperationFault::Overflow:
        note_at(result,
                "value {} is outside the range of representable values "
                "of type '{}'",
                result.exact, operation.type());
        return;
    case OperationFault::ShiftCountNegative:
        note_at(result, "negative shift count {}",
                ModelInteger{.value = result.value.low, .is_signed = true});
        return;
    case OperationFault::ShiftCountTooLarge: {
        Type left = operation.left().type();
        note_at(result, "shift count {} >= width of type '{}' ({} bits)",
                common::Int128{result.value.low}, left,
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
        note_at(result,
                "value {} is outside the range of representable values "
                "of type '{}'",
                FloatingValue{.value = common::softfloat_to_double(
                                  context.binary128_of(result.value, from)),
                              .digits = note_digits(from)},
                shown);
        return;
    }
    case OperationFault::NotANumber:
        note_at(result, "floating point arithmetic produces a NaN");
        return;
    case OperationFault::None:
    case OperationFault::NotModelled:
        return;
    }
}

void ConstantExpressionRules::note_read(const EvaluationResult &result,
                                        const char *pattern)
{
    note_at(result, pattern, result.variable->name());
    context.note(result.variable->where(), "declared here");
}

/* clang's notes of a read of a variable that is not usable in constant
   expressions ([expr.const]/4) */
void ConstantExpressionRules::note_not_constant(const EvaluationResult &result)
{
    Variable variable = *result.variable;
    if (variable.type().is_volatile()) {
        note_at(result,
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
    /* ([expr.const]/3: const makes only an integral or enumeration type's
       usable) */
    Type type = variable.type();
    if (type.is_integral() || type.is_enumeration())
        note_read(result, "read of non-const variable '{}' is not allowed in "
                          "a constant expression");
    else
        note_read(result, "read of non-constexpr variable '{}' is not "
                          "allowed in a constant expression");
}

static bool names_automatic(Expression e)
{
    if (e.kind() == ExpressionKind::Name)
        if (auto variable = e.named().as_variable())
            return variable->storage_duration() == StorageDuration::Automatic;
    bool named = false;
    for (Expression operand : e.operands())
        named = named || names_automatic(operand);
    return named;
}

Checked ConstantExpressionRules::definition(Function f, Statement body)
{
    /* (a template's: each specialization's own) */
    if (f.scope().is_templated() ||
        !context.is_error(DiagnosticId::SemaConstexprNeverConstant, f.where()))
        return done;
    failed = none_value;
    EvaluationResult result = evaluator.definition(f, body);
    /* ([impl.clang]: what fails inside a call is that function's to
       report) */
    if (!evaluator.traced_calls().empty())
        return done;
    /* (a parameter has no value here, and reading it ends the evaluation;
       a call reached before that, of arguments that need none either, is of
       every invocation ([impl.clang]: a constructor's whatever they are) */
    /* (a member function's object is one more: `this` has no value) */
    if (result.violation == Violation::Stated &&
        result.at->kind() == ExpressionKind::This)
        return done;
    if (f.parameters().begin() != f.parameters().end() &&
        (result.violation != Violation::Operation ||
         names_automatic(*result.at)) &&
        (result.violation != Violation::NonConstexprCall ||
         (result.at->kind() != ExpressionKind::Construct &&
          names_automatic(*result.at))))
        return done;
    /* ([impl.clang]: a bit_cast of an uninitialized object counts, another
       read of one does not) */
    if (result.violation == Violation::Uninitialized &&
        result.at->kind() != ExpressionKind::BitCast)
        return done;
    switch (result.violation) {
    /* (a later declaration, or a larger limit, can make it constant) */
    case Violation::None:
    case Violation::UnknownInitializer:
    case Violation::OutsideLifetime:
    case Violation::InitializerNotConstant:
    case Violation::UndefinedFunction:
    case Violation::DepthExceeded:
    case Violation::StepsExceeded:
    case Violation::PointerToVariable:
        return done;
    case Violation::Stated:
    case Violation::ReinterpretCast:
    case Violation::CastFromVoid:
    case Violation::StatedOfType:
    case Violation::Uninitialized:
    case Violation::MutableMember:
    case Violation::InactiveMember:
    case Violation::NonConstantVariable:
    case Violation::Modification:
    case Violation::NonConstexprCall:
    case Violation::EnumerationRange:
    case Violation::Operation:
    case Violation::ElementRange:
        break;
    }
    const char *kind = "function";
    if (f.is_constructor())
        kind = "constructor";
    Failed never = context.ill_formed(
        f.where(), "dcl.constexpr",
        "constexpr {} never produces a constant expression", kind);
    note(result, none_value);
    return never;
}

Analysed<Expression>
ConstantExpressionRules::immediate(Location place, Expression call, Function f)
{
    /* /13: a subexpression of an immediate function context is none; a
       dependent one is made again at instantiation ([temp.inst]) */
    auto enclosing = context.enclosing_function();
    if (context.nesting.immediate ||
        (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval))
        return call;
    if (call.is_value_dependent())
        return call;
    /* [ext:clang_source_location]: in a default argument or member
       initializer, invoked where it is used */
    if ((context.in_default_argument ||
         context.enclosing_initializer_class()) &&
        SourceLocationRules(context).names_place(call))
        return call;
    return invoked(place, call, f);
}

/* P2564R3, a defect report clang applies to C++20: "An
   immediate-escalating function" is, of the model's, one instantiated from
   a constexpr template or a lambda's call operator; an immediate-escalating expression in it makes it
   an immediate function, whose own invocations must be constant */
bool ConstantExpressionRules::escalates(Optional<Function> enclosing)
{
    if (!enclosing)
        return false;
    /* "the call operator of a lambda that is not declared with the consteval
       specifier" */
    auto owner = enclosing->member_of();
    bool lambda = owner && owner->is_closure();
    if (!lambda && enclosing->constexpr_kind() != ConstexprKind::Constexpr)
        return false;
    /* (the template itself: its specializations are asked) */
    if (enclosing->scope().is_templated())
        return true;
    if (!lambda && !enclosing->specialization() &&
        !enclosing->instantiated_from())
        return false;
    Function escalated = *enclosing;
    escalated.mark_immediate(context);
    return true;
}

/* the value of the immediate invocation `call`, in its place */
Analysed<Expression>
ConstantExpressionRules::invoked(Location place, Expression call, Function f)
{
    /* (an unevaluated operand is not invoked) */
    if (context.unevaluated)
        return call;
    failed = none_value;
    EvaluationResult result = evaluator.evaluate_result(call);
    if (result.status == EvaluationStatus::Value) {
        Type type = call.type();
        if (!call.is_prvalue() ||
            (!type.is_integral() && !type.is_enumeration()))
            return new (context) ConstantResult(call, result.value);
        LiteralCategory category = LiteralCategory::Integer;
        if (type.fundamental_type() == FundamentalType::Bool)
            category = LiteralCategory::Boolean;
        return new (context)
            LiteralExpression(place, type, result.value, category);
    }
    if (result.status == EvaluationStatus::Unsupported)
        return context.not_yet(result.unsupported_at.value_or(place),
                               result.subclause, result.what);
    /* (after an error a callee without a body may be the ill-formed one:
       its call is no more than that) */
    bool ill_formed_callee =
        result.violation == Violation::UndefinedFunction && context.errors();
    if (!ill_formed_callee && escalates(context.enclosing_function()))
        return call;
    /* (in a default member initializer: where it is used) */
    if (context.enclosing_initializer_class()) {
        context.pending_invocations.append(
            {.call = call.index(), .member = {}});
        return call;
    }
    /* (/13: of an immediate function's parameter it need not be one) */
    if (context.in_default_argument)
        return context.not_yet(place, "expr.const",
                               "an immediate invocation in a default argument "
                               "without a constant value");
    return not_constant(place, f, result);
}

Failed ConstantExpressionRules::not_constant(Location place, Function f,
                                             const EvaluationResult &result)
{
    Failed never = context.ill_formed(
        place, "expr.const",
        "call to consteval function '{}' is not a constant expression",
        f.name());
    note(result, none_value);
    return never;
}

/* [class.base.init]/9, [dcl.init.aggr]/5: `member`'s default member
   initializer used in `in`: its immediate invocations are that function's */
Checked ConstantExpressionRules::default_initialized(DataMember member,
                                                     Optional<Function> in)
{
    for (Context::PendingInvocation &pending : context.pending_invocations) {
        if (pending.reported || !pending.member ||
            *pending.member != member.index())
            continue;
        if (in && in->constexpr_kind() == ConstexprKind::Consteval)
            continue;
        if (escalates(in))
            continue;
        pending.reported = true;
        Expression call = context.expression(pending.call);
        failed = none_value;
        EvaluationResult result = evaluator.evaluate_result(call);
        return not_constant(call.where(), call.called(), result);
    }
    return done;
}

Analysed<bool> ConstantExpressionRules::variable(Variable variable,
                                                 Expression init)
{
    EvaluationResult result = evaluator.initialize_variable(variable, init);
    if (result.status == EvaluationStatus::Value)
        return true;
    if (result.status == EvaluationStatus::Unsupported)
        return context.not_yet(result.unsupported_at.value_or(init.where()),
                               result.subclause, result.what);
    if (auto origin = lost_initializer(result))
        return context.refused_quietly(*origin);
    failed = init;
    failure = result;
    return false;
}

/* (of a constructor: the object is the call's value) */
Analysed<Expression> ConstantExpressionRules::immediate_construction(
    Location place, Expression construction, Function f)
{
    return immediate(place, construction, f);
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
    if (context.nesting.immediate ||
        (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval))
        return done;
    if (escalates(context.enclosing_function()))
        return done;
    return context.ill_formed(
        at, "expr.prim.id",
        "cannot take address of consteval function '{}' outside of an "
        "immediate invocation",
        f->name());
}

} // namespace cplusplus::sema2
