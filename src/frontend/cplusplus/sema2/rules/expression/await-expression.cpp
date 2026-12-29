/*
 * await-expression.cpp: [expr.await] Await, and [expr.yield] Yielding a
 * value, which is an await-expression of p.yield_value(e).
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_declaration;
import :context;
import :rules_class;
import :rules_initialization;
import :rules_template;
import :rules_expression;

extern "C++" {

namespace cplusplus::sema2
{

/* /2: "An await-expression shall appear only in a potentially-evaluated
   expression within the compound-statement of a function-body outside of a
   handler ([except.pre])."  "An await-expression shall not appear in a
   default argument".  (One in a static local's initializer, ill-formed too,
   is accepted as clang's is, [impl.clang]) */
Checked CoroutineRules::suspension_context()
{
    if (!context.enclosing_function())
        return context.ill_formed(at, "expr.await",
                                  "'{}' cannot be used outside a function",
                                  keyword);
    if (context.within.unevaluated && !context.nesting.discarded)
        return context.ill_formed(at, "expr.await",
                                  "'{}' cannot be used in an unevaluated "
                                  "context",
                                  keyword);
    if (context.nesting.handler)
        return context.ill_formed(at, "expr.await",
                                  "'{}' cannot be used in the handler of a "
                                  "try block",
                                  keyword);
    if (context.scope().kind() != ScopeKind::Block)
        return context.ill_formed(at, "expr.await",
                                  "'{}' cannot be used outside a function",
                                  keyword);
    return done;
}

Expression CoroutineRules::promise_object()
{
    return new (context) DeclaredValue(
        at, Type::of_class(*context.coroutine.promise), ValueCategory::Lvalue,
        {.kind = CoroutineValue::Kind::Promise});
}

/* ([basic.lookup.classref], [over.call.func]) */
Analysed<Optional<Expression>>
CoroutineRules::member_call(Expression object, const char *name,
                            const ScratchFrame<Expression> &arguments)
{
    auto c = object.type().as_class();
    if (!c)
        return Optional<Expression>();
    if (Checked complete = TemplateRules(context).complete(*c); !complete)
        return complete.failure();
    Name member = context.name_of(name);
    auto found = MemberLookupRules(context).lookup(*c, member, at);
    if (!found)
        return found.failure();
    if (found->found.empty())
        return Optional<Expression>();
    ExpressionRules expressions(context);
    ScratchFrame<SyntaxElement> no_syntax(context.scratch);
    /* ([over.call.object], a pointer to a function: a data member's value is
       called) */
    if (Declaration first = *found->found.first();
        !first.as_function() && !first.as_template()) {
        auto value = expressions.member_expression({.object = object,
                                                    .member = {},
                                                    .place = at,
                                                    .specified = {},
                                                    .name = member,
                                                    .found = found->found});
        if (!value)
            return value.failure();
        auto called = expressions.called_value(
            {.callee = {}, .at = at, .parenthesis = at, .closing = at}, *value,
            arguments, no_syntax);
        if (!called)
            return called.failure();
        return Optional<Expression>(*called);
    }
    auto called = expressions.member_function_call(SyntaxElement(), at, member,
                                                   object, found->found,
                                                   arguments, no_syntax, at);
    if (!called)
        return called.failure();
    return Optional<Expression>(*called);
}

Analysed<Expression>
CoroutineRules::required_call(Expression object, const char *name,
                              const ScratchFrame<Expression> &arguments,
                              const char *subclause)
{
    auto called = member_call(object, name, arguments);
    if (!called)
        return called.failure();
    if (*called)
        return **called;
    if (!object.type().as_class())
        return context.ill_formed(at, subclause,
                                  "member reference base type '{}' is not a "
                                  "structure or union",
                                  object.type());
    return context.ill_formed(at, subclause, "no member named '{}' in '{}'",
                              context.name_of(name), object.type());
}

/* the function a call names, but for one through a pointer */
static Optional<Function> called_function(Expression call)
{
    if (call.kind() == ExpressionKind::Call ||
        call.kind() == ExpressionKind::MemberCall)
        return call.called();
    return none_value;
}

/* ([temp.dep.candidate]: one declared after the template that no
   argument-dependent lookup finds is reported, [impl.clang]) */
