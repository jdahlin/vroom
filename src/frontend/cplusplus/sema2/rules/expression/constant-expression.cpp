/*
 * constant-expression.cpp: [expr.const] (constant-expression.h).
 */
#include "source-location.h"
#include "constant-expression.h"
#include "../class/special-members.h"
#include "../template/templates.h"
#include "../../context/expression-nodes.h"

#include <algorithm>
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

/* memcpy between pointers to void met objects of a class of which nobody had
   asked whether it is trivially copyable, and it is: now that is known, the
   evaluation is done again */
bool ConstantExpressionRules::is_copyable_after_all(
    const EvaluationResult &result)
{
    if (result.status != EvaluationStatus::NotConstant ||
        result.violation != Violation::CopyNontrivial)
        return false;
    Class copied = *result.type->element_type().as_class();
    return SpecialMemberRules(context).is_trivially_copyable(copied);
}

Analysed<Optional<ConstantValue>>
ConstantExpressionRules::evaluate(Expression prvalue, Report report)
{
    EvaluationResult result = evaluator.evaluate(prvalue);
    while (is_copyable_after_all(result))
        result = evaluator.evaluate(prvalue);
    return answered(prvalue, result, report);
}

Analysed<Optional<ConstantValue>>
ConstantExpressionRules::evaluate_operand(Expression prvalue, Report report)
{
    EvaluationResult result = evaluator.evaluate_operand(prvalue);
    while (is_copyable_after_all(result))
        result = evaluator.evaluate_operand(prvalue);
    return answered(prvalue, result, report);
}

