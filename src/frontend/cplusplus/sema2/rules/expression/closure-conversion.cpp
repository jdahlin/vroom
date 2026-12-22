/*
 * closure-conversion.cpp: [expr.prim.lambda.closure]/7 a closure type's
 * conversion to pointer to function: "The closure type for a non-generic
 * lambda-expression with no lambda-capture whose constraints (if any) are
 * satisfied has a conversion function to pointer to function with C++
 * language linkage having the same parameter and return types as the
 * closure type's function call operator."
 *
 * The pointer is ([impl.clang]) to a static member function __invoke of the
 * closure type, which calls the operator on an object of its own.
 */
#include "lambda.h"
#include "../../context/expression-nodes.h"
#include "../initialization/initialization.h"
#include "../overload/overload-resolution.h"
#include "../statement/statements.h"
#include "../template/templates.h"
#include "../../context/statement-nodes.h"

namespace cplusplus::sema2
{

/* whether `made` has the operator's parameters and return type */
static bool same_type(Function made, Function call)
{
    ParameterList a = made.parameters();
    ParameterList b = call.parameters();
    if (a.size() != b.size() || !(made.return_type() == call.return_type()))
        return false;
    ParameterList::Iterator other = b.begin();
    for (Parameter parameter : a) {
        if (!(parameter.type == (*other).type))
            return false;
        ++other;
    }
    return true;
}

Analysed<Function> LambdaRules::invoker(Closure closure, Function call)
{
    Name name = context.name_of("__invoke");
    Class of = closure.type();
    for (Declaration member : of.members())
        if (auto function = member.as_function();
            function && function->name() == name && same_type(*function, call))
            return *function;
    Location at = call.where();
    FunctionParameters list = context.parameters_start();
    list.non_throwing = call.declared_parameters().non_throwing;
    for (Parameter parameter : call.parameters())
        context.add_parameter(
            list,
            {.type = parameter.type, .where = parameter.where, .name = name});
    EnteredScope members(context, of.members());
    Function made =
        context.declare_function(at, name, call.return_type(), list, false,
                                 ConstexprKind::Constexpr, false);
    context.closure_invoker(made, call);
    made.mark_static_member(context);
    made.mark_inline(context);
    Restore<bool> instantiating(context.instantiating, true);
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    FunctionScope scope(context, call.return_type(), made.parameters(), made);
    Scope parameters = context.scope();
    ScratchFrame<Expression> arguments(context.scratch);
    for (Declaration parameter : parameters) {
        Variable variable = *parameter.as_variable();
        Type type = variable.type();
        Expression argument = new (context) VariableName(at, variable);
        if (auto c = type.as_class(); c && c->has_nontrivial_copy())
            return context.not_yet(at, "expr.prim.lambda.closure",
                                   "a parameter of a class with a "
                                   "non-trivial copy constructor of a "
                                   "lambda converted to a pointer");
        if (auto reference = type.as_reference();
            reference && !reference->is_lvalue()) {
            auto moved = ExpressionRules(context).explicit_conversion(
                at, type, argument, WrittenCast::Static);
            if (!moved)
                return moved.failure();
            argument = *moved;
        }
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Parameter, .place = at});
        auto value = initialization.copy_initialize(type, argument);
        if (!value)
            return value.failure();
        arguments.append(*value);
    }
    /* (an object without members, which the operator does not read) */
    ScratchFrame<Expression> nothing(context.scratch);
    Expression object = this->made(at, closure, nothing);
    Expression called = new (context) MemberCall(
        at, call,
        new (context) AddressOf(at, new (context) Materialize(object)),
        arguments);
    auto returned = StatementRules(context).returned(at, called, false);
    if (!returned)
        return returned.failure();
    ScratchFrame<Statement> body(context.scratch);
    body.append(*returned);
    made.define(context, new (context) CompoundNode(at, body), list,
                parameters);
    return made;
}

/* /11: "The conversion function or conversion function template is public,
   constexpr, non-virtual, non-explicit, const, and has a non-throwing
   exception specification": it returns `invoker`'s address */
Function LambdaRules::conversion(Closure closure, Function call,
                                 Function invoker)
{
    Location at = call.where();
    Expression name = new (context) FunctionName(at, invoker);
    Type pointer = context.pointer_to(name.type());
    Class of = closure.type();
    for (Declaration member : of.members())
        if (auto function = member.as_function();
            function && function->name().is_conversion() &&
            function->return_type() == pointer)
            return *function;
    FunctionParameters list = context.parameters_start();
    list.non_throwing = true;
    list.noexcept_written = true;
    list.object_cv = {.const_ = true};
    EnteredScope members(context, of.members());
    Function made =
        context.declare_function(at, Name::conversion(), pointer, list, false,
                                 ConstexprKind::Constexpr, false);
    context.closure_invoker(made, call);
    made.mark_inline(context);
    FunctionScope scope(context, pointer, made.parameters(), made);
    ScratchFrame<Statement> body(context.scratch);
    Expression converted = new (context)
        ConversionExpression(name, pointer, ConversionKind::FunctionToPointer);
    body.append(new (context) ReturnNode(at, converted));
    made.define(context, new (context) CompoundNode(at, body), list,
                context.scope());
    return made;
}

Analysed<Optional<Expression>>
LambdaRules::function_pointer(Expression e, Optional<Type> target)
{
    auto c = e.type().as_class();
    if (!c || !c->is_closure())
        return Optional<Expression>();
    Closure closure = *c->closure();
    if (closure.has_lambda_capture() || context.in_template())
        return Optional<Expression>();
    Location at = e.where();
    Optional<Function> call = closure.call_operator()->as_function();
    TemplateRules templates(context);
    if (auto generic = closure.call_operator()->as_template()) {
        /* /7: "For a generic lambda with no lambda-capture, the closure type
           has a conversion function template to pointer to function" */
        Optional<PointerType> pointer;
        if (target)
            pointer = target->as_pointer();
        if (!pointer)
            return Optional<Expression>();
        auto type = pointer->pointee().as_function_type();
        if (!type || type->is_variadic())
            return Optional<Expression>();
        FunctionParameters list = context.parameters_start();
        for (Type parameter : type->parameter_types())
            context.add_parameter(list, {.type = parameter, .where = at});
        auto found = templates.declared_specialization(
            *generic, none_value, context.parameter_list(list), {});
        if (!found)
            return found.failure();
        if (!*found)
            return Optional<Expression>();
        call = *found;
        if (Checked defined = templates.define(*call); !defined)
            return defined.failure();
        if (!(call->return_type() == type->return_type()))
            return Optional<Expression>();
    }
    if (call->parameters().variadic())
        return context.not_yet(at, "expr.prim.lambda.closure",
                               "a variadic lambda converted to a pointer");
    auto function = invoker(closure, *call);
    if (!function)
        return function.failure();
    Expression object = e;
    if (e.is_prvalue())
        object = new (context) Materialize(e);
    ScratchFrame<Expression> nothing(context.scratch);
    return Optional<Expression>(
        new (context) MemberCall(at, conversion(closure, *call, *function),
                                 new (context) AddressOf(at, object), nothing));
}

Analysed<Expression> LambdaRules::operand(Expression e)
{
    auto pointer = function_pointer(e, none_value);
    if (!pointer)
        return pointer.failure();
    if (*pointer)
        return **pointer;
    return e;
}

} // namespace cplusplus::sema2