Analysed<Optional<Expression>> CoroutineRules::operator_co_await(Expression a)
{
    ExpressionRules expressions(context);
    expressions.template_wrote = template_wrote;
    auto chosen = expressions.overloaded_operator(
        at, PreprocessingOpOrPunc::Count, a, none_value);
    if (!chosen || *chosen || !template_wrote)
        return chosen;
    auto later = ExpressionRules(context).overloaded_operator(
        at, PreprocessingOpOrPunc::Count, a, none_value);
    if (!later)
        return later.failure();
    if (*later)
        return context.ill_formed(
            at, "temp.dep.candidate",
            "call to function 'operator co_await' that is neither visible in "
            "the template definition nor found by argument-dependent lookup");
    return Optional<Expression>();
}

Analysed<Expression> CoroutineRules::awaited(Expression a)
{
    ExpressionRules expressions(context);
    /* /3: "o is determined by enumerating the applicable operator co_await
       functions for an argument a ([over.match.oper]), and choosing the best
       one through overload resolution"; none viable: a */
    auto chosen = operator_co_await(a);
    if (!chosen)
        return chosen.failure();
    Expression o = chosen->value_or(a);
    /* "If o would be a prvalue, the temporary materialization conversion
       ([conv.rval]) is applied."  "e is an lvalue referring to the result
       of evaluating the (possibly-converted) o." */
    if (o.is_prvalue() && !o.type().is_void()) {
        if (Checked complete = TemplateRules(context).complete(o.type());
            !complete)
            return complete.failure();
        o = new (context) Materialize(o);
    }
    Expression e =
        new (context) DeclaredValue(at, o.type(), ValueCategory::Lvalue,
                                    {.kind = CoroutineValue::Kind::Awaiter});
    ScratchFrame<Expression> none(context.scratch);
    /* "await-ready is the expression e.await_ready(), contextually
       converted to bool." */
    auto ready = required_call(e, "await_ready", none, "expr.await");
    if (!ready)
        return ready.failure();
    auto tested = expressions.contextually_converted(at, *ready);
    if (!tested)
        return tested.failure();
    if (!*tested)
        return context.ill_formed(at, "expr.await",
                                  "value of type '{}' is not contextually "
                                  "convertible to 'bool'",
                                  ready->type());
    /* "await-suspend is the expression e.await_suspend(h), which shall be a
       prvalue of type void, bool, or std::coroutine_handle<Z> for some type
       Z."; h is std::coroutine_handle<P>::from_address(the frame) */
    ScratchFrame<Expression> frame(context.scratch);
    frame.append(new (context) DeclaredValue(
        at, context.pointer_to(Type::fundamental(FundamentalType::Void)),
        ValueCategory::Prvalue, {.kind = CoroutineValue::Kind::Frame}));
    auto handle_class = handle_type();
    if (!handle_class)
        return handle_class.failure();
    Class own = *handle_class;
    auto made =
        required_call(new (context) DeclaredValue(at, Type::of_class(own),
                                                  ValueCategory::Lvalue),
                      "from_address", frame, "expr.await");
    if (!made)
        return made.failure();
    ScratchFrame<Expression> handle(context.scratch);
    handle.append(*made);
    auto suspend = required_call(e, "await_suspend", handle, "expr.await");
    if (!suspend)
        return suspend.failure();
    Type type = suspend->type();
    bool allowed =
        type.is_void() ||
        type.unqualified() == Type::fundamental(FundamentalType::Bool);
    if (auto c = type.as_class())
        if (auto specialization = c->specialization())
            allowed = specialization->of() == own.specialization()->of();
    if (!allowed || !suspend->is_prvalue()) {
        Location where = at;
        if (auto function = called_function(*suspend)) {
            where = function->where();
            type = function->return_type();
        }
        Failed failed = context.ill_formed(
            where, "expr.await",
            "return type of 'await_suspend' is required to be 'void' or "
            "'bool' (have '{}')",
            type);
        context.note(at, "call to 'await_suspend' implicitly required by "
                         "coroutine function here");
        return failed;
    }
    auto resume = required_call(e, "await_resume", none, "expr.await");
    if (!resume)
        return resume.failure();
    ScratchFrame<Expression> parts(context.scratch);
    parts.append(o);
    parts.append(**tested);
    parts.append(*suspend);
    parts.append(*resume);
    /* /5.1: "coroutine_handle<Z>::resume" of the handle, as the jump to the
       coroutine it names */
    if (type.as_class()) {
        auto address = member_call(*suspend, "address", none);
        if (!address)
            return address.failure();
        if (*address)
            parts.append(**address);
    }
    return new (context) AwaitNode(at, parts);
}