Analysed<Optional<ConstantValue>> ConstantExpressionRules::result(Expression e,
                                                                  Report report)
{
    EvaluationResult result = evaluator.evaluate_result(e);
    while (is_copyable_after_all(result))
        result = evaluator.evaluate_result(e);
    return answered(e, result, report);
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

bool ConstantExpressionRules::diagnosed_function(const EvaluationResult &result)
{
    if (result.status != EvaluationStatus::NotConstant)
        return false;
    if (result.variable &&
        result.variable->constant_state() == ConstantState::Refused)
        return true;
    return result.violation == Violation::UndefinedFunction &&
           result.function && result.function->has_diagnosed_body();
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
    if (diagnosed_function(result))
        return Failed{Failure::Diagnosed};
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
    while (is_copyable_after_all(result))
        result = evaluator.probe_operand(operand);
    refused = refused || result.status == EvaluationStatus::Unsupported;
    return result.status == EvaluationStatus::Value;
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
    Optional<Location> where = result.place;
    if (!where)
        where = result.at->where();
    context.note(*where, pattern, arguments...);
    note_calls();
}

static const char *access_words(ObjectAccess access)
{
    switch (access) {
    case ObjectAccess::Read:
        return "read of";
    case ObjectAccess::Assignment:
        return "assignment to";
    case ObjectAccess::MemberCall:
        return "member call on";
    case ObjectAccess::Destruction:
        return "destruction of";
    }
    return "";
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
                "{} object outside its lifetime is not allowed in a constant "
                "expression",
                access_words(result.access));
        if (result.variable)
            context.note(result.variable->where(), "declared here");
        return;
    case Violation::DeletedObject:
        note_at(result, "{} heap allocated object that has been deleted",
                access_words(result.access));
        return;
    case Violation::InitializerNotConstant:
        note_read(result, "initializer of '{}' is not a constant expression");
        return;
    case Violation::DestroyedBefore:
        note_at(result,
                "destroying object '{}' whose lifetime has already ended",
                result.variable->name());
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
    case Violation::StatedInCall:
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
                    "{} member '{}' of union with active member '{}' is not "
                    "allowed in a constant expression",
                    access_words(result.access), result.member->name(),
                    result.active->name());
        else
            note_at(result,
                    "{} member '{}' of union with no active member is not "
                    "allowed in a constant expression",
                    access_words(result.access), result.member->name());
        return;
    case Violation::ComparedTypes:
    case Violation::SearchedType:
    case Violation::IncompleteType:
    case Violation::CopyOfNoObject:
    case Violation::CopyConversion:
    case Violation::CopyIncomplete:
    case Violation::CopyNontrivial:
    case Violation::CopyRemainder:
    case Violation::CopyRange:
    case Violation::CopyOverlap:
        note_memory_function(result);
        return;
    case Violation::ElementRange: {
        const char *plural = "s";
        if (result.high == 1)
            plural = "";
        note_at(result,
                "cannot refer to element {} of array of {} element{} in "
                "a constant expression",
                WideInteger{.value = result.value.bits(), .is_signed = true},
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

/* clang's notes of a memory function that is not evaluated */
void ConstantExpressionRules::note_memory_function(
    const EvaluationResult &result)
{
    const BuiltinDescriptor &builtin =
        *result.at->called().builtin_descriptor();
    const char *side = "source";
    if (result.low)
        side = "destination";
    switch (result.violation) {
    case Violation::ComparedTypes:
        note_at(result,
                "constant evaluation of '{}' between arrays of types '{}' "
                "and '{}' is not supported; only arrays of narrow character "
                "types can be compared",
                builtin.spelling, *result.type, *result.other);
        return;
    case Violation::SearchedType:
        note_at(result,
                "constant evaluation of '{}' on array of type '{}' is not "
                "supported; only arrays of narrow character types can be "
                "searched",
                builtin.spelling, *result.type);
        return;
    case Violation::IncompleteType:
        note_at(result,
                "read of incomplete type '{}' is not allowed in a constant "
                "expression",
                *result.type);
        return;
    case Violation::CopyOfNoObject:
        if (result.value.low)
            note_at(result, "{} of '{}' is (void *){}", side, builtin.library,
                    common::Int128{result.value.low});
        else
            note_at(result, "{} of '{}' is nullptr", side, builtin.library);
        return;
    case Violation::CopyConversion:
        note_at(result,
                "cannot constant evaluate '{}' from object of type '{}' to "
                "object of type '{}'",
                builtin.library, *result.type, *result.other);
        return;
    case Violation::CopyIncomplete:
        note_at(result,
                "cannot constant evaluate '{}' between objects of incomplete "
                "type '{}'",
                builtin.library, *result.type);
        return;
    case Violation::CopyNontrivial:
        note_at(result,
                "cannot constant evaluate '{}' between objects of "
                "non-trivially-copyable type '{}'",
                builtin.library, *result.type);
        return;
    case Violation::CopyRemainder:
        note_at(result,
                "'{}' not supported: size to copy ({}) is not a multiple of "
                "size of element type '{}' ({})",
                builtin.library, common::Int128{result.value.low}, *result.type,
                common::Int128{result.high});
        return;
    case Violation::CopyRange:
        note_at(result,
                "'{}' not supported: {} is not a contiguous array of at least "
                "{} elements of type '{}'",
                builtin.library, side, common::Int128{result.value.low},
                *result.type);
        return;
    case Violation::CopyOverlap:
        note_at(result, "'{}' between overlapping memory regions",
                builtin.library);
        return;
    default:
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

Checked ConstantExpressionRules::definition(Function f, Statement body)
{
    /* (a template's: each specialization's own) */
    if (f.scope().is_templated() ||
        context.has(LanguageFeature::ConstexprWithoutConstantResult) ||
        !context.is_error(DiagnosticId::SemaConstexprNeverConstant, f.where()))
        return done;
    failed = none_value;
    EvaluationResult result = evaluator.definition(f, body);
    if (result.violation == Violation::None)
        return done;
    const char *kind = "function";
    if (f.is_constructor())
        kind = "constructor";
    const char *declared = "constexpr";
    if (f.constexpr_kind() == ConstexprKind::Consteval)
        declared = "consteval";
    Failed never = context.ill_formed(
        f.where(), "dcl.constexpr",
        "{} {} never produces a constant expression", declared, kind);
    note(result, none_value);
    return never;
}

Analysed<Expression>
ConstantExpressionRules::immediate(Location place, Expression call, Function f)
{
    /* /13: a subexpression of an immediate function context is none; a
       dependent one is made again at instantiation ([temp.inst]) */
    auto enclosing = context.enclosing_function();
    if (context.nesting.immediate || context.within.constant_condition ||
        (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval))
        return call;
    constant_evaluated(call);
    if (call.is_value_dependent())
        return call;
    /* [ext:clang_source_location]: in a default argument or member
       initializer, invoked where it is used */
    if ((context.within.in_default_argument ||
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
    /* ([impl.clang]: no destructor is one) */
    if (owner && owner->destructor() == Optional<Function>(*enclosing))
        return false;
    /* (the template itself: its specializations are asked) */
    if (enclosing->scope().is_templated())
        return true;
    /* "a defaulted special member function that is not declared with the
       consteval specifier", and an inheriting constructor */
    bool provided = enclosing->is_constructor() &&
                    (enclosing->is_defaulted() || enclosing->inherited_from());
    if (!lambda && !provided && !enclosing->specialization() &&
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
    if (context.within.unevaluated)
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
    if (diagnosed_function(result))
        return Failed{Failure::Diagnosed};
    /* (once the statement or declaration around it is analysed: an immediate
       invocation or a constant expression may contain it) */
    auto enclosing = context.enclosing_function();
    bool used_later = context.enclosing_initializer_class() ||
                      context.within.in_default_argument;
    if (!used_later && !context.is_trapping() &&
        (enclosing || !context.instantiation_depth)) {
        context.addressed_immediates.append(
            {.use = call, .called = f, .enclosing = enclosing});
        return call;
    }
    if (escalates(enclosing))
        return call;
    /* (in a default member initializer or a default argument: where it is
       used) */
    if (used_later) {
        context.pending_invocations.append(
            {.call = call.index(), .member = {}});
        return call;
    }
    Failed never = not_constant(place, f, result);
    /* ([impl.clang]: reported, it stays a call, so that what contains it
       is still defined; an instantiation fails, which notes its place) */
    if (context.is_trapping() || context.instantiation_depth)
        return never;
    return call;
}

Failed ConstantExpressionRules::not_constant(Location place, Function f,
                                             const EvaluationResult &result,
                                             const char *kind)
{
    Failed never = context.ill_formed(
        place, "expr.const",
        "call to {} function '{}' is not a constant expression", kind,
        f.name());
    note(result, none_value);
    return never;
}

/* the function `e` names, or designates as a pointer to member */
static Optional<Function> function_named(Expression e)
{
    if (e.kind() == ExpressionKind::Name)
        return e.named().as_function();
    if (e.kind() == ExpressionKind::MemberAddress)
        return e.declaration()->as_function();
    return none_value;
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
        /* ([impl.clang]: an error in a mem-initializer too) */
        if (escalates(in) && !context.within.in_mem_initializer)
            continue;
        pending.reported = true;
        Expression call = context.expression(pending.call);
        if (function_named(call)) {
            address_not_taken(call);
            continue;
        }
        failed = none_value;
        EvaluationResult result = evaluator.evaluate_result(call);
        /* (the object is initialized all the same, as clang goes on) */
        Failed never{};
        if (call.kind() == ExpressionKind::ValueInitialize)
            never = default_not_constant(call.where(), *call.type().as_class(),
                                         result);
        else
            never = not_constant(call.where(), call.called(), result);
        if (never.why != Failure::Diagnosed || context.is_trapping())
            return never;
    }
    return done;
}

Analysed<Expression> ConstantExpressionRules::used_again(Expression e,
                                                         bool same)
{
    switch (e.kind()) {
    case ExpressionKind::Call:
    case ExpressionKind::MemberCall:
    case ExpressionKind::Construct: {
        Function called = e.called();
        if (same && called.constexpr_kind() == ConstexprKind::Consteval)
            return immediate(e.where(), e, called);
        await_definition(e, called);
        return e;
    }
    /* (as the definition has it, no conversion or & around it is made) */
    case ExpressionKind::Name:
        addressed(e);
        return e;
    case ExpressionKind::ValueInitialize:
        if (auto c = e.type().as_class())
            if (Checked checked = immediate_default(e.where(), *c); !checked)
                return checked.failure();
        return e;
    default:
        return e;
    }
}

void ConstantExpressionRules::await_definition(Expression use, Function called)
{
    if (called.constexpr_kind() != ConstexprKind::Constexpr || called.body() ||
        context.within.unevaluated || context.within.constant_condition ||
        context.within.in_default_argument ||
        context.enclosing_initializer_class() || context.nesting.immediate ||
        context.is_trapping() || use.is_value_dependent())
        return;
    if (!called.specialization() && !called.instantiated_from() &&
        !called.inherited_from())
        return;
    context.awaited_immediates.append(
        {.use = use,
         .called = called,
         .enclosing = context.enclosing_function()});
}

/* (one found immediate makes the function it is used in one: until no more
   are) */
void ConstantExpressionRules::check_awaited()
{
    uint32_t next = 0;
    /* (evaluating one may instantiate functions, whose uses are added) */
    while (next < context.awaited_immediates.size()) {
        Context::AwaitedImmediate awaited = context.awaited_immediates[next];
        if (awaited.checked ||
            awaited.called.constexpr_kind() != ConstexprKind::Consteval) {
            next++;
            continue;
        }
        context.awaited_immediates[next].checked = true;
        if (check_awaited(awaited))
            next = 0;
        else
            next++;
    }
}

/* whether that makes the function around `awaited` an immediate one */
bool ConstantExpressionRules::check_awaited(Context::AwaitedImmediate awaited)
{
    auto in = awaited.enclosing;
    if (in && in->constexpr_kind() == ConstexprKind::Consteval)
        return false;
    if (function_named(awaited.use)) {
        if (escalates(in))
            return true;
        context.ill_formed(awaited.use.where(), "expr.const",
                           "immediate function '{}' used before it is defined",
                           Declaration(awaited.called));
        return false;
    }
    failed = none_value;
    EvaluationResult result = evaluator.evaluate_result(awaited.use);
    if (result.status == EvaluationStatus::Value)
        return false;
    if (result.status == EvaluationStatus::Unsupported) {
        context.not_yet(result.unsupported_at.value_or(awaited.use.where()),
                        result.subclause, result.what);
        return false;
    }
    if (escalates(in))
        return true;
    not_constant(awaited.use.where(), awaited.called, result, "immediate");
    return false;
}

/* [dcl.fct.default]/9: "A default argument is evaluated each time the
   function is called with no argument for the corresponding parameter." */
Analysed<Expression>
ConstantExpressionRules::default_argument_used(Expression value)
{
    if (context.within.unevaluated)
        return value;
    uint32_t count = context.pending_invocations.size();
    for (uint32_t i = 0; i < count; i++) {
        const Context::PendingInvocation &pending =
            context.pending_invocations[i];
        if (!pending.argument || *pending.argument != value.index())
            continue;
        Expression call = context.expression(pending.call);
        if (function_named(call)) {
            addressed(call);
            continue;
        }
        if (call.kind() == ExpressionKind::ValueInitialize) {
            if (Checked checked =
                    immediate_default(call.where(), *call.type().as_class());
                !checked)
                return checked.failure();
            continue;
        }
        auto made = immediate(call.where(), call, call.called());
        if (!made)
            return made.failure();
        /* (it has a value now that its function is defined: made again) */
        if (made->index() != call.index())
            return Substitution(context, value.where()).initializer(value);
    }
    return value;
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
    if (diagnosed_function(result))
        return Failed{Failure::Diagnosed};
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

/* whether a default member initializer of `c` has an immediate invocation
   without a value */
bool ConstantExpressionRules::invokes_in_initializer(Class c) const
{
    bool found = false;
    for (const Context::PendingInvocation &pending :
         context.pending_invocations)
        found =
            found || (pending.member &&
                      context.declaration(*pending.member).scope().owner() ==
                          Declaration(c));
    return found;
}

/* P2564R3: a constructor whose default member initializer has such an
   invocation is an immediate function; one of a class with a subobject of
   that class is when the subobject's construction is no constant expression */
Optional<ConstantExpressionRules::ImmediateDefault>
ConstantExpressionRules::immediate_subobject(Location place, Class c)
{
    /* (each class once, whatever number of subobjects it has) */
    ScratchFrame<Class> classes(context.scratch);
    classes.append(c);
    for (uint32_t next = 0; next < classes.size(); next++) {
        Class of = classes[next];
        if (!of.default_constructor_is_implicit()) {
            auto written = of.default_constructor();
            if (!written || !written->is_defaulted())
                continue;
        }
        auto construction = of.default_construction();
        bool evaluated =
            construction && construction->kind() == ExpressionKind::Constant;
        if (!evaluated && invokes_in_initializer(of)) {
            Expression made =
                new (context) ValueInitialized(place, Type::of_class(of));
            failed = none_value;
            EvaluationResult result = evaluator.evaluate_result(made);
            if (result.status != EvaluationStatus::Value)
                return ImmediateDefault{.made = made, .result = result};
            context.set_default_construction(
                of, new (context) ConstantResult(made, result.value));
        }
        for (BaseClass base : of.bases())
            if (!std::ranges::contains(classes, base.base))
                classes.append(base.base);
        /* (a union's member without an initializer is not made) */
        if (of.key() == ClassKey::Union)
            continue;
        for (Declaration d : of.members()) {
            auto member = d.as_data_member();
            if (!member || member->has_default_initializer())
                continue;
            auto type = member->type().element_type().as_class();
            if (type && !std::ranges::contains(classes, *type))
                classes.append(*type);
        }
    }
    return none_value;
}

Failed
ConstantExpressionRules::default_not_constant(Location place, Class c,
                                              const EvaluationResult &result)
{
    Failed never = context.ill_formed(
        place, "expr.const",
        "call to immediate function '{}::{}' is not a constant expression",
        Type::of_class(c), Declaration(c).name());
    note(result, none_value);
    return never;
}

Checked ConstantExpressionRules::immediate_default(Location place, Class c)
{
    if (context.pending_invocations.empty() || Type::of_class(c).is_dependent())
        return done;
    auto enclosing = context.enclosing_function();
    if (context.nesting.immediate || context.within.unevaluated ||
        (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval))
        return done;
    auto immediate = immediate_subobject(place, c);
    if (!immediate)
        return done;
    if (immediate->result.status == EvaluationStatus::Unsupported)
        return context.not_yet(immediate->result.unsupported_at.value_or(place),
                               immediate->result.subclause,
                               immediate->result.what);
    /* (as invoked()) */
    if (context.enclosing_initializer_class() ||
        context.within.in_default_argument) {
        Expression made =
            new (context) ValueInitialized(place, Type::of_class(c));
        context.pending_invocations.append(
            {.call = made.index(), .member = {}});
        return done;
    }
    /* ([impl.clang]: an error in a mem-initializer too, after which the
       object is initialized all the same) */
    bool escalated = escalates(enclosing);
    if (escalated && !context.within.in_mem_initializer)
        return done;
    Failed never = default_not_constant(place, c, immediate->result);
    if (escalated && !context.is_trapping())
        return done;
    return never;
}

void ConstantExpressionRules::addressed(Expression named)
{
    auto f = function_named(named);
    if (!f || context.within.unevaluated || context.within.constant_condition)
        return;
    await_definition(named, *f);
    if (f->constexpr_kind() != ConstexprKind::Consteval)
        return;
    auto enclosing = context.enclosing_function();
    if (context.nesting.immediate || context.is_trapping() ||
        (enclosing && enclosing->constexpr_kind() == ConstexprKind::Consteval))
        return;
    /* (as invoked(): where the initializer or argument is used) */
    if (context.enclosing_initializer_class() ||
        context.within.in_default_argument) {
        context.pending_invocations.append(
            {.call = named.index(), .member = {}});
        return;
    }
    context.addressed_immediates.append(
        {.use = named, .called = *f, .enclosing = enclosing});
}

void ConstantExpressionRules::constant_evaluated(Expression e)
{
    if (context.addressed_immediates.empty() &&
        !context.invocations_in_progress())
        return;
    taken(e, false);
}

/* `e` is in an immediate invocation or a constant expression; `object`: in
   the object argument of an invocation, whose own invocations [impl.clang]
   asks for a value of (an implicit object is no argument of its call) */
void ConstantExpressionRules::taken(Expression e, bool object)
{
    if (!object || function_named(e)) {
        for (Context::AwaitedImmediate &use : context.addressed_immediates)
            use.checked = use.checked || use.use.index() == e.index();
        if (context.invocations_in_progress())
            context.invocation_taken(e);
    }
    if (e.kind() == ExpressionKind::MemberCall) {
        taken(e.object_pointer(), true);
        for (Expression argument : e.arguments())
            taken(argument, false);
        return;
    }
    for (Expression operand : e.operands())
        taken(operand, object);
}

/* P2564R3: an immediate function context is also "a subexpression of a
   manifestly constant-evaluated expression", which the initializer of a
   variable with a constant one is ([impl.clang]: from C++23) */
void ConstantExpressionRules::initializes(Variable variable, Expression init)
{
    if (context.addressed_immediates.empty() ||
        !context.has(LanguageFeature::ConstexprWithoutConstantResult))
        return;
    if (variable.storage_duration() == StorageDuration::Automatic &&
        !variable.is_constexpr() && !variable.is_potentially_constant())
        return;
    failed = none_value;
    if (evaluator.initialize_variable(variable, init).status ==
        EvaluationStatus::Value)
        constant_evaluated(init);
}

void ConstantExpressionRules::address_not_taken(Expression named)
{
    context.ill_formed(named.where(), "expr.prim.id",
                       "cannot take address of consteval function '{}' "
                       "outside of an immediate invocation",
                       Declaration(*function_named(named)).name());
}

bool ConstantExpressionRules::in_immediate_context() const
{
    auto enclosing = context.enclosing_function();
    return context.nesting.immediate || context.within.unevaluated ||
           context.within.constant_condition ||
           (enclosing &&
            enclosing->constexpr_kind() == ConstexprKind::Consteval);
}

Checked ConstantExpressionRules::check_addressed(Optional<Function> in)
{
    return check_uses(in, true);
}

Checked ConstantExpressionRules::check_invocations(Optional<Function> in)
{
    if (context.addressed_immediates.empty())
        return done;
    return check_uses(in, false);
}

Checked ConstantExpressionRules::check_uses(Optional<Function> in, bool names)
{
    Failures failures;
    uint32_t next = 0;
    while (next < context.addressed_immediates.size()) {
        Context::AwaitedImmediate use = context.addressed_immediates[next];
        bool named = function_named(use.use).has_value();
        if (!use.checked && (!(use.enclosing == in) || (named && !names))) {
            next++;
            continue;
        }
        /* (taken out first: evaluating it may instantiate a function, whose
           uses are added and checked) */
        uint32_t left = context.addressed_immediates.size() - 1;
        for (uint32_t i = next; i < left; i++)
            context.addressed_immediates[i] =
                context.addressed_immediates[i + 1];
        context.addressed_immediates.truncate(left);
        /* (the one before may have made it an immediate function) */
        bool immediate = in && in->constexpr_kind() == ConstexprKind::Consteval;
        if (use.checked || immediate || escalates(in))
            continue;
        if (named) {
            address_not_taken(use.use);
            continue;
        }
        failed = none_value;
        EvaluationResult result = evaluator.evaluate_result(use.use);
        if (result.status != EvaluationStatus::Value)
            failures.add(not_constant(use.use.where(), use.called, result));
    }
    if (failures)
        return failures.failed();
    return done;
}

} // namespace cplusplus::sema2
