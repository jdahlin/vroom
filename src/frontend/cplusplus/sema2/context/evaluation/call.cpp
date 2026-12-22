/*
 * call.cpp: the evaluation of a call of a constexpr function
 * (evaluator.h): its arguments in the caller's objects, then its body.
 */
#include <bit>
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

/* [impl.clang]: __builtin_expect's value is its first argument, both
   evaluated */
EvaluationResult Evaluator::builtin_call(Expression call, BuiltinId builtin)
{
    /* (these have side effects no constant expression has) */
    if (builtin == BuiltinId::Alloca || builtin == BuiltinId::MemSet)
        return failed_call(Violation::NonConstexprCall, call);
    /* (clang evaluates the others) */
    if (builtin != BuiltinId::Expect && builtin != BuiltinId::Popcountg) {
        if (folding())
            return {.status = EvaluationStatus::NotConstant};
        return unsupported_call(call, "the constant evaluation of this "
                                      "builtin");
    }
    Expression::Arguments arguments = call.arguments();
    auto next = arguments.begin();
    EvaluationResult first = evaluate(*next);
    if (first.status != EvaluationStatus::Value)
        return first;
    if (builtin == BuiltinId::Popcountg) {
        first.value = static_cast<uint64_t>(std::popcount(first.value));
        return first;
    }
    EvaluationResult second = evaluate(*++next);
    if (second.status != EvaluationStatus::Value)
        return second;
    return first;
}

EvaluationResult Evaluator::call(Expression call)
{
    Function f = call.called();
    if (f.builtin() != BuiltinId::None)
        return builtin_call(call, f.builtin());
    /* (lowering calls what the program calls; only a constant
       initialization asks a call's value) */
    if (folding())
        return {.status = EvaluationStatus::NotConstant};
    /* [expr.const]/5.2: "an invocation of a non-constexpr function" */
    if (f.constexpr_kind() == ConstexprKind::None)
        return failed_call(Violation::NonConstexprCall, call);
    bool member = call.kind() == ExpressionKind::MemberCall;
    if ((f.object_class() && !member) || f.is_virtual() ||
        f.parameters().variadic())
        return unsupported_call(call, "the constant evaluation of a call of "
                                      "this function");
    Type returned = f.return_type();
    bool laid_out =
        returned.is_void() || static_cast<bool>(slot_count(returned));
    for (Parameter parameter : f.definition_parameters()) {
        auto c = parameter.type.as_class();
        laid_out = laid_out && slot_count(parameter.type) &&
                   !(c && c->has_nontrivial_destructor());
    }
    if (!laid_out)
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
        with_objects([&] { return called(call, f, *body); });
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

/* a call of `f`, of a class result in an object of its own when nothing
   else is to hold it */
EvaluationResult Evaluator::called(Expression call, Function f, Statement body)
{
    auto c = f.return_type().as_class();
    Optional<uint64_t> into;
    if (c) {
        into = result_object;
        if (!into) {
            if (c->has_nontrivial_destructor())
                return unsupported_call(call, "a temporary of this type");
            uint32_t slot = bindings->size();
            push_object(*class_slot_count(*c), {}, false);
            into = designator(slot);
        }
    }
    Restore<Optional<uint64_t>> result(result_object, into);
    return invoke(call, f, body, true);
}

EvaluationResult Evaluator::invoke(Expression call, Function f, Statement body,
                                   bool arguments)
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
    uint32_t given = 0;
    if (arguments)
        given = call.arguments().size();
    uint32_t first = bindings->size();
    auto parameter = parameters.begin();
    for (uint32_t i = 0; i < given; i++, ++parameter) {
        if (parameter == parameters.end()) {
            bindings->truncate(base);
            return unsupported_call(call, "the constant evaluation of a call "
                                          "with these arguments");
        }
        auto slots = slot_count((*parameter).type);
        if (!slots) {
            bindings->truncate(base);
            return unsupported_call(call, "the constant evaluation of a call "
                                          "with an argument of this type");
        }
        push_object(*slots, {}, false);
    }
    uint32_t end = bindings->size();
    uint32_t at = first;
    parameter = parameters.begin();
    Expression::Arguments passed = call.arguments();
    auto next = passed.begin();
    for (uint32_t i = 0; i < given; i++, ++parameter, ++next) {
        Expression argument = *next;
        Type type = (*parameter).type;
        bool reference = static_cast<bool>(type.as_reference());
        EvaluationResult value;
        if (reference)
            value = address(argument);
        else
            value = initialize(at, type, argument);
        if (value.status != EvaluationStatus::Value) {
            bindings->truncate(base);
            return value;
        }
        /* (a call of a nonnull function) */
        if (f.is_nonnull() && type.as_pointer() && !(*bindings)[at].value) {
            bindings->truncate(base);
            return failed_call(Violation::NullArgument, call);
        }
        if (reference) {
            Binding binding = (*bindings)[at];
            binding.reference = true;
            bindings->set(at, binding);
            set_value(at, value.value);
        }
        at += *slot_count(type);
    }
    /* [basic.scope.param]/1: each named parameter is a variable of the
       function parameter scope, in order */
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
        at += *slot_count(declared.type);
    }
    Optional<uint64_t> made;
    if (f.is_constructor()) {
        made = constructing;
        object = made;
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
        Flow flow;
        if (made) {
            Restore<Optional<uint64_t>> none(result_object, none_value);
            Located target = designated(*made, call);
            if (target.slot)
                flow = failed_flow(member_initializers(f, *f.object_class(),
                                                       *target.slot, call));
            else
                flow = failed_flow(target.failure);
            if (flow.result.status == EvaluationStatus::Value)
                flow = execute(body);
        } else {
            flow = execute(body);
        }
        flow = leave(first, flow);
        if (flow.jump == Jump::Done)
            result = flow.result;
        else if (!f.return_type().is_void() && !made)
            result = failed_call(Violation::NoReturn, call);
    }
    bindings->truncate(base);
    return result;
}

} // namespace cplusplus::sema2
