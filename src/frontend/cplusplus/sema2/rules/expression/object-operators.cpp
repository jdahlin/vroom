/*
 * object-operators.cpp: the postfix operators of an object of class type:
 * [over.call] a call through it, [over.sub] its subscript, [over.ref] a
 * class member access through it.  Each is a call of member functions
 * found by the operator's name.
 */
#include "expressions.h"
#include "../overload/user-conversion.h"
#include "../../context/expression-nodes.h"
#include "../class/member-lookup.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* the member functions of `object`'s class (completed, [temp.inst]/2)
   named `name` */
Analysed<LookupResult> ExpressionRules::member_operators(Location at, Name name,
                                                         Expression object)
{
    Type type = object.type().unqualified();
    if (Checked made = TemplateRules(context).complete(type); !made)
        return made.failure();
    auto looked_up =
        MemberLookupRules(context).lookup(*type.as_class(), name, at);
    if (!looked_up)
        return looked_up.failure();
    return looked_up->found;
}

/* [over.call]/1: "a call expression where the postfix-expression is of
   class type ... x(arg1, ...) is interpreted as x.operator()(arg1, ...)
   for a class object x of type T if T::operator()(T1, T2, T3) exists and
   if the operator is selected as the best match function by the overload
   resolution mechanism"; /2: or a surrogate call function calls the result
   of a conversion function */
Analysed<Expression>
ExpressionRules::object_call(const CallPlace &place, Expression object,
                             const ScratchFrame<Expression> &arguments,
                             const ScratchFrame<SyntaxElement> &written)
{
    Name name = Name::operator_of(PreprocessingOpOrPunc::LeftParenthesis);
    auto found = member_operators(place.at, name, object);
    if (!found)
        return found.failure();
    /* (a closure type's operator() is a better match than its conversion to
       a pointer to function, which takes the same arguments) */
    Analysed<Optional<Expression>> surrogate{Optional<Expression>()};
    if (!object.type().as_class()->is_closure())
        surrogate = UserConversionRules(context, false).to_function(object);
    if (!surrogate)
        return surrogate.failure();
    if (*surrogate && !found->empty())
        return context.not_yet(place.at, "over.call.object",
                               "a surrogate call function beside operator()");
    if (*surrogate)
        return called_value(place, **surrogate, arguments, written);
    if (found->empty())
        return context.ill_formed(place.at, "over.call.object",
                                  "type '{}' does not provide a call operator",
                                  object.type());
    return member_function_call(place.callee, place.at, name, object, *found,
                                arguments, written, place.closing);
}

/* [over.sub]/1: "a subscripting expression x[y] is interpreted as
   x.operator[](y) for a class object x of type T if T::operator[](T1)
   exists and if the operator is selected as the best match function by the
   overload resolution mechanism" */
Analysed<Expression> ExpressionRules::object_subscript(Location at,
                                                       Expression object,
                                                       Expression index)
{
    Name name = Name::operator_of(PreprocessingOpOrPunc::LeftBracket);
    auto found = member_operators(at, name, object);
    if (!found)
        return found.failure();
    if (found->empty())
        return context.ill_formed(
            at, "over.sub", "type '{}' does not provide a subscript operator",
            object.type());
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(index);
    ScratchFrame<SyntaxElement> written(context.scratch);
    return member_function_call(SyntaxElement(), at, name, object, *found,
                                arguments, written, at);
}

/* [over.ref]/1: "An expression x->m is interpreted as (x.operator->())->m
   for a class object x of type T if T::operator->() exists and if the
   operator is selected as the best match function by the overload
   resolution mechanism": the pointer that is left, or the class object of
   no operator-> */
Analysed<Expression> ExpressionRules::arrow_operand(Location op,
                                                    Expression object)
{
    Name name = Name::operator_of(PreprocessingOpOrPunc::Arrow);
    ScratchFrame<Type> passed(context.scratch);
    while (object.type().as_class()) {
        Type type = object.type().unqualified();
        for (Type earlier : passed)
            if (earlier == type)
                return context.ill_formed(
                    op, "over.ref", "circular pointer delegation detected");
        passed.append(type);
        auto found = member_operators(op, name, object);
        if (!found)
            return found.failure();
        if (found->empty())
            return object;
        ScratchFrame<Expression> none(context.scratch);
        ScratchFrame<SyntaxElement> written(context.scratch);
        auto called = member_function_call(SyntaxElement(), op, name, object,
                                           *found, none, written, op);
        if (!called)
            return called.failure();
        object = *called;
    }
    return object;
}

} // namespace cplusplus::sema2
