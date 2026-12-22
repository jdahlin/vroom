/*
 * instantiation.cpp: [temp.inst] the definitions of specializations,
 * instantiated from their patterns.
 *
 * Order (sema1's, sema/instantiation.cpp): a function template
 * specialization's declaration is made where deduction names it, its
 * definition where overload resolution chooses it ([temp.inst]/4:
 * "implicitly instantiated when the specialization is referenced in a
 * context that requires a function definition to exist"), once.  A class
 * template specialization is instantiated where it is named (clang waits
 * until it must be complete, [temp.inst]/2), its members declared then
 * ([temp.inst]/3), a member function's body when it is chosen; its
 * destructor's at once (lowering calls it where nothing chooses it).  An
 * instantiation is analysed in the template's own scope, not the
 * user's.
 */
#include "../class/defaulted-comparison.h"
#include "../class/access.h"
#include "../declaration/attributes.h"
#include "../declaration/declarations.h"
#include "port/stack-guard.h"
#include "templates.h"
#include "../../context/specializations.h"
#include "../../context/expression-nodes.h"
#include "../class/special-members.h"
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"

#include <algorithm>

namespace cplusplus::sema2
{

/* [temp.inst]/16: "There is an implementation-defined quantity that
   specifies the limit on the total depth of recursive instantiations";
   sema1's and clang's 1024 */
static constexpr uint32_t instantiation_limit = 1024;

Checked TemplateRules::exception_needed(Function used)
{
    auto at = used.declared_parameters().exception;
    if (!at ||
        used.parameters().exception_state() != ExceptionState::Uninstantiated)
        return done;
    context.set_exception_specification(*at,
                                        {.state = ExceptionState::Finding});
    Checked made = instantiate_definition(used, Needed::ExceptionSpecification);
    if (!made)
        context.set_exception_specification(
            *at, {.state = failed_exception(made.failure())});
    return made;
}

Checked TemplateRules::define(Function used)
{
    if (Checked known = exception_needed(used); !known)
        return known;
    if (used.body())
        return done;
    if (!used.specialization() && !used.instantiated_from())
        return done;
    Instantiation before = used.instantiation();
    if (before != Instantiation::NotBegun && before != Instantiation::Awaited)
        return instantiation_state(before);
    /* [temp.expl.spec]/1: an explicit specialization's definition is its
       own, never the template's */
    if (used.explicitly() == Explicitly::Specialized)
        return done;
    /* [temp.explicit]/11: after an explicit instantiation declaration a
       use instantiates nothing, the definition is another unit's; [impl.
       clang]: a constexpr function's still is, for constant evaluation;
       and one's whose return type is deduced from it */
    if (used.explicitly() == Explicitly::InstantiatedElsewhere &&
        used.constexpr_kind() == ConstexprKind::None &&
        !used.has_undeduced_return())
        return done;
    Specializations published(context);
    published.instantiation(used, Instantiation::Defining);
    /* (its body is evaluated whatever the use that needs it is part of) */
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    Restore<bool> condition(context.constant_condition, false);
    Checked made = instantiate_definition(used, Needed::Definition);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    /* [temp.point]/7: its template may be defined later */
    if (made && !used.body() && !used.is_deleted()) {
        state = Instantiation::Awaited;
        if (before == Instantiation::NotBegun)
            context.awaited.append(used);
    }
    published.instantiation(used, state);
    return made;
}

Checked TemplateRules::instantiation_state(Instantiation state) const
{
    /* (failed before, and reported then) */
    if (state == Instantiation::Diagnosed)
        return Failed{Failure::Diagnosed};
    if (state == Instantiation::Unsupported)
        return Failed{Failure::Unsupported};
    /* (a recursive use while it is made: it is the one being made) */
    return done;
}

void TemplateRules::define_awaited()
{
    /* (one instantiated may use another: the list grows as it is walked) */
    uint32_t next = 0;
    while (next < context.awaited.size()) {
        Declaration used = context.awaited[next++];
        if (auto function = used.as_function())
            (void)define(*function);
        else if (auto variable = used.as_variable())
            (void)define(*variable);
    }
}

Analysed<Expression>
TemplateRules::function_default_argument(Function used, Expression pattern)
{
    if (Optional<Specialization> specialization = used.specialization()) {
        Template of = specialization->of();
        Substitution substitution(context, used.where(), of.depth(),
                                  *specialization);
        (void)enclose(of, substitution);
        return substitution.expression(pattern);
    }
    Optional<Class> made = used.friend_of_instance();
    if (!made)
        made = used.member_of();
    if (!used.instantiated_from() || !made || !made->specialization())
        return pattern;
    Specialization of_class = *made->specialization();
    Template of = of_class.of();
    Substitution substitution(context, used.where(), of.depth(), of_class);
    (void)enclose(of, substitution);
    substitution.current_instantiation(*of.pattern()->as_class(), *made);
    return substitution.expression(pattern);
}

/* [temp.inst]/4: `used`'s definition, from its template's or its class
   template's member's */
static CheckedSpan<const TemplateArgument>
arguments_of(const OwnedArray<TemplateArgument> &a)
{
    return {a.data(), a.size()};
}

Checked TemplateRules::instantiate_definition(Function used, Needed needed)
{
    ImmediateAccess immediate(context);
    Optional<Specialization> specialization = used.specialization();
    Optional<Declaration> member = used.instantiated_from();
    if (specialization) {
        Template of = specialization->of();
        /* (a template known by a friend declaration only) */
        if (!of.pattern())
            return done;
        Function pattern = *of.pattern()->as_function();
        if (needed == Needed::Definition)
            if (Checked allowed =
                    AccessRules(context).check_specialization(used, pattern);
                !allowed)
                return allowed;
        Substitution substitution(context, pattern.where(), of.depth(),
                                  *specialization);
        /* [temp.mem]/1: of a class template specialization's member
           template, the body is the class template's member template's,
           with the class's arguments too */
        if (enclose(of, substitution)) {
            /* (a friend template of a class template: its own pattern) */
            if (auto member_pattern = pattern.instantiated_from())
                pattern = *member_pattern->as_function();
        }
        return instantiate_needed(substitution, used, pattern, needed);
    }
    /* [temp.inst]/4: a member function of a class template
       specialization, from the template's member */
    /* (a friend definition's: with the class that befriends it) */
    Optional<Class> in = used.friend_of_instance();
    if (!in)
        in = used.member_of();
    if (!in)
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    Class made = *in;
    if (!member || !made.specialization())
        return context.not_yet(used.where(), "temp.inst",
                               "a member of a member class of a class "
                               "template");
    OwnedArray<TemplateArgument> arguments;
    auto with = instantiated_with(made, arguments);
    if (!with)
        return with.failure();
    Template from = *with;
    /* (a template known by a friend declaration only) */
    if (!from.pattern() || !from.pattern()->as_class() ||
        !member->as_function())
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    Substitution substitution(context, used.where(), from.depth(),
                              arguments_of(arguments));
    (void)enclose(made.specialization()->of(), substitution);
    substitution.current_instantiation(*from.pattern()->as_class(), made);
    return instantiate_needed(substitution, used, *member->as_function(),
                              needed);
}

Analysed<Template>
TemplateRules::instantiated_with(Class made,
                                 OwnedArray<TemplateArgument> &arguments)
{
    Specialization of_class = *made.specialization();
    Template of = of_class.of();
    for (uint32_t i = 0; i < of_class.argument_count(); i++)
        arguments.append(of_class.argument(i));
    OwnedArray<TemplateArgument> deduced;
    auto partial =
        instantiated_from(of, made, arguments_of(arguments), deduced);
    if (!partial)
        return partial.failure();
    if (!*partial)
        return of;
    arguments.clear();
    for (TemplateArgument argument : deduced)
        arguments.append(argument);
    return **partial;
}

Checked TemplateRules::define(Variable used)
{
    Optional<Declaration> from = used.instantiated_from();
    if (!from || used.is_defined() ||
        used.explicitly() == Explicitly::Specialized ||
        used.explicitly() == Explicitly::InstantiatedElsewhere)
        return done;
    Instantiation before = used.instantiation();
    if (before != Instantiation::NotBegun && before != Instantiation::Awaited)
        return instantiation_state(before);
    Specializations published(context);
    Variable pattern = *from->as_variable();
    /* [temp.point]/7: it may be defined later */
    if (!pattern.is_defined()) {
        if (before == Instantiation::NotBegun)
            context.awaited.append(used);
        published.instantiation(used, Instantiation::Awaited);
        return done;
    }
    published.instantiation(used, Instantiation::Defining);
    Checked made = instantiate_definition(used, pattern);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    published.instantiation(used, state);
    return made;
}

Checked TemplateRules::instantiate_definition(Variable used, Variable pattern)
{
    ImmediateAccess immediate(context);
    Location at = pattern.where();
    Optional<Declaration> owner = used.scope().owner();
    Optional<Class> in;
    if (owner)
        in = owner->as_class();
    if (!in || !in->specialization())
        return context.not_yet(at, "temp.inst",
                               "a member of a member class of a class "
                               "template");
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(at, "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    OwnedArray<TemplateArgument> arguments;
    auto from = instantiated_with(*in, arguments);
    if (!from)
        return from.failure();
    Substitution substitution(context, at, from->depth(),
                              arguments_of(arguments));
    (void)enclose(in->specialization()->of(), substitution);
    substitution.current_instantiation(*from->pattern()->as_class(), *in);
    /* (its bound may be the definition's alone, [dcl.array]/3) */
    auto type_substituted = substitution.type(pattern.type());
    if (!type_substituted)
        return type_substituted.failure();
    if (!*type_substituted)
        return context.ill_formed(at, "temp.inst",
                                  "a static data member's type invalid "
                                  "with the template's arguments");
    Type type = **type_substituted;
    if (Checked made = complete(type); !made)
        return made.failure();
    Optional<Expression> initializer = pattern.initializer();
    if (!type.is_complete() && !(initializer && type.as_array()))
        return context.ill_formed(at, "basic.def",
                                  "variable has incomplete type '{}'", type);
    context.complete_variable_type(used, type);
    context.define_variable(used, pattern.definition_where(), false);
    /* (one initialized in its class has its value from there) */
    if (used.initializer())
        return done;
    EnteredScope members(context, in->members());
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (!initializer) {
        Optional<Class> c = type.as_class();
        if (!c)
            return done;
        auto made = initialization.default_initialize(SyntaxElement(), at, *c);
        if (!made)
            return made.failure();
        if (*made)
            context.initialize_variable(used, **made);
        return done;
    }
    auto value = substitution.expression(*initializer);
    if (!value)
        return value.failure();
    Expression initial = *value;
    /* [dcl.array]/7, [dcl.init.aggr]/9: an array of unknown bound has the
       bound its initializer gives it */
    if (auto array = type.as_array();
        array && !array->has_bound() && initial.type().as_array()) {
        type = context.qualified(initial.type(), type.qualifiers());
        context.complete_variable_type(used, type);
    }
    if (!(initial.type() == type)) {
        auto converted = initialization.copy_initialize(type, initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    context.initialize_variable(used, initial);
    return done;
}

Checked TemplateRules::function_named(Function named)
{
    if (context.unevaluated && named.constexpr_kind() == ConstexprKind::None &&
        !named.has_undeduced_return())
        return done;
    return define(named);
}

Checked TemplateRules::variable_named(Variable named)
{
    if (!named.instantiated_from() || named.is_defined())
        return done;
    if (context.unevaluated && named.type().is_complete())
        return done;
    return define(named);
}

Checked TemplateRules::instantiate_needed(Substitution &substitution,
                                          Function used, Function pattern,
                                          Needed needed)
{
    if (needed == Needed::Definition)
        return instantiate_body(substitution, used, pattern);
    return instantiate_exception(substitution, used, pattern);
}

/* the variables of the parameters of a pattern, in `pattern`, are now those
   of the current scope: the named ones, in order, in both */
void TemplateRules::bind_parameters(Substitution &substitution, Scope pattern)
{
    auto instance_parameters = context.scope().begin();
    for (Declaration parameter : pattern) {
        if (!parameter.as_variable())
            continue;
        while (!(*instance_parameters).as_variable())
            ++instance_parameters;
        substitution.rename(parameter, *instance_parameters);
        ++instance_parameters;
    }
}

Checked TemplateRules::instantiate_exception(Substitution &substitution,
                                             Function used, Function pattern)
{
    ExceptionSpecificationIndex at = *used.declared_parameters().exception;
    ParameterList written = pattern.parameters();
    ExceptionSpecification made;
    switch (written.exception_state()) {
    case ExceptionState::Known:
        made = {.state = ExceptionState::Known,
                .non_throwing = written.non_throwing()};
        break;
    /* (the class of the pattern is being defined: still not there) */
    case ExceptionState::Unparsed:
    case ExceptionState::Uninstantiated:
        made = {.state = ExceptionState::Uninstantiated};
        break;
    case ExceptionState::Finding:
    case ExceptionState::Diagnosed:
    case ExceptionState::Unsupported:
        return ExpressionRules(context).exception_unknown(used.where(),
                                                          pattern);
    case ExceptionState::Dependent: {
        if (context.instantiation_depth >= instantiation_limit)
            return context.ill_formed(pattern.where(), "temp.inst",
                                      "recursive template instantiation "
                                      "exceeded maximum depth of 1024");
        Restore<uint32_t> deeper(context.instantiation_depth,
                                 context.instantiation_depth + 1);
        Restore<uint32_t> evaluated(context.unevaluated, 0);
        EnteredScope template_scope(context, pattern.scope());
        FunctionScope scope(context, used.return_type(), used.parameters(),
                            used, written);
        bind_parameters(substitution, *written.declarator_scope());
        Expression argument = written.dependent_exception();
        auto value = substitution.expression(argument);
        if (!value)
            return value.failure();
        auto found = ExpressionRules(context).exception_specification(
            argument.where(), *value);
        if (!found)
            return found.failure();
        made = *found;
        break;
    }
    }
    context.set_exception_specification(at, made);
    return done;
}

Checked TemplateRules::instantiate_body(Substitution &substitution,
                                        Function used, Function pattern)
{
    Optional<Statement> body = pattern.body();
    /* (a template defined after its use: not yet, [temp.point]/7 would
       define it at the end of the translation unit) */
    if (!body)
        return done;
    if (port::stack_guard_low())
        return context.not_yet(pattern.where(), "temp.inst",
                               "an instantiation nested deeper than the "
                               "stack allows");
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    /* [temp.res]/1: the definition's names were bound where it is; the
       instantiation is in the template's scope, the parameters of the
       specialization in its function parameter scope */
    EnteredScope template_scope(context, pattern.scope());
    /* (named as the definition names them: [temp.over.link]/5, an
       earlier declaration's names do not matter) */
    FunctionScope scope(context, used.return_type(), used.parameters(), used,
                        pattern.definition_parameters());
    Scope parameter_scope = context.scope();
    bind_parameters(substitution, *pattern.parameter_scope());
    /* [class.base.init]: a constructor's mem-initializers, each
       substituted, of the specialization's bases and members */
    if (used.is_constructor()) {
        ScratchFrame<Declaration> initialized(context.scratch);
        for (MemberInitializer initializer : pattern.initializers()) {
            Declaration target = initializer.target;
            Optional<Type> base = target.as_type_alias();
            if (auto c = target.as_class())
                base = Type::of_class(*c);
            if (base) {
                auto made_substituted = substitution.type(*base);
                if (!made_substituted)
                    return made_substituted.failure();
                Optional<Type> made = *made_substituted;
                if (!made || !made->as_class())
                    return context.not_yet(pattern.where(), "temp.inst",
                                           "a dependent base initialized");
                initialized.append(*made->as_class());
                continue;
            }
            initialized.append(*substitution.declaration(target));
        }
        ScratchFrame<Expression> values(context.scratch);
        for (MemberInitializer initializer : pattern.initializers()) {
            auto value = substitution.expression(initializer.initializer);
            if (!value)
                return value.failure();
            values.append(*value);
        }
        if (!initialized.empty())
            used.set_member_initializers(context, initialized.span(),
                                         values.span());
        /* /9: the other subobjects, default-initialized (a delegating
           constructor's by its target) */
        Class of = *used.object_class();
        bool delegates =
            initialized.size() == 1 && initialized[0] == Declaration(of);
        SpecialMemberRules special(context);
        Optional<UninitializedSubobject> missing;
        if (!delegates)
            missing =
                special.uninitialized_subobject(of, initialized.span(), false);
        if (missing)
            return special.must_initialize(used, of, *missing);
        if (!delegates)
            special.use_default_constructors(of, initialized.span());
    }
    auto made = substitution.statement(*body);
    if (!made)
        return made.failure();
    /* (its parameters as the definition names them, the variables of
       `parameter_scope`, which lowering reads by name) */
    FunctionParameters declared = used.declared_parameters();
    FunctionParameters named = context.parameters_start();
    named.qualify_as(declared);
    auto name = pattern.definition_parameters().begin();
    for (Parameter parameter : used.parameters()) {
        Parameter written = *name;
        ++name;
        context.add_parameter(named, {.type = parameter.type,
                                      .where = written.where,
                                      .name = written.name});
    }
    used.define(context, *made, named, parameter_scope);
    return DeclarationRules(context).finish_return_deduction(used);
}

bool TemplateRules::enclose(Template of, Substitution &substitution)
{
    Optional<Declaration> owner = of.scope().owner();
    if (!owner || !owner->as_class())
        return false;
    Class made = *owner->as_class();
    Optional<Specialization> of_class = made.specialization();
    /* ([temp.expl.spec]/5: an explicit specialization's member templates
       have their own head alone) */
    if (!of_class || made.explicitly() == Explicitly::Specialized)
        return false;
    Template class_template = of_class->of();
    /* (a class template defined by its partial specializations alone) */
    if (!class_template.pattern()) {
        context.not_yet(of.where(), "temp.class.spec.mfunc",
                        "a member template of a partial specialization");
        return false;
    }
    substitution.enclosing(class_template.depth(), *of_class);
    substitution.current_instantiation(*class_template.pattern()->as_class(),
                                       made);
    return true;
}

Analysed<Optional<TemplateArgument>>
TemplateRules::default_argument(Template of, uint32_t i,
                                CheckedSpan<const TemplateArgument> earlier)
{
    TemplateParameter parameter = of.parameter(i);
    if (!parameter.default_argument)
        return Optional<TemplateArgument>();
    Substitution substitution(context, of.where(), of.depth(), earlier);
    (void)enclose(of, substitution);
    if (parameter.kind == TemplateParameterKind::Type) {
        auto type_substituted =
            substitution.type(context.bound_type(parameter.default_type));
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type && deducing)
            return Optional<TemplateArgument>();
        if (!type)
            return context.ill_formed(*parameter.default_argument, "temp.arg",
                                      "a default template argument invalid "
                                      "with the template's arguments");
        return Optional<TemplateArgument>(TemplateArgument::of_type(*type));
    }
    if (parameter.kind != TemplateParameterKind::NonType ||
        !parameter.default_value)
        return context.not_yet(*parameter.default_argument, "temp.arg",
                               "this default template-argument");
    auto type_substituted =
        substitution.type(context.bound_type(parameter.type));
    if (!type_substituted)
        return type_substituted.failure();
    Optional<Type> type = *type_substituted;
    if (!type && deducing)
        return Optional<TemplateArgument>();
    auto value =
        substitution.expression(context.expression(*parameter.default_value));
    if (!value)
        return value.failure();
    if (!type)
        return context.ill_formed(*parameter.default_argument, "temp.arg",
                                  "a default template argument invalid "
                                  "with the template's arguments");
    /* [temp.arg.nontype]/2: a converted constant expression of the
       parameter's type */
    auto constant = InitializationRules(context).converted_constant(
        *type, *value, "non-type template argument");
    if (!constant)
        return constant.failure();
    if (!*constant)
        return context.ill_formed(*parameter.default_argument,
                                  "temp.arg.nontype",
                                  "non-type template argument is not a "
                                  "constant expression");
    return Optional<TemplateArgument>(
        TemplateArgument::of_value(*type, **constant));
}

bool TemplateRules::own_arguments(
    uint16_t of_depth, uint32_t count,
    CheckedSpan<const TemplateArgument> arguments) const
{
    if (arguments.size() != count)
        return false;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        const TemplateArgument &argument = arguments[i];
        TemplateParameterPosition position{.depth = of_depth,
                                           .index = static_cast<uint16_t>(i)};
        if (argument.kind == TemplateArgumentKind::Type) {
            /* (the parameter itself: `const T` is another type) */
            Type type = context.bound_type(argument.type);
            auto named = type.as_template_parameter();
            if (!named || !(*named == position) ||
                !(type.qualifiers() == CvQualifiers{}))
                return false;
            continue;
        }
        if (argument.kind != TemplateArgumentKind::Expression)
            return false;
        Expression e = context.expression(*argument.dependent);
        if (e.kind() != ExpressionKind::TemplateParameterValue ||
            !(e.template_parameter() == position))
            return false;
    }
    return true;
}

Type TemplateRules::dependent_class(
    Template of, CheckedSpan<const TemplateArgument> arguments)
{
    /* [temp.dep.type]/1: "in the definition of a primary class template
       ..., the name of the class template followed by the template
       argument list of the primary template ... enclosed in <>" names
       the current instantiation */
    bool own = own_arguments(of.depth(), of.parameter_count(), arguments);
    /* (the parameters by position: the name is used within the
       template's definition, the region of its class) */
    Optional<Declaration> pattern = of.pattern();
    bool inside = false;
    /* [temp.mem.func]/1: and in a member's definition outside it, its
       return type before the declarator-id too */
    if (own && pattern && context.nesting.member_defined == pattern)
        inside = true;
    if (own && pattern && pattern->as_class())
        for (Optional<Scope> region = context.scope(); region && !inside;
             region = region->enclosing()) {
            Optional<Declaration> owner = region->owner();
            inside = owner && *owner == *pattern;
        }
    if (inside)
        return Type::of_class(*pattern->as_class());
    return Specializations(context).written(of, arguments);
}

/* [temp.spec]/4, [temp.inst]/7: the specialization of the variable
   template `of` for `arguments`: its type substituted, and its
   initializer, copy-initialized ([dcl.init]/17) */
Analysed<Variable> TemplateRules::variable_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : arguments)
        copied.append(argument);
    CheckedSpan<const TemplateArgument> kept(copied.data(), copied.size());
    Specializations published(context);
    if (auto made = published.find(of, kept))
        return *made->declaration().as_variable();
    if (of.first_partial())
        return context.not_yet(at, "temp.class.spec",
                               "a partial specialization of a variable "
                               "template");
    if (Checked checked = constraints_hold(of, kept, at); !checked)
        return checked.failure();
    Optional<Declaration> declared = of.pattern();
    if (!declared || !declared->as_variable())
        return context.not_yet(at, "temp.pre",
                               "a variable template declared without its "
                               "type");
    Variable pattern = *declared->as_variable();
    Substitution substitution(context, pattern.where(), of.depth(), kept);
    Type type = pattern.type();
    Optional<Expression> converted_initializer;
    if (pattern.declared_type().has_placeholder()) {
        auto deduced = substitution.deduced(pattern);
        if (!deduced)
            return deduced.failure();
        type = deduced->type;
        converted_initializer = deduced->initializer;
    } else {
        auto type_substituted = substitution.type(pattern.type());
        if (!type_substituted)
            return type_substituted.failure();
        if (!*type_substituted)
            return context.ill_formed(at, "temp.inst",
                                      "a variable template's type invalid with "
                                      "its arguments");
        type = **type_substituted;
    }
    Variable made =
        context.declare_hidden_variable(of.scope(), at, pattern.name(), type,
                                        {.duration = StorageDuration::Static,
                                         .constexpr_ = pattern.is_constexpr(),
                                         .internal = false,
                                         .defined = true,
                                         .inline_ = pattern.is_inline(),
                                         .constinit_ = pattern.is_constinit()});
    published.add(of, kept, made);
    context.instantiated_from(made, pattern);
    Optional<Expression> initializer = pattern.initializer();
    if (!initializer)
        return made;
    Analysed<Expression> value(*initializer);
    if (converted_initializer)
        value = *converted_initializer;
    else
        value = substitution.expression(*initializer);
    if (!value)
        return value.failure();
    Expression initial = *value;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    if (!(initial.type() == type)) {
        auto converted = initialization.copy_initialize(type, initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    if (Checked checked = initialization.check_constexpr(at, made, initial);
        !checked)
        return checked.failure();
    if (Checked checked = initialization.check_constinit(at, made, initial);
        !checked)
        return checked.failure();
    context.initialize_variable(made, initial);
    return made;
}

Analysed<Class> TemplateRules::class_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    Specializations published(context);
    if (auto made = published.find(of, arguments)) {
        Class c = *made->declaration().as_class();
        /* (failed before, and reported then) */
        if (c.instantiation() == Instantiation::Diagnosed)
            return Failed{Failure::Diagnosed};
        if (c.instantiation() == Instantiation::Unsupported)
            return Failed{Failure::Unsupported};
        return c;
    }
    /* (a constrained template's arguments kept apart from the caller's
       scratch frame: the evaluation may grow it, and they are published
       after) */
    OwnedArray<TemplateArgument> stable;
    if (of.constraint()) {
        for (TemplateArgument argument : arguments)
            stable.append(argument);
        arguments = {stable.data(), stable.size()};
    }
    if (Checked checked = constraints_hold(of, arguments, at); !checked)
        return checked.failure();
    /* (its class-key a definition's: the primary's, else a partial
       specialization's) */
    Optional<Declaration> declared = of.pattern();
    for (Optional<Template> partial = of.first_partial();
         partial && (!declared || !declared->as_class());
         partial = partial->next_partial())
        declared = partial->pattern();
    /* (a template only declared: an incomplete type, its class-key not
       kept and a definition's when one comes) */
    Name name = of.name();
    ClassKey key = ClassKey::Class;
    if (declared && declared->as_class()) {
        name = declared->as_class()->name();
        key = declared->as_class()->key();
    }
    /* [temp.spec]/4: the specialization is a class of the template's
       scope that no lookup finds by its name (the template is found);
       [temp.inst]/2: declared alone, defined where a complete type is
       needed (complete) */
    Class made =
        context.declare_hidden_class(of.scope(), of.where(), name, key);
    published.add(of, arguments, made);
    return made;
}

Checked TemplateRules::complete(Type type)
{
    Type named = type;
    while (auto array = named.as_array())
        named = array->element();
    auto c = named.as_class();
    if (!c)
        return done;
    return complete(*c);
}

/* [temp.inst]/2: "the class template specialization is implicitly
   instantiated when the specialization is referenced in a context that
   requires a completely-defined object type or when the completeness of
   the class type affects the semantics of the program" */
Checked TemplateRules::complete(Class c)
{
    Optional<Specialization> specialization = c.specialization();
    if (!specialization || c.explicitly() == Explicitly::Specialized)
        return done;
    switch (c.instantiation()) {
    /* (Awaited: a member's alone) */
    case Instantiation::Awaited:
    case Instantiation::Defining:
    case Instantiation::Defined:
        return done;
    case Instantiation::Diagnosed:
        return Failed{Failure::Diagnosed};
    case Instantiation::Unsupported:
        return Failed{Failure::Unsupported};
    case Instantiation::NotBegun:
        break;
    }
    Template of = specialization->of();
    OwnedArray<TemplateArgument> arguments;
    for (uint32_t i = 0; i < specialization->argument_count(); i++)
        arguments.append(specialization->argument(i));
    CheckedSpan<const TemplateArgument> given(arguments.data(),
                                              arguments.size());
    /* [temp.class.spec.match]/1: from a partial specialization that
       matches, with its deduced arguments, or from the primary */
    OwnedArray<TemplateArgument> deduced;
    auto partial = instantiated_from(of, c, given, deduced);
    if (!partial)
        return partial.failure();
    Template from = of;
    if (*partial) {
        from = **partial;
        given =
            CheckedSpan<const TemplateArgument>(deduced.data(), deduced.size());
    }
    Optional<Declaration> defined = from.pattern();
    /* (of a template not defined yet, an incomplete type: the use that
       needs it complete says so) */
    if (!defined || !Type::of_class(*defined->as_class()).is_complete())
        return done;
    Class pattern = *defined->as_class();
    Specializations published(context);
    published.instantiation(c, Instantiation::Defining);
    Class(c).instantiate_from(context, pattern);
    if (Checked checked = instantiate_class(from, pattern, c, given);
        !checked) {
        Instantiation state = Instantiation::Unsupported;
        if (checked.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(c, state);
        return checked.failure();
    }
    published.instantiation(c, Instantiation::Defined);
    if (c.explicitly() == Explicitly::InstantiatedElsewhere)
        for (Declaration member : c.members())
            published.instantiated_elsewhere(member);
    return done;
}

/* [temp.inst]/3: the friends' declarations are instantiated with the
   class: one declared elsewhere is befriended as it is; one a definition
   here first declared (hidden) is made with the class's arguments, its
   body where it is used */
Checked TemplateRules::instantiate_friends(Substitution &substitution,
                                           Class pattern, Class made)
{
    for (Optional<FriendIndex> f = pattern.first_friend(); f;) {
        Declaration friend_ = context.next_friend(f);
        auto t = friend_.as_template();
        if (t && t->pattern() && friend_.is_hidden())
            return context.not_yet(pattern.where(), "temp.friend",
                                   "a friend function template defined in a "
                                   "class template instantiated");
        auto function = friend_.as_function();
        if (!function || !friend_.is_hidden()) {
            context.befriend(made, friend_);
            continue;
        }
        auto returns_substituted = substitution.type(function->return_type());
        if (!returns_substituted)
            return returns_substituted.failure();
        Optional<Type> returns = *returns_substituted;
        auto substituted = substitution.parameters(*function);
        if (!substituted)
            return substituted.failure();
        Optional<FunctionParameters> parameters = *substituted;
        if (!returns || !parameters)
            return context.ill_formed(pattern.where(), "temp.inst",
                                      "a friend's type invalid with the "
                                      "template's arguments");
        if (context.hidden_friend(function->scope(), function->name(),
                                  context.parameter_list(*parameters)))
            return context.not_yet(pattern.where(), "temp.friend",
                                   "a friend function two specializations "
                                   "declare");
        Function declared = context.declare_hidden_function(
            function->scope(), function->where(), function->name(), *returns,
            *parameters, function->constexpr_kind());
        declared.mark_inline(context);
        if (function->is_defaulted())
            (void)ComparisonRules(context, made).declared(declared, made);
        declared.mark_friend_of_instance(context, made);
        context.instantiated_from(declared, *function);
        context.befriend(made, declared);
    }
    return done;
}

Checked
TemplateRules::instantiate_class(Template of, Class pattern, Class made,
                                 CheckedSpan<const TemplateArgument> arguments)
{
    ImmediateAccess immediate(context);
    if (port::stack_guard_low())
        return context.not_yet(pattern.where(), "temp.inst",
                               "an instantiation nested deeper than the "
                               "stack allows");
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    Substitution substitution(context, pattern.where(), of.depth(), arguments);
    (void)enclose(of, substitution);
    substitution.current_instantiation(pattern, made);
    if (Checked befriended = instantiate_friends(substitution, pattern, made);
        !befriended)
        return befriended;
    /* [class.derived]/2: the bases, substituted, in the order written
       (the dependent ones among the others by their position); each
       complete before any is added, so that the bases are one run */
    struct MadeBase {
        Class base;
        MemberAccess access;
        Location where;
    };
    OwnedArray<MadeBase> bases;
    uint32_t next_dependent = 0;
    uint32_t written = 0;
    BaseList plain = pattern.bases();
    auto plain_base = plain.begin();
    while (plain_base != plain.end() ||
           next_dependent < pattern.dependent_base_count()) {
        Type pattern_type = Type::placeholder();
        MemberAccess access = MemberAccess::Public;
        Location where = pattern.where();
        if (next_dependent < pattern.dependent_base_count() &&
            pattern.dependent_base(next_dependent).position == written) {
            Class::DependentBase d = pattern.dependent_base(next_dependent++);
            pattern_type = d.type;
            access = d.access;
            where = d.where;
        } else {
            BaseClass b = *plain_base;
            ++plain_base;
            pattern_type = Type::of_class(b.base);
            access = b.access;
            where = b.where;
        }
        written++;
        auto type_substituted = substitution.type(pattern_type);
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type || !type->as_class())
            return context.ill_formed(where, "class.derived",
                                      "a base class invalid with the "
                                      "template's arguments");
        Class base = *type->as_class();
        if (Checked complete_base = complete(base); !complete_base)
            return complete_base.failure();
        if (!base.is_defined())
            return context.ill_formed(where, "class.derived",
                                      "base class has incomplete type");
        bases.append({.base = base, .access = access, .where = where});
    }
    if (Checked aligned = instantiate_alignment(substitution, pattern, made,
                                                Type::of_class(made));
        !aligned)
        return aligned.failure();
    for (MadeBase base : bases)
        context.add_base(made, base.base, base.access, base.where);
    {
        /* [temp.inst]/3: "The implicit instantiation of a class template
           specialization causes the implicit instantiation of the
           declarations, but not of the definitions, ... of the class
           member functions, member classes, scoped member enumerations,
           static data members, member templates, and friends" */
        EnteredScope body(context, made.members());
        for (Declaration member : pattern.members())
            if (Checked checked =
                    instantiate_member(substitution, made, member);
                !checked)
                return checked.failure();
    }
    /* [class.mem]/7: complete at its closing brace */
    if (Checked laid_out = DeclarationRules(context).close_layout(made);
        !laid_out)
        return laid_out.failure();
    context.define_class(made);
    if (Checked aligned =
            strict_enough(context, made.where(), made.symbol_attributes(),
                          Type::of_class(made));
        !aligned)
        return aligned.failure();
    /* [class.mem]/10: the default member initializers, substituted */
    for (Declaration member : made.members()) {
        auto data = member.as_data_member();
        if (!data)
            continue;
        auto origin = member.instantiated_from();
        if (!origin)
            continue;
        Optional<Expression> initializer =
            origin->as_data_member()->default_initializer();
        if (!initializer)
            continue;
        MemberInitializerScope scope(context, made);
        auto value = substitution.expression(*initializer);
        if (!value)
            return value.failure();
        context.default_member_initializer(*data, *value);
    }
    if (Checked compared = ComparisonRules(context, made).define(made);
        !compared)
        return compared;
    /* (the destructor's body is not chosen where it is called,
       [class.dtor]/14: a constexpr one is made now, for the evaluator, any
       other at the end) */
    if (auto destructor = made.provided_destructor()) {
        if (destructor->constexpr_kind() == ConstexprKind::None)
            context.undefined_functions.append(*destructor);
        else if (Checked defined = define(*destructor); !defined)
            return defined.failure();
    }
    return done;
}

Checked TemplateRules::instantiate_explicit(Substitution &substitution,
                                            Function pattern, Function made)
{
    if (pattern.is_explicit())
        made.mark_explicit(context);
    auto condition = pattern.explicit_condition();
    if (!condition)
        return done;
    uint32_t errors = context.errors();
    auto value = substitution.expression(*condition);
    if (!value)
        return value.failure();
    /* (a function it calls was ill-formed when instantiated: clang's note
       where the constructor is used is not made yet) */
    if (context.errors() != errors)
        return context.not_yet(value->where(), "dcl.fct.spec",
                               "an explicit-specifier ill-formed with the "
                               "template's arguments");
    auto known = ExpressionRules(context).exception_specification(
        value->where(), *value, "explicit specifier argument");
    if (!known)
        return known.failure();
    if (known->state == ExceptionState::Dependent)
        made.explicit_if(context, *value);
    else if (known->non_throwing)
        made.mark_explicit(context);
    return done;
}

Checked TemplateRules::instantiate_alignment(Substitution &substitution,
                                             Declaration pattern,
                                             Declaration made, Type type)
{
    SymbolAttributes of_pattern = pattern.symbol_attributes();
    if (!of_pattern.asks_alignment())
        return done;
    SymbolAttributes asked;
    asked.alignas_ = of_pattern.alignas_;
    asked.alignment = of_pattern.alignment;
    asked.packed = of_pattern.packed;
    asked.alignment_limit = of_pattern.alignment_limit;
    if (of_pattern.dependent_alignment) {
        auto value = substitution.expression(
            context.expression(*of_pattern.dependent_alignment));
        if (!value)
            return value.failure();
        /* (of a member template's class, for its own instantiation) */
        if (value->is_type_dependent() || value->is_value_dependent()) {
            asked.dependent_alignment = value->index();
        } else {
            auto bytes =
                alignment_value(context, made.where(), *value, asked.alignas_);
            if (!bytes)
                return bytes.failure();
            asked.alignment = std::max(asked.alignment, *bytes);
        }
    }
    if (!made.as_class())
        if (Checked checked = strict_enough(context, made.where(), asked, type);
            !checked)
            return checked;
    made.add_symbol_attributes(context, asked);
    return done;
}

/* (a body may instantiate another class: the list grows as it is walked) */
void TemplateRules::define_implicitly_used()
{
    uint32_t next = 0;
    while (next < context.undefined_functions.size())
        (void)define(context.undefined_functions[next++]);
}

Checked TemplateRules::instantiate_member(Substitution &substitution,
                                          Class made, Declaration member)
{
    Location at = member.where();
    if (auto data = member.as_data_member()) {
        auto type_substituted = substitution.type(data->type());
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type)
            return context.ill_formed(at, "temp.inst",
                                      "a data member's type invalid with the "
                                      "template's arguments");
        /* [class.mem]/7: a non-static data member's type is complete */
        if (Checked complete_type = complete(*type); !complete_type)
            return complete_type.failure();
        DataMember declared = context.declare_data_member(
            at, member.name(), *type, data->is_mutable());
        if (data->bit_width())
            context.make_bit_field(declared, data->bit_width());
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.data_member_accessed(made, member.member_access());
        context.instantiated_from(declared, member);
        return instantiate_alignment(substitution, member, declared, *type);
    }
    if (auto function = member.as_function()) {
        if (function->is_virtual())
            return context.not_yet(at, "class.virtual",
                                   "a virtual function of a class template");
        auto returns_substituted = substitution.type(function->return_type());
        if (!returns_substituted)
            return returns_substituted.failure();
        Optional<Type> returns = *returns_substituted;
        Optional<FunctionParameters> parameters;
        if (returns) {
            auto substituted = substitution.parameters(*function);
            if (!substituted)
                return substituted.failure();
            parameters = *substituted;
        }
        if (!parameters)
            return context.ill_formed(at, "temp.inst",
                                      "a member function's type invalid "
                                      "with the template's arguments");
        Function declared =
            context.declare_function(at, member.name(), *returns, *parameters,
                                     false, function->constexpr_kind(), false);
        if (function->is_static_member())
            declared.mark_static_member(context);
        if (member.name().is_destructor())
            declared.mark_destructor_of(context, made);
        else if (function->is_constructor())
            declared.mark_constructor_of(context, made);
        if (function->is_defaulted() &&
            ComparisonRules::is_comparison(function->name()))
            (void)ComparisonRules(context, made).declared(declared, made);
        else if (function->is_defaulted())
            declared.mark_defaulted_in(context, made);
        if (function->is_deleted())
            declared.mark_deleted(context);
        if (Checked explicit_ =
                instantiate_explicit(substitution, *function, declared);
            !explicit_)
            return explicit_.failure();
        /* [temp.inst]/4: defined where it is used, as an inline function
           is */
        declared.mark_inline(context);
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.instantiated_from(declared, member);
        return done;
    }
    /* [temp.inst]/3: a member template's declaration, with the class's
       arguments: a template of the specialization, its own parameters
       left ([temp.mem]/1) */
    if (auto t = member.as_template()) {
        /* a member class template: its specializations made with the
           class's arguments too (enclose) */
        if ((t->templated() == DeclarationKind::Class ||
             t->templated() == DeclarationKind::TypeAlias) &&
            t->pattern()) {
            Template made_template = context.declare_member_template(
                at, member.name(), *t, *t->pattern());
            context.member_accessed(made_template, member.member_access(),
                                    member.access_written());
            context.instantiated_from(made_template, member);
            return done;
        }
        if (t->templated() != DeclarationKind::Function || !t->pattern())
            return context.not_yet(at, "temp.mem",
                                   "a member class or variable template of "
                                   "a class template instantiated");
        Function pattern = *t->pattern()->as_function();
        auto returns_substituted = substitution.type(pattern.return_type());
        if (!returns_substituted)
            return returns_substituted.failure();
        Optional<Type> returns = *returns_substituted;
        Optional<FunctionParameters> parameters;
        if (returns) {
            auto substituted = substitution.parameters(pattern);
            if (!substituted)
                return substituted.failure();
            parameters = *substituted;
        }
        if (!parameters)
            return context.ill_formed(at, "temp.inst",
                                      "a member function template's type "
                                      "invalid with the template's "
                                      "arguments");
        Function declared = context.declare_hidden_function(
            made.members(), at, member.name(), *returns, *parameters,
            pattern.constexpr_kind());
        if (pattern.is_static_member())
            declared.mark_static_member(context);
        if (pattern.is_constructor())
            declared.mark_constructor_template_of(context, made);
        if (Checked explicit_ =
                instantiate_explicit(substitution, pattern, declared);
            !explicit_)
            return explicit_.failure();
        declared.mark_inline(context);
        context.instantiated_from(declared, pattern);
        Template made_template =
            context.declare_member_template(at, member.name(), *t, declared);
        context.member_accessed(made_template, member.member_access(),
                                member.access_written());
        context.instantiated_from(made_template, member);
        return done;
    }
    /* [temp.inst]/3: a static data member's declaration; its in-class
       initializer with it (clang's: the value a constant use reads) */
    if (auto variable = member.as_variable()) {
        Optional<Type> type;
        Optional<Expression> converted_initializer;
        if (variable->declared_type().has_placeholder()) {
            auto deduced = substitution.deduced(*variable);
            if (!deduced)
                return deduced.failure();
            type = deduced->type;
            converted_initializer = deduced->initializer;
        } else {
            auto type_substituted = substitution.type(variable->type());
            if (!type_substituted)
                return type_substituted.failure();
            type = *type_substituted;
        }
        if (!type)
            return context.ill_formed(at, "temp.inst",
                                      "a static data member's type invalid "
                                      "with the template's arguments");
        /* [dcl.constexpr]/1: a constexpr static data member is inline */
        Variable declared = context.declare_variable(
            at, member.name(), *type,
            {.duration = StorageDuration::Static,
             .constexpr_ = variable->is_constexpr(),
             .internal = false,
             .defined =
                 variable->is_defined() && !variable->is_defined_outside(),
             .inline_ = variable->is_inline() || variable->is_constexpr(),
             .constinit_ = variable->is_constinit()});
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.instantiated_from(declared, member);
        if (Checked aligned =
                instantiate_alignment(substitution, member, declared, *type);
            !aligned)
            return aligned.failure();
        Optional<Expression> initializer = variable->initializer();
        if (!initializer || variable->is_initialized_outside())
            return done;
        /* [class.static.data]/4: "If a non-volatile non-inline const static
           data member is of integral or enumeration type, its declaration
           in the class definition can specify a brace-or-equal-initializer" */
        if (!declared.is_inline() && !variable->is_defined() &&
            !type->is_integral() && !type->is_enumeration() &&
            !type->is_dependent())
            return context.ill_formed(at, "class.static.data",
                                      "in-class initializer for static data "
                                      "member of type '{}' requires "
                                      "'constexpr' specifier",
                                      *type);
        Analysed<Expression> value(*initializer);
        if (converted_initializer)
            value = *converted_initializer;
        else
            value = substitution.expression(*initializer);
        if (!value)
            return value.failure();
        Expression initial = *value;
        /* [dcl.init]/17: copy-initialized (the pattern's conversion was to
           a dependent type) */
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .written = SyntaxElement()});
        if (!(initial.type() == *type)) {
            auto converted = initialization.copy_initialize(*type, initial);
            if (!converted)
                return converted.failure();
            initial = *converted;
        }
        if (Checked checked =
                initialization.check_constexpr(at, declared, initial);
            !checked)
            return checked.failure();
        if (Checked checked =
                initialization.check_constinit(at, declared, initial);
            !checked)
            return checked.failure();
        context.initialize_variable(declared, initial);
        return done;
    }
    if (auto aliased = member.as_type_alias()) {
        auto type_substituted = substitution.type(*aliased);
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type)
            return context.ill_formed(at, "temp.inst",
                                      "a member typedef's type invalid with "
                                      "the template's arguments");
        context.declare_type_alias(at, member.name(), *type);
        return done;
    }
    return context.not_yet(at, "temp.inst",
                           "this member of a class template instantiated");
}

} // namespace cplusplus::sema2
