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
#include "../../context/function-writer.h"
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
    Specializations published(context);
    published.instantiation(used, Instantiation::Defining);
    Checked made = instantiate_definition(used);
    Instantiation state = Instantiation::Defined;
    if (!made && made.failure().why == Failure::Diagnosed)
        state = Instantiation::Diagnosed;
    else if (!made)
        state = Instantiation::Unsupported;
    published.instantiation(used, state);
    return made;
}

/* [temp.inst]/4: `used`'s definition, from its template's or its class
   template's member's */
Checked TemplateRules::instantiate_definition(Function used)
{
    Optional<Specialization> specialization = used.specialization();
    Optional<Declaration> member = used.instantiated_from();
    if (specialization) {
        Template of = specialization->of();
        Function pattern = *of.pattern()->as_function();
        Substitution substitution(context, pattern.where(), of.depth(),
                                  *specialization);
        /* [temp.mem]/1: of a class template specialization's member
           template, the body is the class template's member template's,
           with the class's arguments too */
        if (enclose(of, substitution))
            pattern = *pattern.instantiated_from()->as_function();
        return instantiate_body(substitution, used, pattern);
    }
    /* [temp.inst]/4: a member function of a class template
       specialization, from the template's member */
    Class made = *used.member_of();
    Specialization of_class = *made.specialization();
    Template of = of_class.of();
    Substitution substitution(context, used.where(), of.depth(), of_class);
    (void)enclose(of, substitution);
    substitution.current_instantiation(*of.pattern()->as_class(), made);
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
    FunctionScope scope(context, used.return_type(), used.parameters(), used);
    Scope parameter_scope = context.scope();
    /* (the named parameters, in order, in both scopes) */
    auto instance_parameters = parameter_scope.begin();
    for (Declaration parameter : *pattern.parameter_scope()) {
        if (!parameter.as_variable())
            continue;
        while (!(*instance_parameters).as_variable())
            ++instance_parameters;
        substitution.rename(parameter, *instance_parameters);
        ++instance_parameters;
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
        FunctionWriter(context, used)
            .member_initializers(initialized.span(), values.span());
    }
    auto made = substitution.statement(*body);
    if (!made)
        return made.failure();
    FunctionWriter(context, used)
        .define(*made, used.declared_parameters(), parameter_scope);
    return done;
}

