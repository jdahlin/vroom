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

/* the types whose values an EvaluationResult holds */
static bool has_scalar_value(Type type)
{
    return type.is_integral() || type.is_enumeration() ||
           type.is_floating_point();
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
    if (f.constexpr_kind() == ConstexprKind::Consteval)
        return unsupported_call(call, "an immediate invocation");
    if (f.object_class() || f.parameters().variadic())
        return unsupported_call(call, "the constant evaluation of a call of "
                                      "a member or variadic function");
    bool scalars =
        f.return_type().is_void() || has_scalar_value(f.return_type());
    for (Parameter parameter : f.definition_parameters())
        scalars = scalars && has_scalar_value(parameter.type);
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
    if (bindings)
        return invoke(call, f, *body);
    ScratchFrame<Binding> objects(context.scratch);
    Restore<ScratchFrame<Binding> *> active(bindings);
    bindings = &objects;
    Restore<uint32_t> base(frame_base, 0);
    steps = 0;
    return invoke(call, f, *body);
}

/* [implimits]: of the innermost call */
EvaluationResult Evaluator::out_of_steps() const
{
    return failed_call(Violation::StepsExceeded, *calling);
}

EvaluationResult Evaluator::invoke(Expression call, Function f, Statement body)
{
    uint32_t base = bindings->size();
    /* [expr.call]/7: the arguments, converted, in the caller's objects (a
       nested call's are gone before the next is appended) */
    for (Expression argument : call.arguments()) {
        EvaluationResult value = evaluate(argument);
        if (value.status != EvaluationStatus::Value) {
            bindings->truncate(base);
            return value;
        }
        bindings->append({.initialized = true, .value = value.value});
    }
    /* [basic.scope.param]/1: each named parameter is a variable of the
       function parameter scope, in order */
    uint32_t at = base;
    Scope::Members variable = f.parameter_scope()->begin();
    for (Parameter parameter : f.definition_parameters()) {
        if (at == bindings->size()) {
            bindings->truncate(base);
            return unsupported_call(call, "the constant evaluation of a call "
                                          "with these arguments");
        }
        if (parameter.name) {
            Binding binding = (*bindings)[at];
            binding.variable = (*variable).index();
            bindings->set(at, binding);
            ++variable;
        }
        at++;
    }
    EvaluationResult result;
    {
        Restore<uint32_t> frame(frame_base, base);
        Restore<uint32_t> deeper(depth, depth + 1);
        Restore<bool> initializer(in_initializer, false);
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
