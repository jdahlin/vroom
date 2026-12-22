/*
 * closure-type.cpp: [temp.inst] a lambda-expression of a template in an
 * instantiation: a closure type of its own ([expr.prim.lambda.closure]/1),
 * its captures and its function call operator made from the pattern's.
 *
 * The operator of a lambda-expression that is not generic is instantiated
 * at once, where the enclosing function's local names are known; a generic
 * lambda's is a member function template, whose specializations read the
 * enclosing templates' arguments when a call makes them.
 */
#include "lambda.h"
#include "../../context/specializations.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"

namespace cplusplus::sema2
{

/* the type the entity `value` names is declared of, an enclosing closure
   type's member its own capture of it */
static Type captured_type(Expression value)
{
    if (value.kind() == ExpressionKind::Name)
        if (auto variable = value.named().as_variable())
            return variable->type();
    if (value.kind() == ExpressionKind::Member)
        return value.accessed_member().type();
    return value.type();
}

Analysed<Expression> LambdaRules::instantiated(Location at, Closure from,
                                               Substitution &substitution)
{
    Optional<LambdaBody &> outer = context.active_lambda();
    Class made_class =
        context.declare_closure(at, context.enclosing_function());
    Closure closure = *made_class.closure();
    context.closure_pattern(closure, from);
    if (from.has_lambda_capture())
        context.closure_written_captures(closure, from.capture_default());
    substitution.current_instantiation(from.type(), made_class);
    LambdaBody lambda{.closure = made_class,
                      .call = none_value,
                      .outer = outer,
                      .enclosing = context.enclosing_function(),
                      .introducer = at};
    for (Optional<CaptureIndex> c = from.first_capture(); c;
         c = from.next_capture(*c)) {
        Capture capture = from.capture(*c);
        Location where = Declaration(capture.member).where();
        auto value = substitution.expression(capture.initializer);
        if (!value)
            return value.failure();
        CaptureKind kind = capture.kind;
        if (kind.entity)
            kind.entity = substitution.declaration(*kind.entity);
        Analysed<Captured> held = Failed{Failure::Diagnosed};
        if (kind.declared) {
            Type declared = Type::placeholder();
            if (!kind.by_copy)
                declared = context.reference_to(declared, true);
            Name name = Declaration(capture.member).name();
            auto type = DeclarationRules(context).deduced_type(
                where, name, declared, *value);
            if (!type)
                return type.failure();
            held = initialized(where, type->completed, *value);
        } else if (kind.object && !kind.by_copy) {
            held = Captured{.type = value->type(), .value = *value};
        } else if (kind.object) {
            held = by_copy(where, value->type(), *value, false);
        } else if (kind.by_copy) {
            held = by_copy(where, captured_type(*value), *value, false);
        } else {
            held = by_reference(where, *value, false);
        }
        if (!held)
            return held.failure();
        auto member =
            add(where, Declaration(capture.member).name(), *held, kind, lambda);
        if (!member)
            return member.failure();
        substitution.rename(capture.member, *member);
    }
    Declaration pattern = *from.call_operator();
    TemplateRules templates(context);
    {
        EnteredScope members(context, made_class.members());
        if (Checked declared =
                templates.instantiate_member(substitution, made_class, pattern);
            !declared)
            return declared.failure();
    }
    Optional<Declaration> call;
    for (Declaration member : made_class.members())
        if (auto origin = member.instantiated_from();
            origin && *origin == pattern)
            call = member;
    if (!call)
        return context.not_yet(at, "temp.inst",
                               "this lambda-expression instantiated");
    context.closure_call_operator(closure, *call);
    if (auto function = call->as_function()) {
        Specializations published(context);
        published.instantiation(*function, Instantiation::Defining);
        if (Checked defined = templates.instantiate_body(
                substitution, *function, *pattern.as_function());
            !defined)
            return defined.failure();
        published.instantiation(*function, Instantiation::Defined);
    }
    context.define_class(made_class);
    ScratchFrame<Expression> values(context.scratch);
    for (Optional<CaptureIndex> c = closure.first_capture(); c;
         c = closure.next_capture(*c))
        values.append(closure.capture(*c).initializer);
    return made(at, closure, values);
}

Optional<LambdaRules::LambdaBody>
LambdaRules::instantiated_body(Function call, Optional<LambdaBody &> outer)
{
    auto c = call.member_of();
    if (!c || !c->is_closure())
        return none_value;
    Closure closure = *c->closure();
    /* (a generic lambda's, of a call anywhere: all it captures was
       captured where the lambda-expression is) */
    bool late = Type::of_class(closure.type()).is_complete();
    if (late)
        outer = none_value;
    Optional<Function> enclosing;
    for (Optional<Closure> at = closure; at;) {
        auto within = at->context();
        at = none_value;
        enclosing = none_value;
        if (within)
            enclosing = within->as_function();
        if (!late || !enclosing)
            break;
        if (auto of = enclosing->member_of(); of && of->is_closure())
            at = of->closure();
    }
    return LambdaBody{.closure = closure.type(),
                      .call = call,
                      .outer = outer,
                      .enclosing = enclosing,
                      .introducer = Declaration(closure.type()).where(),
                      .capture_default = closure.capture_default()};
}

bool TemplateRules::enclose(Closure closure, Substitution &substitution)
{
    auto pattern = closure.pattern();
    if (!pattern)
        return false;
    substitution.current_instantiation(pattern->type(), closure.type());
    /* (a capture made in the instantiation alone is after the others) */
    Optional<CaptureIndex> made = closure.first_capture();
    for (Optional<CaptureIndex> c = pattern->first_capture(); c && made;
         c = pattern->next_capture(*c)) {
        substitution.rename(pattern->capture(*c).member,
                            closure.capture(*made).member);
        made = closure.next_capture(*made);
    }
    auto context_ = closure.context();
    if (!context_)
        return true;
    Optional<Class> within;
    if (auto function = context_->as_function()) {
        within = function->member_of();
        if (auto specialization = function->specialization())
            substitution.enclosing(specialization->of().depth(),
                                   *specialization);
    } else if (auto owner = context_->scope().owner()) {
        within = owner->as_class();
    }
    if (within && within->is_closure()) {
        (void)enclose(*within->closure(), substitution);
    } else if (within) {
        if (auto of_class = within->specialization()) {
            substitution.enclosing(of_class->of().depth(), *of_class);
            substitution.current_instantiation(
                *of_class->of().pattern()->as_class(), *within);
        }
    }
    return true;
}

} // namespace cplusplus::sema2