Checked CoroutineRules::awaiting()
{
    if (Checked checked = suspension_context(); !checked)
        return checked;
    return start();
}

Analysed<Expression> CoroutineRules::await(AwaitExpression expression)
{
    if (Checked checked = suspension_context(); !checked)
        return checked.failure();
    auto operand = ExpressionRules(context).expression(
        syntax::awaited_operand(expression));
    if (!operand)
        return operand.failure();
    /* ([impl.clang]: an operand in error makes no coroutine) */
    if (Checked started = start(); !started)
        return started.failure();
    return resolved(CoroutineKeyword::Await, *operand);
}

/* [temp.dep.expr]: of the type it has where the promise type and the operand
   are known, which later declarations use ([impl.clang]) */
Analysed<Expression> CoroutineRules::suspend(CoroutineKeyword which,
                                             Optional<Expression> operand)
{
    ScratchFrame<Expression> operands(context.scratch);
    if (operand)
        operands.append(*operand);
    Optional<Type> type;
    if (context.coroutine.promise &&
        !(operand && operand->is_type_dependent())) {
        Restore<bool> as_defined(context.coroutine.templated, false);
        auto made = resolved(which, operand);
        if (!made)
            return made.failure();
        if (which != CoroutineKeyword::Return)
            type = made->type();
        if (type && !made->is_prvalue())
            type = context.reference_to(*type, made->category() ==
                                                   ValueCategory::Lvalue);
    }
    return Expression(new (context) DependentOperationNode(
        at, DependentForm::Suspend, static_cast<uint8_t>(which),
        operands.span(), type));
}

Analysed<Expression> CoroutineRules::instantiated(CoroutineKeyword which,
                                                  Optional<Expression> operand)
{
    if (which == CoroutineKeyword::Yield)
        keyword = "co_yield";
    else if (which == CoroutineKeyword::Return)
        keyword = "co_return";
    if (Checked started = start(); !started)
        return started.failure();
    return resolved(which, operand);
}

Analysed<Expression> CoroutineRules::resolved(CoroutineKeyword which,
                                              Optional<Expression> operand)
{
    /* (a generic lambda's body, substituted for the template around it,
       too) */
    if (context.coroutine.templated)
        return suspend(which, operand);
    switch (which) {
    case CoroutineKeyword::Await:
        return await_value(*operand);
    case CoroutineKeyword::Yield:
        return yield_value(*operand);
    case CoroutineKeyword::Return:
        break;
    }
    return return_value(operand);
}

Analysed<Expression> CoroutineRules::await_value(Expression operand)
{
    /* /3: "the unqualified-id await_transform is looked up within the scope
       of P by class member access lookup ([basic.lookup.classref]), and if
       this lookup finds at least one declaration, then a is
       p.await_transform(cast-expression)" */
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(operand);
    auto transformed =
        member_call(promise_object(), "await_transform", arguments);
    if (!transformed)
        return transformed.failure();
    return awaited(transformed->value_or(operand));
}

/* [expr.yield]/1: "Let e be the operand of the yield-expression and p be an
   lvalue naming the promise object of the enclosing coroutine
   ([dcl.fct.def.coroutine]), then the yield-expression is equivalent to the
   expression co_await p.yield_value(e)." */
Analysed<Expression> CoroutineRules::yield(YieldExpression expression)
{
    keyword = "co_yield";
    if (Checked checked = suspension_context(); !checked)
        return checked.failure();
    auto value = InitializationRules(context).clause(
        syntax::yielded_operand(expression));
    if (!value)
        return value.failure();
    if (Checked started = start(); !started)
        return started.failure();
    return resolved(CoroutineKeyword::Yield, *value);
}

Analysed<Expression> CoroutineRules::yield_value(Expression value)
{
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(value);
    auto yielded =
        required_call(promise_object(), "yield_value", arguments, "expr.yield");
    if (!yielded)
        return yielded.failure();
    return awaited(*yielded);
}

} // namespace cplusplus::sema2

} // extern "C++"
