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
#include "../class/class-completion.h"
#include "lambda.h"
#include "../../context/expression-nodes.h"
#include "../../context/specializations.h"
#include "../class/special-members.h"
#include "../initialization/initialization.h"
#include "../template/templates.h"
#include "../declaration/placeholder-deduction.h"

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

/* the capture `capture` of the pattern, with `value` its entity here */
Analysed<DataMember>
LambdaRules::instantiated_capture(const Capture &capture, Expression value,
                                  const LambdaBody &lambda,
                                  Substitution &substitution)
{
    Location where = Declaration(capture.member).where();
    CaptureKind kind = capture.kind;
    if (kind.entity)
        kind.entity = substitution.declaration(*kind.entity);
    Analysed<Captured> held = Failed{Failure::Diagnosed};
    if (kind.declared) {
        Type declared = Type::placeholder();
        if (!kind.by_copy)
            declared = context.reference_to(declared, true);
        Name name = Declaration(capture.member).name();
        auto type = PlaceholderRules(context).deduced_type(where, name,
                                                           declared, value);
        if (!type)
            return type.failure();
        /* (of a pattern still, converted where it is known, as init_capture's
           in a template) */
        if (type->completed.is_dependent() || value.is_value_dependent())
            held = Captured{.type = type->completed, .value = value};
        else
            held = initialized(where, type->completed, value, kind.directly);
    } else if (kind.object && !kind.by_copy) {
        held = Captured{.type = value.type(), .value = value};
    } else if (kind.object) {
        held = by_copy(where, value.type(), value, false);
    } else if (kind.by_copy) {
        held = by_copy(where, captured_type(value), value, false);
    } else {
        held = by_reference(where, value, false);
    }
    if (!held)
        return held.failure();
    return add(where, Declaration(capture.member).name(), *held, kind, lambda);
}

/* [expr.prim.lambda.closure]/2: "The closure type is declared in the smallest
   block scope, class scope, or namespace scope that contains the corresponding
   lambda-expression".  One in the parameters or the return type of another,
   whose call operator is being instantiated in its closure type, is of the
   scope and the function that one is of */
static Class declare_instance(Context &context, Location at)
{
    Scope around = context.scope();
    Optional<Function> function = context.closure_function();
    for (;;) {
        auto owner = around.outside_template_parameters().owner();
        if (!owner)
            break;
        auto type = owner->as_class();
        if (!type || !type->is_closure())
            break;
        around = Declaration(*type).scope();
        function = none_value;
        if (auto within = type->closure()->context())
            function = within->as_function();
    }
    EnteredScope entered(context, around);
    return context.declare_closure(at, function);
}

