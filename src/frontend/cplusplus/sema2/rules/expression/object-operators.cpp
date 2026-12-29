/*
 * object-operators.cpp: the postfix operators of an object of class type:
 * [over.call] a call through it, [over.sub] its subscript, [over.ref] a
 * class member access through it.  Each is a call of member functions
 * found by the operator's name.
 */
#include "expressions.h"
#include "../overload/candidate-functions.h"
#include "../overload/overload-resolution.h"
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

/* [over.call.object]/2: the one of `surrogates` that overload resolution
   chooses for a call of `object` over its operator()s `operators`; none:
   one of these, or nothing viable */
Analysed<Optional<Function>>
ExpressionRules::chosen_surrogate(Location at, Expression object,
                                  LookupResult operators,
                                  const OwnedArray<Function> &surrogates,
                                  const ScratchFrame<Expression> &arguments)
{
    /* /3: "the argument expressions present in the function call syntax
       preceded by the implied object argument (E)" */
    ScratchFrame<Expression> all(context.scratch);
    all.append(object);
    for (Expression argument : arguments)
        all.append(argument);
    OverloadResolution resolution(
        context, at, Name::operator_of(PreprocessingOpOrPunc::LeftParenthesis),
        all);
    resolution.operands();
    if (Checked considered = CandidateFunctions(context, arguments, object)
                                 .consider(resolution, operators);
        !considered)
        return considered.failure();
    /* "a surrogate call function with the unique name call-function and
       having the form R call-function ( conversion-type-id F, P_1 a_1, ...,
       P_n a_n)" */
    OwnedArray<Function> made;
    for (Function surrogate : surrogates) {
        Type to = surrogate.return_type();
        Type called = UserConversionRules::yielded(context, surrogate);
        if (auto pointer = called.as_pointer())
            called = pointer->pointee();
        FunctionType type = *called.as_function_type();
        FunctionParameters list = context.parameters_start();
        context.add_parameter(
            list, {.type = to, .where = surrogate.where(), .name = none_value});
        for (Type parameter : type.parameter_types())
            context.add_parameter(list, {.type = parameter,
                                         .where = surrogate.where(),
                                         .name = none_value});
        list.variadic = type.is_variadic();
        made.append(context.declare_hidden_function(
            context.global_scope(), surrogate.where(), surrogate.name(),
            type.return_type(), list, ConstexprKind::None));
        resolution.consider(made[made.size() - 1]);
    }
    OverloadResolution::Attempt attempt(resolution);
    auto viable = resolution.any_viable(attempt);
    if (!viable)
        return viable.failure();
    if (!*viable)
        return Optional<Function>();
    auto best = resolution.best_viable_function(attempt);
    if (!best)
        return best.failure();
    for (uint32_t i = 0; i < made.size(); i++)
        if (Declaration(made[i]) == Declaration(*best))
            return Optional<Function>(surrogates[i]);
    return Optional<Function>();
}

/* whether `type` is a class of the current instantiation, some of whose bases
   are known only there */
static bool has_dependent_bases(Type type)
{
    auto c = type.as_class();
    return c && c->is_pattern() && c->dependent_base_count() != 0;
}

/* `call`, written with the operator */
Analysed<Expression> ExpressionRules::as_operator(Analysed<Expression> call)
{
    if (call)
        context.mark_operator_syntax(*call, false);
    return call;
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
       a pointer to function, which takes the same arguments; but a mutable
       lambda's is no candidate for a const object) */
    OwnedArray<Function> surrogates;
    if (!object.type().as_class()->is_closure() || object.type().is_const())
        if (Checked known = UserConversionRules(context, false)
                                .to_functions(object, surrogates);
            !known)
            return known.failure();
    Optional<Function> surrogate;
    if (surrogates.size() == 1 && found->empty())
        surrogate = surrogates[0];
    if (!surrogates.empty() && !surrogate) {
        auto chosen =
            chosen_surrogate(place.at, object, *found, surrogates, arguments);
        if (!chosen)
            return chosen.failure();
        surrogate = *chosen;
    }
    if (surrogate) {
        auto called =
            UserConversionRules(context, false).converted(object, *surrogate);
        if (!called)
            return called.failure();
        return called_value(place, *called, arguments, written);
    }
    if (found->empty() && !surrogates.empty())
        return context.ill_formed(place.at, "over.call.object",
                                  "no matching function for call to object of "
                                  "type '{}'",
                                  object.type());
    /* [temp.dep.type]/9: a dependent base's perhaps */
    if (found->empty() && has_dependent_bases(object.type()))
        return dependent_call(place.at, object, arguments);
    if (found->empty())
        return context.ill_formed(place.at, "over.call.object",
                                  "type '{}' does not provide a call operator",
                                  object.type());
    /* [temp.dep.expr]/3: of the current instantiation, one of a deduced
       return type: the instantiation's call */
    bool waits = of_current_instantiation(object.type()) &&
                 waits_for_instantiation(*found, arguments);
    /* (or that takes the current instantiation: std::ranges::reverse(*this)) */
    for (Expression argument : arguments)
        waits = waits || associates_current_instantiation(argument.type());
    if (waits)
        return dependent_call(place.at, object, arguments);
    return as_operator(member_function_call(place.callee, place.at, name,
                                            object, *found, arguments, written,
                                            place.closing));
}

/* [over.sub]/1: "a subscripting expression x[y] is interpreted as
   x.operator[](y) for a class object x of type T if T::operator[](T1)
   exists and if the operator is selected as the best match function by the
   overload resolution mechanism" */
Analysed<Expression> ExpressionRules::object_subscript(Location at,
                                                       Expression object,
                                                       Expression index)
{
    ScratchFrame<Expression> arguments(context.scratch);
    arguments.append(index);
    return object_subscript(at, object, arguments);
}

Analysed<Expression>
ExpressionRules::object_subscript(Location at, Expression object,
                                  const ScratchFrame<Expression> &arguments)
{
    Name name = Name::operator_of(PreprocessingOpOrPunc::LeftBracket);
    auto found = member_operators(at, name, object);
    if (!found)
        return found.failure();
    bool unknown = found->empty() && has_dependent_bases(object.type());
    if (found->empty() && !unknown)
        return context.ill_formed(
            at, "over.sub", "type '{}' does not provide a subscript operator",
            object.type());
    /* [temp.dep.expr]/3.1: of the current instantiation, several
       operators with a dependent parameter are chosen among by the
       instantiation, as a call's are; a dependent base's too
       ([temp.dep.type]/9) */
    if (unknown || waits_for_instantiation(*found, arguments)) {
        ScratchFrame<Expression> operands(context.scratch);
        operands.append(object);
        for (Expression argument : arguments)
            operands.append(argument);
        return made_dependent(at, DependentForm::Subscript, 0, operands.span(),
                              none_value);
    }
    ScratchFrame<SyntaxElement> written(context.scratch);
    return as_operator(member_function_call(SyntaxElement(), at, name, object,
                                            *found, arguments, written, at));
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
        if (Checked known = no_narrow_pointer(context, op, object); !known)
            return known.failure();
    }
    return object;
}

} // namespace cplusplus::sema2
