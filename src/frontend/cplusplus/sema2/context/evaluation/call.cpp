/*
 * call.cpp: the evaluation of a call of a constexpr function
 * (evaluator.h): its arguments in the caller's objects, then its body.
 */
#include "evaluator.h"
#include "../restore.h"

namespace cplusplus::sema2
{

static EvaluationResult failed_call(Violation violation, Expression call)
{
    return {.status = EvaluationStatus::NotConstant,
            .violation = violation,
            .at = call};
}

static EvaluationResult unsupported_call(Expression call, const char *what)
{
    return {.status = EvaluationStatus::Unsupported,
            .unsupported_at = call.where(),
            .subclause = "expr.const",
            .what = what};
}

EvaluationResult Evaluator::call(Expression call)
{
    /* (lowering calls what the program calls; only a constant
       initialization asks a call's value) */
    if (folding())
        return {.status = EvaluationStatus::NotConstant};
    Function f = call.called();
    /* [expr.const]/5.2: "an invocation of a non-constexpr function" */
    if (f.constexpr_kind() == ConstexprKind::None)
        return failed_call(Violation::NonConstexprCall, call);
    bool member = call.kind() == ExpressionKind::MemberCall;
    if ((f.object_class() && !member) || f.is_virtual() || f.is_constructor() ||
        f.parameters().variadic())
        return unsupported_call(call, "the constant evaluation of a call of "
                                      "this function");
    bool scalars = f.return_type().is_void() || holds_value(f.return_type());
    for (Parameter parameter : f.definition_parameters())
        scalars = scalars && holds_value(parameter.type);
    if (!scalars)
        return unsupported_call(call, "the constant evaluation of a call "
                                      "with these types");
    auto body = f.body();
    if (!body) {
        /* (a specialization's body may not be instantiated yet) */
        if (f.specialization() || f.instantiated_from())
            return unsupported_call(call, "the constant evaluation of an "
                                          "uninstantiated function");
        /* /5.3: "an invocation of an undefined constexpr function" */
        return failed_call(Violation::UndefinedFunction, call);
    }
    if (depth == depth_limit)
        return failed_call(Violation::DepthExceeded, call);
    /* (a step is a call or a statement) */
    if (bindings && ++steps > step_limit)
        return out_of_steps();
    bool outermost = !bindings;
    EvaluationResult result =
        with_objects([&] { return invoke(call, f, *body); });
    /* [expr.const]/11: a pointer that outlives the evaluation (to an object
       of static storage duration, not modelled yet) */
    if (outermost && result.status == EvaluationStatus::Value &&
        (f.return_type().as_pointer() || f.return_type().as_reference()) &&
        result.value)
        return unsupported_call(call, "an address constant");
    return result;
}

/* [implimits]: of the innermost call */
EvaluationResult Evaluator::out_of_steps() const
{
    if (!calling)
        return {.status = EvaluationStatus::Unsupported,
                .subclause = "expr.const",
                .what = "so long an evaluation"};
    return failed_call(Violation::StepsExceeded, *calling);
}

EvaluationResult Evaluator::definition(Function f, Statement body)
{
    return with_objects([&] {
        Restore<uint32_t> deeper(depth, depth + 1);
        Restore<bool> referring(
            returns_reference,
            static_cast<bool>(f.return_type().as_reference()));
        return execute(body).result;
    });
}

EvaluationResult Evaluator::invoke(Expression call, Function f, Statement body)
{
    uint32_t base = bindings->size();
    /* [expr.call]/7: the object, then the arguments, converted, in the
       caller's objects (all before the parameters' slots: evaluating one
       may make objects of its own); a reference is bound to its
       argument's object */
    Optional<uint64_t> object;
    if (call.kind() == ExpressionKind::MemberCall) {
        EvaluationResult pointer = evaluate(call.object_pointer());
        if (pointer.status != EvaluationStatus::Value) {
            bindings->truncate(base);
            return pointer;
        }
        object = pointer.value;
    }
    ParameterList parameters = f.definition_parameters();
    uint32_t first = bindings->size();
    for (uint32_t i = 0; i < call.arguments().size(); i++)
        push({});
    uint32_t at = first;
    auto parameter = parameters.begin();
    for (Expression argument : call.arguments()) {
        if (parameter == parameters.end()) {
            bindings->truncate(base);
            return unsupported_call(call, "the constant evaluation of a call "
                                          "with these arguments");
        }
        bool reference = static_cast<bool>((*parameter).type.as_reference());
        EvaluationResult value;
        if (reference)
            value = address(argument);
        else
            value = evaluate(argument);
        if (value.status != EvaluationStatus::Value) {
            bindings->truncate(base);
            return value;
        }
        /* (a call of a nonnull function) */
        if (f.is_nonnull() && (*parameter).type.as_pointer() && !value.value) {
            bindings->truncate(base);
            return failed_call(Violation::NullArgument, call);
        }
        Binding binding = (*bindings)[at];
        binding.initialized = true;
        binding.reference = reference;
        binding.value = value.value;
        bindings->set(at, binding);
        at++;
        ++parameter;
    }
    /* [basic.scope.param]/1: each named parameter is a variable of the
       function parameter scope, in order */
    uint32_t end = first + call.arguments().size();
    at = first;
    Scope::Members variable = f.parameter_scope()->begin();
    for (Parameter declared : parameters) {
        if (at == end) {
            bindings->truncate(base);
            return unsupported_call(call, "the constant evaluation of a call "
                                          "with these arguments");
        }
        if (declared.name) {
            Binding binding = (*bindings)[at];
            binding.variable = (*variable).index();
            bindings->set(at, binding);
            ++variable;
        }
        at++;
    }
    EvaluationResult result;
    {
        Restore<uint32_t> frame(frame_base, first);
        Restore<Optional<uint64_t>> self(this_value, object);
        Restore<uint32_t> deeper(depth, depth + 1);
        Restore<bool> initializer(in_initializer, false);
        Restore<bool> referring(
            returns_reference,
            static_cast<bool>(f.return_type().as_reference()));
        Restore<Optional<Statement>> label(seeking, none_value);
        Restore<Optional<Expression>> innermost(calling, call);
        Restore<Optional<Assignment>> assignment(assigning, none_value);
        Flow flow = execute(body);
        if (flow.jump == Jump::Done)
            result = flow.result;
        else if (!f.return_type().is_void())
            result = failed_call(Violation::NoReturn, call);
    }
    bindings->truncate(base);
    return result;
}

} // namespace cplusplus::sema2
