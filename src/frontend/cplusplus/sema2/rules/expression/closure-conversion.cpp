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
#include "constant-expression.h"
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
    if (call.constexpr_kind() == ConstexprKind::Consteval)
        made.mark_immediate(context);
    made.mark_static_member(context);
    made.mark_inline(context);
    Restore<bool> instantiating(context.instantiating, true);
    Restore<uint32_t> evaluated(context.within.unevaluated, 0);
    FunctionScope scope(context, call.return_type(), made.parameters(), made);
    Scope parameters = context.scope();
    ScratchFrame<Expression> arguments(context.scratch);
    for (Declaration parameter : parameters) {
        Variable variable = *parameter.as_variable();
        Type type = variable.type();
        Expression argument = new (context) VariableName(at, variable);
        /* [expr.prim.lambda.closure]/7: the operator's parameter of class
           type is the invoker's own object, not copied or moved */
        if (type.as_class()) {
            arguments.append(new (context) ForwardedNode(argument));
            continue;
        }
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

/* the type of a pointer to a function of the operator's parameters and
   return type */
static Type pointer_to_operator(Context &context, Function call)
{
    FunctionParameters parameters = call.declared_parameters();
    parameters.object_cv = {};
    return context.pointer_to(
        context.function_type(call.return_type(), parameters));
}

/* /11: "The conversion function or conversion function template is public,
   constexpr, non-virtual, non-explicit, const, and has a non-throwing
   exception specification" */
Function LambdaRules::conversion(Class of, Function call)
{
    Location at = call.where();
    Type pointer = pointer_to_operator(context, call);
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
        context.declare_function(at, Name::conversion_function(), pointer, list,
                                 false, ConstexprKind::Constexpr, false);
    context.closure_invoker(made, call);
    context.member_accessed(made, MemberAccess::Public, false);
    made.mark_inline(context);
    return made;
}

/* (a template's own closure type is converted where it is instantiated, any
   other in a template too) */
Checked LambdaRules::declare_conversion(Class of)
{
    Closure closure = *of.closure();
    if (closure.has_lambda_capture() || Declaration(of).is_pattern() ||
        !closure.call_operator())
        return done;
    /* (P0847R7: none of an explicit object parameter's) */
    auto call = closure.call_operator()->as_function();
    if (!call || call->has_explicit_object())
        return done;
    /* (/7: "whose constraints (if any) are satisfied") */
    if (call->trailing_requires_clause()) {
        auto satisfied = TemplateRules(context).satisfies(*call, call->where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            return done;
    }
    /* ([except.spec]/13: part of the type of what it returns) */
    if (Checked known = TemplateRules(context).exception_needed(*call); !known)
        return known;
    (void)conversion(of, *call);
    return done;
}

/* /7: "For a generic lambda with no lambda-capture, the closure type has a
   conversion function template to pointer to function" */
Analysed<Optional<Function>>
LambdaRules::conversion_candidate(Location at, Class of, Type to)
{
    Closure closure = *of.closure();
    if (closure.has_lambda_capture() || Declaration(of).is_pattern() ||
        !closure.call_operator())
        return Optional<Function>();
    auto generic = closure.call_operator()->as_template();
    to = to.without_reference();
    auto pointer = to.as_pointer();
    if (!generic || !pointer || !generic->pattern() ||
        generic->pattern()->as_function()->has_explicit_object())
        return Optional<Function>();
    auto type = pointer->pointee().as_function_type();
    if (!type || type->is_variadic())
        return Optional<Function>();
    FunctionParameters list = context.parameters_start();
    for (Type parameter : type->parameter_types())
        context.add_parameter(list, {.type = parameter, .where = at});
    TemplateRules templates(context);
    auto call = templates.declared_specialization(
        *generic, none_value, context.parameter_list(list), {});
    if (!call)
        return call.failure();
    if (!*call)
        return Optional<Function>();
    if (Checked defined = templates.define(**call); !defined)
        return defined.failure();
    if (!((*call)->return_type() == type->return_type()))
        return Optional<Function>();
    if (Checked known = templates.exception_needed(**call); !known)
        return known.failure();
    return Optional<Function>(conversion(of, **call));
}

/* it returns the invoker's address */
Checked LambdaRules::define_conversion(Function made)
{
    Closure closure = *made.object_class()->closure();
    Optional<Function> call = closure.call_operator()->as_function();
    if (auto specialization = made.specialization())
        call = specialization->declaration().as_function();
    Location at = call->where();
    /* [expr.prim.id]/4: the conversion's body names an immediate function,
       outside what is one */
    if (call->constexpr_kind() == ConstexprKind::Consteval &&
        !ConstantExpressionRules(context).in_immediate_context())
        context.ill_formed(at, "expr.prim.id",
                           "cannot take address of immediate call operator of "
                           "'{}' outside of an immediate invocation",
                           Type::of_class(closure.type()));
    /* (a static lambda's operator() needs no invoker) */
    Analysed<Function> function = *call;
    if (!call->is_static_member()) {
        if (call->parameters().variadic())
            return context.not_yet(at, "expr.prim.lambda.closure",
                                   "a variadic lambda converted to a pointer");
        function = invoker(closure, *call);
    }
    if (!function)
        return function.failure();
    EnteredScope members(context, made.object_class()->members());
    Type pointer = made.return_type();
    FunctionScope scope(context, pointer, made.parameters(), made);
    ScratchFrame<Statement> body(context.scratch);
    Expression converted = new (context)
        ConversionExpression(new (context) FunctionName(at, *function), pointer,
                             ConversionKind::FunctionToPointer);
    body.append(new (context) ReturnNode(at, converted));
    made.define(context, new (context) CompoundNode(at, body),
                made.declared_parameters(), context.scope());
    return done;
}

} // namespace cplusplus::sema2