Analysed<Expression> LambdaRules::instantiated(Location at, Closure from,
                                               Substitution &substitution)
{
    Optional<LambdaBody &> outer = context.active_lambda();
    Class made_class = declare_instance(context, at);
    Closure closure = *made_class.closure();
    ClosureIndex inner = context.next_closure();
    context.closure_pattern(closure, from, substitution.at_element());
    if (from.has_lambda_capture())
        context.closure_written_captures(closure, from.capture_default());
    if (from.is_written_constexpr())
        context.closure_written_constexpr(closure);
    substitution.instantiates_closure(closure);
    substitution.current_instantiation(from.type(), made_class);
    LambdaBody lambda{.closure = made_class,
                      .call = none_value,
                      .outer = outer,
                      .enclosing = context.enclosing_function(),
                      .introducer = at,
                      .capture_default = from.capture_default()};
    for (Optional<CaptureIndex> c = from.first_capture(); c;
         c = from.next_capture(*c)) {
        Capture capture = from.capture(*c);
        /* [expr.prim.lambda.capture]/17: a capture for each element */
        Optional<uint32_t> count;
        if (capture.kind.expansion) {
            auto elements = substitution.elements_of(capture.initializer);
            if (!elements)
                return elements.failure();
            count = *elements;
        }
        capture.kind.from = *c;
        if (!count) {
            /* (of the element an expansion around the lambda-expression is
               at, or of a pack still) */
            if (!capture.kind.expansion)
                capture.kind.pack = false;
            Analysed<Expression> value = Failed{Failure::Diagnosed};
            if (capture.kind.declared && !capture.kind.expansion)
                value = substitution.deducing(
                    capture.initializer, Declaration(capture.member).where(),
                    Declaration(capture.member).name(), true);
            else
                value = substitution.expression(capture.initializer);
            if (!value)
                return value.failure();
            auto member =
                instantiated_capture(capture, *value, lambda, substitution);
            if (!member)
                return member.failure();
            substitution.rename(capture.member, *member);
            continue;
        }
        capture.kind.pack = false;
        capture.kind.expansion = false;
        ScratchFrame<Declaration> members(context.scratch);
        for (uint32_t i = 0; i < *count; i++) {
            auto value = substitution.element_of(capture.initializer, i);
            if (!value)
                return value.failure();
            auto member =
                instantiated_capture(capture, *value, lambda, substitution);
            if (!member)
                return member.failure();
            members.append(*member);
        }
        substitution.rename_pack(capture.member);
        for (Declaration member : members)
            substitution.pack_element(member);
    }
    context.closures_before(inner, closure);
    Declaration pattern = *from.call_operator();
    TemplateRules templates(context);
    auto generic = pattern.as_template();
    OwnedArray<TemplateParameter> moved;
    Substitution::EnclosingLevels levels(substitution);
    substitution.levels_around =
        std::max(substitution.levels_around, context.scope().template_levels());
    uint32_t left = substitution.levels_left(from.pattern_levels());
    context.closure_pattern_levels(closure, left);
    bool dependent = left != 0 || substitution.gives_dependent();
    if (dependent) {
        if (generic)
            if (Checked own = substitution.move_parameters(*generic, moved);
                !own)
                return own.failure();
    }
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
    if (generic)
        if (Checked checked = instantiated_captures(
                from, lambda, *call->as_template()->pattern()->as_function(),
                substitution, dependent);
            !checked)
            return checked.failure();
    if (auto function = call->as_function()) {
        Specializations published(context);
        published.instantiation(*function, Instantiation::Defining);
        /* [temp.deduct]/9: "A lambda-expression appearing in a function type
           or a template parameter is not considered part of the immediate
           context" */
        Diagnostics::Reported reported(context);
        if (Checked defined = templates.instantiate_body(
                substitution, *function, *pattern.as_function());
            !defined)
            return defined.failure();
        published.instantiation(*function, Instantiation::Defined);
    }
    /* ([temp.alias]/2: with arguments that are another template's
       parameters, a pattern itself: a generic one's body is made too, what
       is instantiated from it knows these arguments alone) */
    if (dependent) {
        Diagnostics::Reported reported(context);
        Optional<Function> made = call->as_function();
        Optional<Function> written = pattern.as_function();
        if (generic) {
            Template own = *call->as_template();
            if (Checked kept = substitution.own_pattern(own, *generic, moved);
                !kept)
                return kept.failure();
            made = own.pattern()->as_function();
            written = generic->pattern()->as_function();
            if (Checked defined =
                    templates.instantiate_body(substitution, *made, *written);
                !defined)
                return defined.failure();
        }
        if (made->parameters().exception_state() ==
            ExceptionState::Uninstantiated)
            if (Checked kept = templates.instantiate_exception(substitution,
                                                               *made, *written);
                !kept)
                return kept.failure();
        if (Checked kept = substitution.own_defaults(*made, *written); !kept)
            return kept.failure();
        return new (context) LambdaNode(at, made_class);
    }
    /* (a generic one's operator() is a pattern still: its exception
       specification is part of the conversion function template's name) */
    if (generic) {
        Function made = *call->as_template()->pattern()->as_function();
        Diagnostics::Reported reported(context);
        if (made.parameters().exception_state() ==
            ExceptionState::Uninstantiated)
            if (Checked kept = templates.instantiate_exception(
                    substitution, made, *generic->pattern()->as_function());
                !kept)
                return kept.failure();
    }
    ClassCompletion(context).complete(made_class);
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
    Optional<Class> initializer_class;
    Closure outermost = closure;
    for (Optional<Closure> at = closure; at;) {
        outermost = *at;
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
    /* (a default member initializer's, which it is of once that is
       analysed) */
    if (late && !enclosing)
        initializer_class = outermost.initializer_class();
    return LambdaBody{.closure = closure.type(),
                      .call = call,
                      .outer = outer,
                      .enclosing = enclosing,
                      .introducer = Declaration(closure.type()).where(),
                      .capture_default = closure.capture_default(),
                      .constexpr_ = closure.is_written_constexpr(),
                      .initializer_class = initializer_class};
}

Checked Substitution::move_parameters(Template generic,
                                      OwnedArray<TemplateParameter> &moved)
{
    uint16_t own = std::max(levels_around, generic.depth());
    Specializations made(context);
    ScratchFrame<TemplateArgument> names(context.scratch);
    for (TemplateParameter parameter : generic.parameters()) {
        if (parameter.template_ && own != generic.depth())
            return context.not_yet(parameter.where, "temp.alias",
                                   "a template template-parameter of a "
                                   "generic lambda in an alias template "
                                   "named in a member template");
        parameter.position.depth = own;
        if (parameter.kind == TemplateParameterKind::NonType) {
            auto type_ = type(context.bound_type(parameter.type));
            if (!type_)
                return type_.failure();
            if (*type_)
                parameter.type = (*type_)->stored();
        }
        if (Checked own_head = instantiate_head(parameter); !own_head)
            return own_head;
        moved.append(parameter);
        names.append(made.naming(parameter));
    }
    if (own != generic.depth())
        enclosing(generic.depth(), context.elements(made.pack(names.span())));
    levels_around = static_cast<uint16_t>(own + 1);
    return done;
}

Checked Substitution::own_pattern(Template made, Template generic,
                                  const OwnedArray<TemplateParameter> &moved)
{
    Restore<bool> kept(keep_concepts, true);
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    uint32_t i = 0;
    for (TemplateParameter parameter : made.parameters()) {
        parameter.position = moved[i].position;
        parameter.type = moved[i].type;
        parameter.template_ = moved[i].template_;
        parameter.expanded = moved[i++].expanded;
        for (Optional<ExpressionIndex> *written :
             {&parameter.type_constraint, &parameter.default_value})
            if (*written) {
                auto value = expression(context.expression(**written));
                if (!value)
                    return value.failure();
                *written = value->index();
            }
        parameters.append(parameter);
    }
    context.replace_template_parameters(made, parameters);
    TemplateConstraints constraints =
        generic.constraints_written().constraints();
    for (Optional<Expression> *written :
         {&constraints.joined, &constraints.requires_clause,
          &constraints.trailing})
        if (*written) {
            auto value = expression(**written);
            if (!value)
                return value.failure();
            *written = *value;
        }
    made.constrain(context, constraints);
    context.instantiated_from_none(made);
    return done;
}

static uint32_t levels_named(const Context &context, TemplateArgument argument,
                             uint32_t all);

/* the levels of template parameters that `type` names, a bit each (`all`: of
   a type not looked into) */
static uint32_t levels_named(const Context &context, Type type, uint32_t all)
{
    if (!type.is_dependent())
        return 0;
    if (auto pointer = type.as_pointer())
        return levels_named(context, pointer->pointee(), all);
    if (auto reference = type.as_reference())
        return levels_named(context, reference->referred(), all);
    if (auto array = type.as_array(); array && !array->has_dependent_bound())
        return levels_named(context, array->element(), all);
    if (type.as_array())
        return all;
    Type unqualified = type.unqualified();
    if (auto position = unqualified.as_template_parameter();
        position && position->depth < 32)
        return uint32_t{1} << position->depth;
    if (auto written = unqualified.as_dependent_specialization()) {
        uint32_t named = 0;
        for (TemplateArgument argument :
             context.specialization(*written).arguments())
            named |= levels_named(context, argument, all);
        return named;
    }
    return all;
}

static uint32_t levels_named(const Context &context, TemplateArgument argument,
                             uint32_t all)
{
    if (!context.is_dependent(argument))
        return 0;
    if (argument.kind != TemplateArgumentKind::Type)
        return all;
    return levels_named(context, context.bound_type(argument.type), all);
}

uint32_t Substitution::levels_left(uint32_t pattern_levels) const
{
    uint32_t left = pattern_levels;
    /* (a default template argument's: with none before it) */
    if (depth < 32)
        left &= ~(uint32_t{1} << depth);
    for (const Level &level : outers)
        if (level.depth < 32)
            left &= ~(uint32_t{1} << level.depth);
    uint32_t around = Closure::first_levels(levels_around);
    for (uint32_t i = 0; i < arguments.size(); i++)
        left |= levels_named(context, arguments[i], around);
    for (const Level &level : outers)
        for (TemplateArgument argument : level.arguments.arguments())
            left |= levels_named(context, argument, around);
    return left;
}

Checked Substitution::own_defaults(Function made, Function pattern)
{
    uint32_t i = 0;
    for (Parameter parameter : made.parameters()) {
        uint32_t at = i++;
        for (Parameter written : pattern.parameters()) {
            if (!written.default_argument ||
                !(written.where == parameter.where))
                continue;
            auto value = initializer(*written.default_argument);
            if (!value)
                return value.failure();
            context.set_default_argument(made, at, *value);
        }
    }
    context.instantiated_from_none(made);
    return done;
}

bool Substitution::gives_dependent() const
{
    for (uint32_t i = 0; i < arguments.size(); i++)
        if (context.is_dependent(arguments[i]))
            return true;
    for (const Level &level : outers)
        for (TemplateArgument argument : level.arguments.arguments())
            if (context.is_dependent(argument))
                return true;
    return false;
}

/* [expr.prim.lambda.closure]/1: the "unique" type of the lambda-expression
   whose closure type in the template is `pattern`, made already: a
   typedef-name's, named again in this instance or in a member of its class */
Optional<Class> Substitution::closure_of(Closure pattern) const
{
    for (const Instance &current : instances) {
        if (current.pattern == pattern.type()) {
            if (current.instance.closure()->element() == element)
                return current.instance;
        } else if (Declaration(pattern.type()).scope() ==
                   current.pattern.members()) {
            if (auto made = context.closure_in(current.instance, pattern))
                return made;
        }
    }
    return none_value;
}

/* [temp.inst]: `closure` is made in this substitution: it keeps the arguments
   that the function it is written in, and that one's class, do not say */
void Substitution::instantiates_closure(Closure closure)
{
    if (auto in = closure.context())
        if (auto function = in->as_function()) {
            auto made = function->specialization();
            if (!arguments.size() || (made && made->of().depth() == depth))
                return;
        }
    for (size_t i = outers.size(); i > 0; i--)
        context.closure_level(closure, outers[i - 1].depth,
                              outers[i - 1].arguments.index());
    if (!arguments.size())
        return;
    ScratchFrame<TemplateArgument> given(context.scratch);
    for (uint32_t i = 0; i < arguments.size(); i++)
        given.append(arguments[i]);
    context.closure_level(closure, depth,
                          Specializations(context).pack(given.span()).pack());
}

/* the class whose member declaration `closure` is written in */
static Optional<Class> class_around(Closure closure)
{
    for (Optional<Scope> s = Declaration(closure.type()).scope(); s;
         s = s->enclosing())
        if (auto owner = s->owner(); owner && owner->as_class())
            return owner->as_class();
    return none_value;
}

bool TemplateRules::enclose(Closure closure, Substitution &substitution)
{
    auto pattern = closure.pattern();
    if (!pattern)
        return false;
    substitution.current_instantiation(pattern->type(), closure.type());
    /* (the innermost's expansion is the one its packs are in) */
    if (!substitution.element)
        substitution.element = closure.element();
    Optional<ClosureLevelIndex> level = closure.first_level();
    for (; level; level = closure.next_level(*level))
        substitution.enclosing(closure.depth(*level),
                               closure.arguments(*level));
    /* (a capture made in the instantiation alone is after the others) */
    Optional<CaptureIndex> made = closure.first_capture();
    for (Optional<CaptureIndex> c = pattern->first_capture(); c;
         c = pattern->next_capture(*c)) {
        Capture from = pattern->capture(*c);
        /* (one for each element, in order) */
        bool pack = from.kind.expansion;
        if (made && closure.capture(*made).kind.expansion)
            pack = false;
        if (pack)
            substitution.rename_pack(from.member);
        while (made) {
            Capture to = closure.capture(*made);
            if (!to.kind.from || *to.kind.from != *c)
                break;
            if (pack)
                substitution.pack_element(to.member);
            else
                substitution.rename(from.member, to.member);
            made = closure.next_capture(*made);
        }
    }
    auto context_ = closure.context();
    Optional<Class> within;
    if (!context_) {
        /* (an alias's outside the class is given all it names) */
        if (!closure.first_level() || class_around(*pattern))
            within = class_around(closure);
    } else if (auto function = context_->as_function()) {
        within = function->class_of_instance();
        if (auto specialization = function->specialization()) {
            substitution.enclosing(specialization->of().depth(),
                                   *specialization);
            /* (a friend template's: with its class's arguments) */
            if (!within)
                (void)enclose(specialization->of(), substitution);
        }
    } else if (auto owner = context_->scope().owner()) {
        within = owner->as_class();
    }
    if (within)
        (void)enclose(*within, substitution);
    return true;
}

} // namespace cplusplus::sema2