bool TemplateRules::enclose(Template of, Substitution &substitution)
{
    Optional<Declaration> owner = of.scope().owner();
    if (!owner || !owner->as_class())
        return false;
    Class made = *owner->as_class();
    Optional<Specialization> of_class = made.specialization();
    if (!of_class)
        return false;
    Template class_template = of_class->of();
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

Type TemplateRules::dependent_class(
    Template of, CheckedSpan<const TemplateArgument> arguments)
{
    /* [temp.dep.type]/1: "in the definition of a primary class template
       ..., the name of the class template followed by the template
       argument list of the primary template ... enclosed in <>" names
       the current instantiation */
    bool own = arguments.size() == of.parameter_count();
    for (uint32_t i = 0; i < arguments.size() && own; i++) {
        const TemplateArgument &argument = arguments[i];
        TemplateParameterPosition position{.depth = of.depth(),
                                           .index = static_cast<uint16_t>(i)};
        if (argument.kind == TemplateArgumentKind::Type) {
            auto named =
                context.bound_type(argument.type).as_template_parameter();
            own = named && *named == position;
        } else if (argument.kind == TemplateArgumentKind::Expression) {
            Expression e = context.expression(*argument.dependent);
            own = e.kind() == ExpressionKind::TemplateParameterValue &&
                  e.template_parameter() == position;
        } else {
            own = false;
        }
    }
    /* (the parameters by position: the name is used within the
       template's definition, the region of its class) */
    Optional<Declaration> pattern = of.pattern();
    bool inside = false;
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
    Optional<Declaration> declared = of.pattern();
    if (!declared || !declared->as_class())
        return context.not_yet(at, "temp.class",
                               "a class template declared but not defined");
    Class pattern = *declared->as_class();
    /* [temp.spec]/4: the specialization is a class of the template's
       scope that no lookup finds by its name (the template is found);
       [temp.inst]/2: declared alone, defined where a complete type is
       needed (complete) */
    Class made = context.declare_hidden_class(of.scope(), pattern.where(),
                                              pattern.name(), pattern.key());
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

Checked TemplateRules::complete_related(Type type)
{
    if (auto pointer = type.as_pointer())
        return complete(pointer->pointee());
    if (auto reference = type.as_reference())
        return complete(reference->referred());
    return complete(type);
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
    Class pattern = *of.pattern()->as_class();
    /* (of a template not defined yet, an incomplete type: the use that
       needs it complete says so) */
    if (!Type::of_class(pattern).is_complete())
        return done;
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    for (uint32_t i = 0; i < specialization->argument_count(); i++)
        arguments.append(specialization->argument(i));
    Specializations published(context);
    published.instantiation(c, Instantiation::Defining);
    if (Checked checked = instantiate_class(of, pattern, c, arguments.span());
        !checked) {
        Instantiation state = Instantiation::Unsupported;
        if (checked.failure().why == Failure::Diagnosed)
            state = Instantiation::Diagnosed;
        published.instantiation(c, state);
        return checked.failure();
    }
    published.instantiation(c, Instantiation::Defined);
    return done;
}

Checked
TemplateRules::instantiate_class(Template of, Class pattern, Class made,
                                 CheckedSpan<const TemplateArgument> arguments)
{
    if (context.instantiation_depth >= instantiation_limit)
        return context.ill_formed(pattern.where(), "temp.inst",
                                  "recursive template instantiation "
                                  "exceeded maximum depth of 1024");
    Restore<uint32_t> deeper(context.instantiation_depth,
                             context.instantiation_depth + 1);
    /* [temp.inst]/3: a friend's declaration is instantiated with the
       class (not yet) */
    if (pattern.first_friend())
        return context.not_yet(pattern.where(), "temp.friend",
                               "a friend function of a class template "
                               "instantiated");
    Substitution substitution(context, pattern.where(), of.depth(), arguments);
    (void)enclose(of, substitution);
    substitution.current_instantiation(pattern, made);
    /* [class.derived]/2: the bases, substituted */
    for (BaseClass base : pattern.bases()) {
        auto type_substituted = substitution.type(Type::of_class(base.base));
        if (!type_substituted)
            return type_substituted.failure();
        Optional<Type> type = *type_substituted;
        if (!type || !type->as_class())
            return context.not_yet(base.where, "temp.inst",
                                   "a dependent base class");
        context.add_base(made, *type->as_class(), base.access, base.where);
    }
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
        if (Checked defined = define(*destructor); !defined)
            return defined.failure();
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
            FunctionWriter(context, declared).static_member();
        if (member.name().is_destructor())
            FunctionWriter(context, declared).destructor_of(made);
        else if (function->is_constructor())
            FunctionWriter(context, declared).constructor_of(made);
        if (function->is_defaulted())
            FunctionWriter(context, declared).defaulted_in(made);
        if (function->is_deleted())
            FunctionWriter(context, declared).deleted();
        /* [temp.inst]/4: defined where it is used, as an inline function
           is */
        FunctionWriter(context, declared).mark_inline();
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
        if (t->templated() == DeclarationKind::Class && t->pattern()) {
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
            FunctionWriter(context, declared).static_member();
        FunctionWriter(context, declared).mark_inline();
        context.instantiated_from(declared, pattern);
        Template made_template =
            context.declare_member_template(at, member.name(), *t, declared);
        context.member_accessed(made_template, member.member_access(),
                                member.access_written());
        context.instantiated_from(made_template, member);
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
