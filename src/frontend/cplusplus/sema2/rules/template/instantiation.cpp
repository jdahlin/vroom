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
#include "templates.h"
#include "../declaration/declarations.h"
#include "../../context/specializations.h"
#include "../../context/expression-nodes.h"
#include "../initialization/initialization.h"

namespace cplusplus::sema2
{

/* [temp.inst]/16: "There is an implementation-defined quantity that
   specifies the limit on the total depth of recursive instantiations";
   sema1's and clang's 1024 */
static constexpr uint32_t instantiation_limit = 1024;

Checked TemplateRules::define(Function used)
{
    if (used.body())
        return done;
    if (!used.specialization() && !used.instantiated_from())
        return done;
    switch (used.instantiation()) {
    /* (a recursive use while it is made: it is the one being made) */
    case Instantiation::Defining:
    case Instantiation::Defined:
        return done;
    /* (failed before, and reported then) */
    case Instantiation::Diagnosed:
        return Failed{Failure::Diagnosed};
    case Instantiation::Unsupported:
        return Failed{Failure::Unsupported};
    case Instantiation::NotBegun:
    case Instantiation::Used:
        break;
    }
    /* [temp.expl.spec]/1: an explicit specialization's definition is its
       own, never the template's */
    if (used.explicitly() == Explicitly::Specialized)
        return done;
    /* [temp.explicit]/11: after an explicit instantiation declaration a
       use instantiates nothing, the definition is another unit's; [impl.
       clang]: a constexpr function's still is, for constant evaluation */
    if (used.explicitly() == Explicitly::InstantiatedElsewhere &&
        used.constexpr_kind() == ConstexprKind::None)
        return done;
    Diagnostics::Reported outside_immediate_context(context);
    Specializations published(context);
    published.instantiation(used, Instantiation::Defining);
    /* (its body is evaluated whatever the use that needs it is part of) */
    Restore<uint32_t> evaluated(context.unevaluated, 0);
    Restore<bool> condition(context.constant_condition, false);
    Checked made = instantiate_definition(used);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    /* (its template is not defined yet, or in another unit) */
    else if (!used.body())
        state = Instantiation::NotBegun;
    published.instantiation(used, state);
    return made;
}

/* [temp.point]/7: "for any such specialization ..., in addition to the
   points of instantiation described above, the point immediately following
   the declaration-seq of the translation-unit ... is also considered a
   point of instantiation"; [impl.clang]: the one taken, but for a constexpr
   function, whose definition a constant expression may need at once */
Checked TemplateRules::use(Function used)
{
    if (used.constexpr_kind() != ConstexprKind::None)
        if (Checked defined = define(used); !defined || used.body())
            return defined;
    if (context.unevaluated || used.body() ||
        used.instantiation() != Instantiation::NotBegun ||
        (!used.specialization() && !used.instantiated_from()))
        return done;
    Specializations(context).instantiation(used, Instantiation::Used);
    context.used_instantiations.append(
        {.function = used.index(), .depth = context.instantiation_depth});
    return done;
}

void TemplateRules::define_used()
{
    /* (each definition may use others) */
    uint32_t next = 0;
    while (next < context.used_instantiations.size()) {
        Context::UsedInstantiation used = context.used_instantiations[next++];
        Restore<uint32_t> deeper(context.instantiation_depth, used.depth);
        (void)define(*context.declaration(used.function).as_function());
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
    Optional<Class> made = used.member_of();
    if (!used.instantiated_from() || !made)
        return pattern;
    Substitution substitution(context, used.where());
    if (!enclose(*made, substitution))
        return pattern;
    return substitution.expression(pattern);
}

/* [temp.inst]/4: `used`'s definition, from its template's or its class
   template's member's */
Checked TemplateRules::instantiate_definition(Function used)
{
    Optional<Specialization> specialization = used.specialization();
    Optional<Declaration> member = used.instantiated_from();
    if (specialization) {
        Template of = specialization->of();
        /* (a template known by a friend declaration only) */
        if (!of.pattern())
            return done;
        Function pattern = *of.pattern()->as_function();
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
        return instantiate_body(substitution, used, pattern);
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
    /* (a template known by a friend declaration only) */
    if (!member || !member->as_function())
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    Substitution substitution(context, used.where());
    if (!enclose(*in, substitution))
        return context.not_yet(used.where(), "temp.inst",
                               "this function's definition");
    return instantiate_body(substitution, used, *member->as_function());
}

Checked TemplateRules::instantiate_body(Substitution &substitution,
                                        Function used, Function pattern)
{
    Optional<Statement> body = pattern.body();
    /* (a template defined after its use: not yet, [temp.point]/7 would
       define it at the end of the translation unit) */
    if (!body)
        return done;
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
    substitution.definition = pattern.defined_before();
    /* (named as the definition names them: [temp.over.link]/5, an
       earlier declaration's names do not matter; the elements of a
       function parameter pack each by its name) */
    FunctionParameters declared = used.declared_parameters();
    ParameterList definition = pattern.definition_parameters();
    FunctionParameters named = context.parameters_start();
    named.variadic = declared.variadic;
    named.non_throwing = declared.non_throwing;
    named.object_cv = declared.object_cv;
    {
        auto written = definition.begin();
        uint32_t of_pack = 0;
        uint32_t extra = declared.count - (definition.size() - 1);
        for (Parameter parameter : used.parameters()) {
            /* (an empty pack gives none) */
            while ((*written).type.as_pack_expansion() && of_pack == extra) {
                ++written;
                of_pack = 0;
            }
            Parameter from = *written;
            context.add_parameter(named, {.type = parameter.type,
                                          .where = from.where,
                                          .name = from.name});
            if (from.type.as_pack_expansion())
                of_pack++;
            else
                ++written;
        }
    }
    FunctionScope scope(context, used.return_type(), used.parameters(), used,
                        context.parameter_list(named));
    Scope parameter_scope = context.scope();
    /* (the named parameters, in order, in both scopes) */
    auto instance_parameters = parameter_scope.begin();
    for (Declaration parameter : *pattern.parameter_scope()) {
        auto variable = parameter.as_variable();
        if (!variable)
            continue;
        if (!variable->type().as_pack_expansion()) {
            substitution.rename(parameter, *instance_parameters);
            ++instance_parameters;
            continue;
        }
        substitution.rename_pack(parameter);
        for (uint32_t i = definition.size() - 1; i < declared.count; i++) {
            substitution.pack_element(*instance_parameters);
            ++instance_parameters;
        }
    }
    /* [class.base.init]: a constructor's mem-initializers, each
       substituted, of the specialization's bases and members */
    if (pattern.initializer_count()) {
        ScratchFrame<Declaration> initialized(context.scratch);
        for (MemberInitializer initializer : pattern.initializers()) {
            Declaration target = initializer.target;
            if (auto base = target.as_class()) {
                auto made_substituted =
                    substitution.type(Type::of_class(*base));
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
        used.set_member_initializers(context, initialized.span(),
                                     values.span());
    }
    auto made = substitution.statement(*body);
    if (!made)
        return made.failure();
    /* (its parameters as the definition names them, the variables of
       `parameter_scope`, which lowering reads by name) */
    used.define(context, *made, named, parameter_scope);
    return done;
}

bool TemplateRules::enclose(Template of, Substitution &substitution)
{
    Optional<Declaration> owner = of.scope().owner();
    return owner && owner->as_class() &&
           enclose(*owner->as_class(), substitution);
}

bool TemplateRules::enclose(Class made, Substitution &substitution)
{
    bool any = false;
    for (Optional<Class> c = made; c;) {
        if (auto pattern = c->instantiation_pattern()) {
            substitution.current_instantiation(*pattern, *c);
            if (auto of = c->specialization())
                substitution.enclosing(of->of().depth(),
                                       c->instantiation_arguments());
            any = true;
        }
        Optional<Declaration> owner = c->scope().owner();
        c = none_value;
        if (owner)
            c = owner->as_class();
    }
    return any;
}

Template TemplateRules::origin(Template of)
{
    return of.origin();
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
        if (!type)
            return context.ill_formed(*parameter.default_argument, "temp.arg",
                                      "a default template argument invalid "
                                      "with the template's arguments");
        return Optional<TemplateArgument>(TemplateArgument::of_type(*type));
    }
    if (parameter.kind == TemplateParameterKind::Template &&
        parameter.default_template) {
        auto named = substitution.substituted_argument(
            TemplateArgument::of_template(*parameter.default_template));
        if (!named)
            return named.failure();
        if (!*named)
            return context.ill_formed(*parameter.default_argument, "temp.arg",
                                      "a default template argument invalid "
                                      "with the template's arguments");
        return *named;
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
    auto value =
        substitution.expression(context.expression(*parameter.default_value));
    if (!value)
        return value.failure();
    if (!type)
        return context.ill_formed(*parameter.default_argument, "temp.arg",
                                  "a default template argument invalid "
                                  "with the template's arguments");
    auto converted =
        non_type_argument(*type, *value, *parameter.default_argument);
    if (!converted)
        return converted.failure();
    return Optional<TemplateArgument>(*converted);
}

bool TemplateRules::own_arguments(
    uint16_t of_depth, uint32_t count,
    CheckedSpan<const TemplateArgument> arguments) const
{
    if (arguments.size() != count)
        return false;
    for (uint32_t i = 0; i < arguments.size(); i++) {
        TemplateArgument argument = arguments[i];
        /* (a pack's parameter is the expansion of its name) */
        bool pack = argument.kind == TemplateArgumentKind::Pack;
        if (pack) {
            Specialization elements = context.elements(argument);
            if (elements.argument_count() != 1 ||
                !elements.argument(0).expansion)
                return false;
            argument = elements.argument(0);
        }
        TemplateParameterPosition position{
            .depth = of_depth, .index = static_cast<uint16_t>(i), .pack = pack};
        if (argument.kind == TemplateArgumentKind::Template) {
            if (!(context.named_template(argument).parameter_position() ==
                  position))
                return false;
            continue;
        }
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
    if (origin(of).first_partial())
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
    (void)enclose(of, substitution);
    auto type_substituted = substitution.type(pattern.type());
    if (!type_substituted)
        return type_substituted.failure();
    if (!*type_substituted)
        return context.ill_formed(at, "temp.inst",
                                  "a variable template's type invalid with "
                                  "its arguments");
    Type type = **type_substituted;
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
    auto value = substitution.expression(*initializer);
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
    if (origin(of).constraint()) {
        for (TemplateArgument argument : arguments)
            stable.append(argument);
        arguments = {stable.data(), stable.size()};
    }
    if (Checked checked = constraints_hold(of, arguments, at); !checked)
        return checked.failure();
    /* (its class-key a definition's: the primary's, else a partial
       specialization's) */
    Optional<Declaration> declared = of.pattern();
    for (Optional<Template> partial = origin(of).first_partial();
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
    /* ([temp.inst]/3: or a member class of one) */
    Optional<Class> member_pattern = c.instantiation_pattern();
    if ((!specialization && !member_pattern) ||
        c.explicitly() == Explicitly::Specialized)
        return done;
    switch (c.instantiation()) {
    case Instantiation::Defining:
    case Instantiation::Defined:
        return done;
    case Instantiation::Diagnosed:
        return Failed{Failure::Diagnosed};
    case Instantiation::Unsupported:
        return Failed{Failure::Unsupported};
    case Instantiation::NotBegun:
    case Instantiation::Used:
        break;
    }
    Optional<Class> pattern = member_pattern;
    Optional<Specialization> with;
    if (specialization) {
        Template of = specialization->of();
        /* [temp.class.spec.match]/1: from a partial specialization that
           matches, with its deduced arguments, or from the primary */
        /* (incomplete to what matching the partial specializations asks) */
        Specializations matching(context);
        matching.instantiation(c, Instantiation::Defining);
        OwnedArray<TemplateArgument> deduced;
        OwnedArray<TemplateArgument> given;
        for (TemplateArgument argument : specialization->arguments())
            given.append(argument);
        auto partial =
            instantiated_from(of, c, {given.data(), given.size()}, deduced);
        matching.instantiation(c, Instantiation::NotBegun);
        if (!partial)
            return partial.failure();
        Template from = of;
        if (*partial) {
            from = **partial;
            with = context.elements(Specializations(context).pack(
                CheckedSpan<const TemplateArgument>(deduced.data(),
                                                    deduced.size())));
        }
        Optional<Declaration> defined = from.pattern();
        pattern = none_value;
        if (defined)
            pattern = defined->as_class();
    }
    /* (of a template not defined yet, an incomplete type: the use that
       needs it complete says so) */
    if (!pattern || !Type::of_class(*pattern).is_complete())
        return done;
    Diagnostics::Reported outside_immediate_context(context);
    Specializations published(context);
    published.instantiation(c, Instantiation::Defining);
    Class(c).instantiate_from(context, *pattern, with);
    if (Checked checked = instantiate_class(*pattern, c); !checked) {
        Instantiation state = Instantiation::Unsupported;
        if (checked.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(c, state);
        return checked.failure();
    }
    published.instantiation(c, Instantiation::Defined);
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
        declared.mark_friend_of_instance(context, made);
        context.instantiated_from(declared, *function);
        context.befriend(made, declared);
    }
    return done;
}

/* [class.derived]/2: the class of the base-specifier of `pattern`, or of
   each element of a pack expansion's ([temp.variadic]/5.2), complete */
Checked TemplateRules::instantiate_base(Substitution &substitution,
                                        Type pattern, Location where,
                                        OwnedArray<Class> &bases)
{
    OwnedArray<Type> types;
    if (auto repeated = pattern.as_pack_expansion()) {
        ScratchFrame<TemplateArgument> made(context.scratch);
        TemplateArgument written = TemplateArgument::of_type(*repeated);
        written.expansion = true;
        auto valid = substitution.expand(written, made);
        if (!valid)
            return valid.failure();
        if (!*valid)
            return context.ill_formed(where, "temp.variadic",
                                      "a pack of base classes invalid with "
                                      "the template's arguments");
        for (TemplateArgument one : made)
            types.append(context.bound_type(one.type));
    } else {
        auto one = substitution.type(pattern);
        if (!one)
            return one.failure();
        if (!*one)
            return context.ill_formed(where, "class.derived",
                                      "a base class invalid with the "
                                      "template's arguments");
        types.append(**one);
    }
    for (Type type : types) {
        auto base = type.as_class();
        if (!base)
            return context.ill_formed(where, "class.derived",
                                      "base specifier must name a class");
        if (Checked complete_base = complete(*base); !complete_base)
            return complete_base.failure();
        if (!base->is_defined())
            return context.ill_formed(where, "class.derived",
                                      "base class has incomplete type");
        for (Class earlier : bases)
            if (Declaration(earlier) == Declaration(*base))
                return context.ill_formed(where, "class.mi",
                                          "base class '{}' specified more "
                                          "than once as a direct base class",
                                          Declaration(*base));
        bases.append(*base);
    }
    return done;
}

Checked TemplateRules::instantiate_class(Class pattern, Class made)
{
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    Substitution substitution(context, pattern.where());
    (void)enclose(made, substitution);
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
        OwnedArray<Class> of_specifier;
        if (Checked substituted = instantiate_base(substitution, pattern_type,
                                                   where, of_specifier);
            !substituted)
            return substituted;
        for (Class base : of_specifier)
            bases.append({.base = base, .access = access, .where = where});
    }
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
    context.define_class(made);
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
    /* (the destructor's body now: nothing chooses it where it is called,
       [class.dtor]/14) */
    if (auto destructor = made.provided_destructor())
        if (Checked defined = use(*destructor); !defined)
            return defined.failure();
    return done;
}

/* [temp.inst]/3: the types of a member template's non-type parameters with
   its class's arguments */
Checked TemplateRules::member_parameters(Substitution &substitution,
                                         Template declared)
{
    bool dependent = false;
    for (TemplateParameter parameter : declared.parameters())
        dependent =
            dependent || (parameter.kind == TemplateParameterKind::NonType &&
                          context.bound_type(parameter.type).is_dependent());
    if (!dependent)
        return done;
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    for (TemplateParameter parameter : declared.parameters()) {
        if (parameter.kind == TemplateParameterKind::NonType) {
            /* [abi:mangling-compression]: an expansion of a pack of the
               class and one of the member template is known when the
               template's arguments are, both substituted then */
            Restore<bool> partial(substitution.partial, true);
            substitution.mixed = false;
            Diagnostics::Trap trap(context);
            auto type = substitution.type(context.bound_type(parameter.type));
            if (substitution.mixed) {
                parameters.append(parameter);
                continue;
            }
            if (!type && type.failure().why == Failure::Diagnosed)
                type = Optional<Type>(none_value);
            if (!type)
                return type.failure();
            if (!*type)
                return context.ill_formed(declared.where(), "temp.inst",
                                          "a template parameter's type invalid "
                                          "with the template's arguments");
            parameter.type = (*type)->stored();
        }
        parameters.append(parameter);
    }
    context.member_template_parameters(declared, parameters);
    return done;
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
        return done;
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
        if (function->is_defaulted())
            declared.mark_defaulted_in(context, made);
        if (function->is_deleted())
            declared.mark_deleted(context);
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
        if (t->templated() != DeclarationKind::Function) {
            Template made_template = context.declare_member_template(
                at, member.name(), *t, t->pattern());
            context.member_accessed(made_template, member.member_access(),
                                    member.access_written());
            context.instantiated_from(made_template, member);
            return done;
        }
        if (!t->pattern())
            return context.not_yet(at, "temp.mem",
                                   "a member function template declared "
                                   "alone, instantiated");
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
        if (pattern.is_explicit())
            declared.mark_explicit(context);
        declared.mark_inline(context);
        context.instantiated_from(declared, pattern);
        Template made_template =
            context.declare_member_template(at, member.name(), *t, declared);
        if (Checked own = member_parameters(substitution, made_template); !own)
            return own.failure();
        context.member_accessed(made_template, member.member_access(),
                                member.access_written());
        context.instantiated_from(made_template, member);
        return done;
    }
    /* [temp.inst]/3: a static data member's declaration; its in-class
       initializer with it (clang's: the value a constant use reads) */
    if (auto variable = member.as_variable()) {
        auto type_substituted = substitution.type(variable->type());
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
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
             .defined = variable->is_defined(),
             .inline_ = variable->is_inline() || variable->is_constexpr(),
             .constinit_ = variable->is_constinit()});
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        context.instantiated_from(declared, member);
        Optional<Expression> initializer = variable->initializer();
        if (!initializer)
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
        auto value = substitution.expression(*initializer);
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
        context.member_accessed(
            context.declare_type_alias(at, member.name(), *type),
            member.member_access(), member.access_written());
        return done;
    }
    /* [temp.inst]/3: a member class's declaration, its definition where it
       must be complete */
    if (auto nested = member.as_class()) {
        Class declared =
            context.declare_class(at, member.name(), nested->key());
        declared.instantiate_from(context, *nested, none_value);
        context.member_accessed(declared, member.member_access(),
                                member.access_written());
        return done;
    }
    /* ... a member enumeration's (an unscoped one's enumerators are
       members too, instantiated after it) */
    if (auto enumeration = member.as_enumeration())
        return DeclarationRules(context).instantiate_enumeration(substitution,
                                                                 *enumeration);
    /* (declared with its enumeration) */
    if (member.as_enumerator())
        return done;
    return context.not_yet(at, "temp.inst",
                           "this member of a class template instantiated");
}

} // namespace cplusplus::sema2
