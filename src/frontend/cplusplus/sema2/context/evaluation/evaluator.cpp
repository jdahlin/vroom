/*
 * evaluator.cpp: an evaluation as its caller asks for one, and its
 * failures (evaluator.h).
 */
module;

#include <algorithm>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;
import :context;

extern "C++" {

namespace cplusplus::sema2
{

/* ---- failures ---- */

Evaluated Evaluator::violated(Violation violation, Expression at)
{
    failure = {.status = EvaluationStatus::NotConstant,
               .violation = violation,
               .at = at};
    return {};
}

Evaluated Evaluator::violated(Violation violation, Expression at,
                              Variable variable)
{
    (void)violated(violation, at);
    failure.variable = variable;
    return {};
}

Evaluated Evaluator::violated(Violation violation, Expression at,
                              Function function)
{
    (void)violated(violation, at);
    failure.function = function;
    return {};
}

Evaluated Evaluator::stated(Expression at, const char *note)
{
    (void)violated(Violation::Stated, at);
    failure.what = note;
    return {};
}

Evaluated Evaluator::null_read(Expression at)
{
    return stated(at, "read of dereferenced null pointer is not allowed in a "
                      "constant expression");
}

Evaluated Evaluator::stated_in_call(Expression at, const char *note)
{
    (void)violated(Violation::StatedInCall, at);
    failure.what = note;
    return {};
}

Evaluated Evaluator::unsupported(Location at, const char *subclause,
                                 const char *what)
{
    failure = {.status = EvaluationStatus::Unsupported,
               .unsupported_at = at,
               .subclause = subclause,
               .what = what};
    return {};
}

Evaluated Evaluator::operated(Expression at, const OperationValue &result,
                              ConstantValue operand)
{
    if (result.fault == OperationFault::None) [[likely]]
        return valued(result.value);
    if (result.fault == OperationFault::NotModelled)
        return unsupported(at, "an operation of an unmodelled result");
    /* [expr.pre]/4 (the value itself needs more than the 128 bits a note
       shows) */
    if (result.fault == OperationFault::Overflow &&
        context.width(at.type().representation()) > 64)
        return stated(at, "the value is outside the range of representable "
                          "values of a 128-bit integer type");
    (void)violated(Violation::Operation, at);
    failure.fault = result.fault;
    failure.exact = result.exact;
    failure.value = operand;
    return {};
}

/* [implimits]: of the innermost call */
Evaluated Evaluator::out_of_steps()
{
    if (frame.call)
        return violated(Violation::StepsExceeded, *frame.call);
    failure = {.status = EvaluationStatus::Unsupported,
               .subclause = "expr.const",
               .what = "so long an evaluation"};
    return {};
}

/* [expr.const]: the call of `f`, its parameters the objects from `first` on, as
   clang's "in call to" note shows them */
void Evaluator::failed_in(Expression call, Function f, uint32_t first,
                          uint32_t given)
{
    TracedCall traced{.call = call,
                      .function = f,
                      .first = trace_values.size(),
                      .count = given,
                      .spelled = !f.object_class() && !f.specialization()};
    for (uint32_t i = first; traced.spelled && i < first + given; i++) {
        ConstantView held = memory.view(i);
        Type type = context.bound_type(held.type);
        FundamentalType which = type.fundamental_type();
        /* (a character's is written as its literal, not here yet) */
        traced.spelled = which == FundamentalType::Bool ||
                         (type.is_integral() && held.size >= 2 &&
                          held.size <= 16 && which != FundamentalType::WcharT &&
                          which != FundamentalType::Char16T &&
                          which != FundamentalType::Char32T);
        if (!traced.spelled)
            continue;
        ConstantValue bits;
        memcpy(&bits.low, held.bytes, std::min(held.size, 8U));
        if (held.size > 8)
            memcpy(&bits.high, held.bytes + 8, held.size - 8);
        else
            bits.low = context.integral_value(bits.low, which);
        trace_values.append(bits);
    }
    trace.append(traced);
}

/* whether each invocation of the function defined has the violation: none
   that its parameters or object decide, nor one that a later declaration or
   a larger limit can change */
static bool is_unconditional(const EvaluationResult &result)
{
    switch (result.violation) {
    case Violation::None:
    case Violation::UnknownInitializer:
    case Violation::OutsideLifetime:
    case Violation::InitializerNotConstant:
    case Violation::UndefinedFunction:
    case Violation::DepthExceeded:
    case Violation::PointerToVariable:
    case Violation::StatedInCall:
        return false;
    /* ([impl.clang]: a bit_cast of an uninitialized object counts, another
       read of one does not) */
    case Violation::Uninitialized:
        return result.at->kind() == ExpressionKind::BitCast &&
               !(result.variable && result.variable->scope().kind() ==
                                        ScopeKind::FunctionParameters);
    /* (its own parameters have no violation: another function's do) */
    case Violation::NonConstantVariable:
        return true;
    case Violation::Stated:
        return !result.at || result.at->kind() != ExpressionKind::This;
    case Violation::ReinterpretCast:
    case Violation::CastFromVoid:
    case Violation::StatedOfType:
    case Violation::MutableMember:
    case Violation::InactiveMember:
    case Violation::DeletedObject:
    case Violation::DestroyedBefore:
    case Violation::Modification:
    case Violation::NonConstexprCall:
    case Violation::EnumerationRange:
    case Violation::Operation:
    case Violation::StepsExceeded:
    case Violation::ElementRange:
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
        return true;
    }
    return true;
}

/* ([impl.clang]: what fails inside a call is that function's to report) */
void Evaluator::keep_unconditional()
{
    /* (a loop may end by what is not known) */
    bool endless =
        failure.violation == Violation::StepsExceeded && overlooked_count;
    if (!unconditional && trace.empty() && is_unconditional(failure) &&
        !endless)
        unconditional = failure;
    failure = {.status = EvaluationStatus::NotConstant};
    trace.clear();
    trace_values.clear();
}

bool Evaluator::overlooked()
{
    if (!defining || depth != 1 || steps > step_limit ||
        ++overlooked_count > overlooked_limit)
        return false;
    keep_unconditional();
    return true;
}

/* [expr.cond] [impl.clang]: of a condition not known, no invocation has a
   value when neither operand has one */
Evaluated Evaluator::either_arm(Expression conditional)
{
    if (!overlooked() || unconditional)
        return {};
    (void)prvalue(conditional.if_false());
    keep_unconditional();
    bool neither = unconditional.has_value();
    unconditional = none_value;
    (void)prvalue(conditional.if_true());
    keep_unconditional();
    neither = neither && unconditional;
    unconditional = none_value;
    if (neither)
        return stated(conditional, "both arms of conditional operator are "
                                   "unable to produce a constant expression");
    return {};
}

/* ---- an evaluation ---- */

/* [expr.const]: `run` as an evaluation of its own: its objects end with it, and
   the steps are counted from the outermost */
template <class Run>
EvaluationResult Evaluator::outermost(bool two_words, Run run)
{
    uint32_t mark = memory.top();
    uint32_t allocated = memory.allocation_count();
    if (!memory.evaluations++)
        memory.restart();
    trace.clear();
    trace_values.clear();
    Evaluated result;
    {
        Restore<Frame> outer(frame, {.base = mark});
        Restore<bool> another(defining, false);
        steps = 0;
        result = run();
        if (auto made = memory.leaked(allocated); result && made && !may_leak)
            result = stated(context.expression(*made),
                            "allocation performed here was not deallocated");
    }
    memory.release(allocated);
    memory.truncate(mark);
    memory.evaluations--;
    if (!result)
        return failure;
    uint64_t high = 0;
    if (two_words)
        high = result.high;
    return {.value = {.low = result.value, .high = high}};
}

/* [expr.const] */
/* a + b + c + ... nests to the left as deep as it is long, and an evaluation
   is a call deep for each operator.  What is not constant is marked so
   (prvalue): from the innermost operator out, each asks one level */
void Evaluator::mark_long_chain(Expression e)
{
    constexpr uint32_t long_chain = 64;
    uint32_t length = 0;
    for (Expression at = e; (at.kind() == ExpressionKind::Binary ||
                             at.kind() == ExpressionKind::Logical) &&
                            !at.lowering_nonconstant();
         at = at.left())
        length++;
    if (length < long_chain)
        return;
    ScratchFrame<Expression> outer(context.scratch);
    for (Expression at = e; outer.size() < length; at = at.left())
        outer.append(at);
    for (uint32_t i = length; i-- > 1;) {
        (void)evaluate(outer[i]);
        if (!outer[i].lowering_nonconstant())
            return;
    }
}

EvaluationResult Evaluator::evaluate(Expression e)
{
    if (folding() && e.lowering_nonconstant()) {
        ++visit_count;
        return {.status = EvaluationStatus::NotConstant};
    }
    if (folding() && !in_initializer)
        mark_long_chain(e);
    bool two_words = e.is_prvalue() &&
                     has_two_words(e.type().atomic_value().representation());
    return outermost(two_words, [&] {
        uint32_t mark = memory.top();
        /* (a class's object or void: only whether it has a value) */
        if (e.is_prvalue() && !is_scalar_value(e.type())) {
            Evaluated object = discard(e);
            if (!object || !end_full_expression(mark, e))
                return Evaluated{};
            return object;
        }
        bool pointer = e.type().atomic_value().as_pointer() || !e.is_prvalue();
        Evaluated result;
        if (e.is_prvalue())
            result = prvalue(e);
        else
            result = locate(e);
        if (!result)
            return result;
        /* (what a pointer to a temporary designates, asked before it
           ends) */
        if (pointer && result.value && !folding())
            result = constant_address(result.value, e, none_value, {},
                                      !e.is_prvalue());
        if (e.is_prvalue() && e.type().as_member_pointer() && !folding())
            result = constant_member(result.value, e);
        if (!result || !end_full_expression(mark, e))
            return Evaluated{};
        if (!probing && !pointer &&
            is_address_number(result.constant(), e.type().representation())) {
            return violated(Violation::None, e);
        }
        /* (an address is a relocation, which lowering's code makes) */
        if (folding() && pointer && result.value) {
            context.mark_lowering_nonconstant(e);
            return violated(Violation::None, e);
        }
        return result;
    });
}

/* [impl.clang] */
EvaluationResult Evaluator::probe_operand(Expression prvalue)
{
    Restore<bool> speculative(probing, true);
    Restore<bool> reads(reads_floating, true);
    EvaluationResult result = evaluate(prvalue);
    if (result.status != EvaluationStatus::Value)
        return result;
    if (!probed_constant(prvalue.type(), result.value))
        result.status = EvaluationStatus::NotConstant;
    return result;
}

/* [meta.const.eval] */
EvaluationResult Evaluator::evaluate_condition(Expression prvalue)
{
    Restore<bool> dynamic(dynamic_initializer, true);
    Restore<bool> reads(reads_floating, true);
    return evaluate(prvalue);
}

EvaluationResult Evaluator::evaluate_operand(Expression prvalue)
{
    Restore<bool> dynamic(dynamic_initializer, true);
    return evaluate(prvalue);
}

/* [dcl.constexpr] */
EvaluationResult Evaluator::definition(Function f, Statement body)
{
    unconditional = none_value;
    overlooked_count = 0;
    EvaluationResult result = outermost(false, [&] {
        defining = true;
        frame.returns_reference =
            static_cast<bool>(f.return_type().as_reference());
        frame.function = f;
        Deeper deeper(depth);
        /* (no call: where one would be) */
        Expression at = new (context) LiteralExpression(
            body.where(), Type::fundamental(FundamentalType::Int), 0,
            LiteralCategory::Integer);
        frame.call = at;
        /* its parameters, objects without a value ([impl.clang]: a
           constructor's are not there at all) */
        ScratchFrame<DeclarationIndex> variables(context.scratch);
        if (auto scope = f.parameter_scope(); scope && !f.is_constructor())
            for (Declaration d : *scope)
                if (d.as_variable())
                    variables.append(d.index());
        uint32_t named = 0;
        uint32_t allocated = memory.allocation_count();
        for (Parameter parameter : f.definition_parameters())
            if (parameter.name && named < variables.size() &&
                !make(body.where(), parameter.type, variables[named++]))
                return Evaluated{};
        /* (a constructor's object is one of its own) */
        if (f.is_constructor()) {
            Type type = Type::of_class(*f.object_class());
            Evaluated object = make(body.where(), type);
            if (!object)
                return object;
            frame.object = object.address();
            constructing.append(
                {.object = frame.object, .of = *f.object_class()});
            if (!default_members(frame.object, *f.object_class(), f, at))
                return Evaluated{};
        }
        Flow flow = execute(body);
        if (flow.jump == Jump::Failed)
            return Evaluated{};
        /* [impl.clang]: what the body allocates and returns is no leak
           here: nothing takes the result */
        memory.release(allocated);
        return value(0);
    });
    constructing.resize(0);
    if (result.status == EvaluationStatus::NotConstant) {
        failure = result;
        keep_unconditional();
    }
    return unconditional.value_or(EvaluationResult{});
}

/* [expr.const] */
EvaluationResult Evaluator::evaluate_read(Expression name)
{
    return outermost(
        has_two_words(name.type().atomic_value().representation()),
        [&] { return variable_value(name, *name.named().as_variable()); });
}

/* [expr.const] */
EvaluationResult Evaluator::evaluate_result(Expression call)
{
    if (!call.is_prvalue() ||
        (!call.type().as_class() && !call.type().as_vector() &&
         !call.type().as_complex()))
        return evaluate(call);
    return outermost(false, [&] {
        Type type = call.type();
        Evaluated object = make(call.where(), type);
        uint32_t mark = memory.top();
        Restore<Optional<uint32_t>> result(result_object, none_value);
        if (object)
            result_object = object.address().number();
        if (!object || !initialize(object.address(), type, call) ||
            !end_full_expression(mark, call))
            return Evaluated{};
        return kept_value(object.address(), type, call, none_value);
    });
}

EvaluationResult Evaluator::object_bytes(Expression pointer, uint64_t kind)
{
    return outermost(false, [&]() -> Evaluated {
        return bytes_left(pointer, pointer, kind);
    });
}

EvaluationResult Evaluator::static_object(Location at, Type type,
                                          CheckedSpan<const MemberValue> values)
{
    return outermost(false, [&] {
        Evaluated object = make(at, type);
        if (!object)
            return Evaluated{};
        Optional<Expression> why;
        for (const MemberValue &member : values)
            if (member.string)
                why = member.string;
        for (const MemberValue &member : values) {
            uint64_t held = member.number;
            if (member.string)
                held =
                    ConstantAddress::of_string(member.string->index()).value();
            if (!store(*why, member_place(object.address(), member.member),
                       member.member.type(), ConstantValue::of(held)))
                return Evaluated{};
        }
        return kept_value(object.address(), type, *why, none_value);
    });
}

EvaluationResult Evaluator::static_object(Expression initializer)
{
    return outermost(false, [&] {
        Evaluated object = locate(new (context) Materialize(initializer), true);
        if (!object)
            return Evaluated{};
        return kept_value(object.address(), initializer.type(), initializer,
                          none_value);
    });
}

/* [impl.clang]: (as clang: an argument without a value is an error only where
   the condition reads it) */
EvaluationResult
Evaluator::condition(Expression condition, Optional<Scope> scope,
                     ParameterList parameters,
                     CheckedSpan<const Optional<Expression>> arguments,
                     Optional<Expression> object)
{
    Optional<EvaluationResult> refused;
    Restore<bool> reads(reads_const, true);
    Restore<bool> binds(of_call, true);
    EvaluationResult result = outermost(false, [&]() -> Evaluated {
        ScratchFrame<DeclarationIndex> variables(context.scratch);
        if (scope)
            for (Declaration d : *scope)
                if (d.as_variable())
                    variables.append(d.index());
        uint32_t i = 0;
        uint32_t named = 0;
        for (Parameter parameter : parameters) {
            Optional<DeclarationIndex> variable;
            if (parameter.name && named < variables.size())
                variable = variables[named++];
            Optional<Expression> argument;
            if (i < arguments.size())
                argument = arguments[i];
            i++;
            if (!argument || !variable)
                continue;
            uint32_t mark = memory.top();
            Evaluated made = make(argument->where(), parameter.type);
            if (made && initialize(made.address(), parameter.type, *argument)) {
                seal(made.address(), parameter.type);
                memory.name(mark, *variable);
                continue;
            }
            memory.truncate(mark);
            if (failure.status == EvaluationStatus::Unsupported)
                refused = failure;
            failure = {};
        }
        if (object) {
            if (Evaluated on = locate(*object))
                frame.object = on.address();
            else if (failure.status == EvaluationStatus::Unsupported)
                refused = failure;
            failure = {};
        }
        uint32_t mark = memory.top();
        Evaluated met = prvalue(condition);
        if (met && !end_full_expression(mark, condition))
            return {};
        return met;
    });
    if (result.status == EvaluationStatus::NotConstant && refused)
        return *refused;
    return result;
}

EvaluationResult
Evaluator::diagnosed(Expression condition, Optional<Scope> scope,
                     ParameterList parameters,
                     CheckedSpan<const Optional<Expression>> arguments,
                     Optional<Expression> object)
{
    Restore<bool> dynamic(dynamic_initializer, true);
    return this->condition(condition, scope, parameters, arguments, object);
}

/* [expr.const]/2: "A variable or temporary object o is
   constant-initialized if ... the full-expression of its initialization is
   a constant expression when interpreted as a constant-expression, except
   that if o is an object, that full-expression may also invoke constexpr
   constructors for o and its subobjects even if those objects are of
   non-literal class types" */
EvaluationResult Evaluator::initialize_variable(Variable variable,
                                                Expression init,
                                                bool by_default)
{
    if (!context.begin_constant(variable))
        return {.status = EvaluationStatus::NotConstant,
                .violation = Violation::OutsideLifetime,
                .at = init,
                .variable = variable};
    Type type = variable.type();
    /* [impl.clang]: an _Atomic scalar's object is its value's */
    if (type.as_atomic() && !type.atomic_value().as_class())
        type = type.atomic_value().qualified(type.qualifiers());
    EvaluationResult result;
    {
        Restore<bool> evaluating(in_initializer, true);
        Restore<Optional<Assignment>> assignment(assigning, none_value);
        Restore<Optional<Initializing>> outer(initializing, none_value);
        uint32_t counted = steps;
        result = outermost(false, [&] {
            if (is_scalar_value(type) &&
                !has_two_words(type.atomic_value().representation())) {
                uint32_t mark = memory.top();
                Evaluated scalar = prvalue(init);
                if (scalar && type.atomic_value().as_pointer() && scalar.value)
                    scalar = constant_address(scalar.value, init, none_value,
                                              {}, false);
                if (scalar && type.atomic_value().as_member_pointer())
                    scalar = constant_member(scalar.value, init);
                if (!scalar || !end_full_expression(mark, init))
                    return Evaluated{};
                return scalar;
            }
            if (has_virtual_base(type))
                return virtual_base_object(init);
            Evaluated made = make(variable.where(), type, variable.index());
            if (!made)
                return made;
            ConstantAddress object = made.address();
            initializing =
                Initializing{.variable = variable.index(), .object = object};
            uint32_t at = *memory.find(object.number());
            bool whole = false;
            if (by_default)
                whole = default_initialize(object, type, init);
            else
                whole = initialize(object, type, init, true);
            if (!whole || !end_full_expression(at + 1, init))
                return Evaluated{};
            if (type.as_reference()) {
                return constant_address(
                    memory.address_at(memory.view(at).bytes), init, none_value,
                    {}, true);
            }
            Evaluated kept = kept_value(object, type, init, variable.index());
            /* /11, [dcl.constexpr]/10: "constant destruction" */
            if (!kept || !variable.is_constexpr())
                return kept;
            initializing = none_value;
            memory[at].read_only = false;
            Restore<Optional<Destroyed>> ending(
                destroyed,
                Destroyed{.object = object.number(), .before = memory.top()});
            if (!destroy(object, type, init)) {
                failure.in_destruction = true;
                return Evaluated{};
            }
            return kept;
        });
        steps = counted;
    }
    /* a value is final, and so is "not constant"; an unsupported one, a
       limit, and lowering's fold leave the question open */
    bool limited = result.violation == Violation::DepthExceeded ||
                   result.violation == Violation::StepsExceeded;
    Optional<Optional<uint64_t>> found;
    if (result.status == EvaluationStatus::Value)
        found = Optional<uint64_t>(result.value.low);
    else if (result.status == EvaluationStatus::NotConstant && !limited)
        found = Optional<uint64_t>();
    if (folding() && !variable.is_constexpr())
        found = none_value;
    context.end_constant(variable, found);
    return result;
}

} // namespace cplusplus::sema2

} // extern "C++"
