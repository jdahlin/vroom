/*
 * variable-template.cpp: [temp.pre]/3 variable templates and static data
 * member templates: their declarations, partial specializations
 * ([temp.class.spec]), explicit specializations ([temp.expl.spec]) and
 * explicit instantiations ([temp.explicit]), and the specializations made
 * of them ([temp.inst]/7).
 */
#include "../declaration/declarations.h"
#include "../initialization/initialization.h"
#include "specializations.h"
#include "template-declaration.h"
#include "unexpanded-packs.h"
#include "../../context/expression-nodes.h"
#include "../../context/specializations.h"
#include "port/stack-guard.h"
#include "templates.h"
#include "../declaration/placeholder-deduction.h"
#include "variable-template.h"
#include "../declaration/variables.h"

namespace cplusplus::sema2
{

/* the type `meaning` declares, complete where its definition needs it
   ([basic.def]/5) and const of a constexpr one ([dcl.constexpr]/10) */
Checked VariableTemplateRules::template_variable_type(
    const DeclaratorMeaning &meaning, const DeclSpecifiers &specifiers,
    bool initialized, bool defines, Type &type)
{
    type = meaning.type;
    if (defines)
        if (Checked made = TemplateRules(context).complete(
                type, context.location(meaning.id));
            !made)
            return made;
    if ((defines || type.is_void()) && !type.is_complete() &&
        !type.is_dependent() && !(initialized && type.as_array()))
        return VariableRules(rules).incomplete_variable(meaning.id, type);
    if (specifiers.constexpr_.kind == ConstexprKind::Constexpr &&
        !type.as_reference())
        type = context.qualified(type, {.const_ = true});
    return VariableRules(rules).constexpr_variable(
        meaning.id, type, specifiers.constexpr_, initialized);
}

/* the static data member template of the name in the class `members`, that is
   initialized there */
static Optional<Variable> initialized_member(Scope members, Name name)
{
    if (members.kind() != ScopeKind::Class)
        return none_value;
    auto earlier = members.find(name);
    if (!earlier || !earlier->as_template())
        return none_value;
    auto pattern = earlier->as_template()->pattern();
    if (!pattern || !pattern->as_variable() ||
        !pattern->as_variable()->initializer())
        return none_value;
    return pattern->as_variable();
}

/*
 * [temp.pre]/3: "A declaration introduced by a template declaration of a
 * variable is a variable template.  A variable template at class scope is a
 * static data member template."  The pattern is a variable of the
 * parameters' region, its initializer analysed as far as it depends on no
 * parameter, which each specialization's is substituted from.
 */
Checked VariableTemplateRules::variable_template(
    const DeclaratorMeaning &meaning, const DeclSpecifiers &specifiers,
    SyntaxElement initializer,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool member)
{
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    SyntaxElement name_written = meaning.id;
    if (syntax::is_template_id(meaning.id))
        name_written = syntax::unqualified_name(meaning.id).name;
    Name name = context.name(name_written);
    /* (an explicit specialization in a class template has no parameters) */
    if (member && !static_ && !parameters.empty())
        return context.ill_formed(meaning.id, "temp.pre",
                                  "non-static data member '{}' cannot be "
                                  "declared as a template",
                                  name);
    if (Checked checked = rules.not_member_function(specifiers); !checked)
        return checked;
    if (Checked checked = rules.not_mutable(specifiers, meaning.id); !checked)
        return checked;
    /* [dcl.meaning]/3.4: a qualified declarator-id "shall refer to a
       previously declared member of" what its qualifier names */
    if (Scope target = *context.scope().enclosing();
        !member && meaning.place.qualified && !target.find(name)) {
        EnteredScope in_target(context, target);
        return rules.no_previous_declaration(meaning, false, true);
    }
    if (place.specializes_member_template)
        TemplateDeclarationRules(rules, place)
            .storage_of_specialization(specifiers);
    if (auto owner = context.scope().enclosing()->owner();
        owner && owner->as_class() && meaning.place.qualified) {
        TemplateDeclarationRules(rules, place)
            .storage_outside_class(specifiers, *owner->as_class(),
                                   DeclarationKind::Variable);
        static_ = false;
    }
    bool constexpr_ = specifiers.constexpr_.kind != ConstexprKind::None;
    bool inline_ = static_cast<bool>(specifiers.inline_);
    /* [class.static.data]/3: a static data member's declaration in its
       class is a definition when it is inline; [dcl.pre]/11: an extern
       one's when it is initialized */
    bool imported = context.is_windows() &&
                    meaning.effects.symbol.asks(SymbolRequest::Imported);
    if (imported && static_ && !member)
        return context.ill_formed(meaning.id, "ext:microsoft_declspec",
                                  "'{}' must have external linkage when "
                                  "declared 'dllimport'",
                                  name);
    if (imported && initializer && !member)
        return context.ill_formed(meaning.id, "ext:microsoft_declspec",
                                  "definition of dllimport data");
    bool defines =
        initializer ||
        (specifiers.storage.kind != StorageClass::Extern && !imported);
    if (member)
        defines = constexpr_ || inline_;
    /* [dcl.constexpr]/1: "The constexpr specifier shall be applied only to
       the definition of a variable or variable template" */
    if (constexpr_ && !defines)
        return context.ill_formed(
            meaning.id, "dcl.constexpr",
            "constexpr variable declaration must be a definition");
    /* [depr.static.constexpr]/1: "a constexpr static data member may be
       redundantly redeclared outside the class with no initializer" */
    Optional<Variable> in_class;
    if (!member && !initializer && meaning.place.qualified)
        in_class = initialized_member(*context.scope().enclosing(), name);
    bool redundant = in_class && in_class->is_constexpr();
    defines = defines && !redundant;
    Type type = meaning.type;
    /* [dcl.type.auto.deduct]/2.2: deduced here, or by each specialization
       when the initializer is type-dependent */
    Optional<Expression> deducing_from;
    Optional<Type> deduced_later;
    DeclaratorMeaning typed = meaning;
    if (type.has_placeholder() && !type.as_deduced_class()) {
        OwnedArray<TemplateArgument> own;
        Optional<Context::DeducingSpecialization> specialization;
        if (syntax::is_template_id(meaning.id)) {
            SimpleTemplateId id(meaning.id);
            auto of = SpecializationRules(rules, place)
                          .specialized_template(id, DeclarationKind::Variable);
            if (!of)
                return of.failure();
            ScratchFrame<SyntaxElement> items(context.scratch);
            template_argument_items(id.template_id().arguments(), &items);
            ScratchFrame<TemplateArgument> arguments(context.scratch);
            if (Checked checked =
                    SpecializationRules(rules, place)
                        .specialized_arguments(*of, items, id, &arguments);
                !checked)
                return checked;
            for (TemplateArgument argument : arguments)
                own.append(argument);
            specialization = Context::DeducingSpecialization{
                .of = *of,
                .arguments = {own.data(), own.size()},
                .partial = true};
        }
        Restore<Optional<Context::DeducingSpecialization>> deducing(
            context.deducing_specialization, specialization);
        auto analysed = PlaceholderRules(context).placeholder_initializer(
            meaning.id, specifiers.placeholder, initializer);
        if (!analysed)
            return analysed.failure();
        auto deduced =
            PlaceholderRules(context).deduced_type(meaning.id, type, *analysed);
        if (!deduced)
            return deduced.failure();
        deducing_from = *analysed;
        if (deduced->completed.is_dependent())
            deduced_later = type;
        typed.type = deduced->completed;
    } else if (type.as_deduced_class()) {
        DeclSpecifiers deducing = specifiers;
        auto deduced = VariableRules(rules, {.in_class = member})
                           .deduced_class_variable(meaning.id, type, deducing,
                                                   initializer);
        if (!deduced)
            return deduced.failure();
        deducing_from = deduced->initial;
        if (deduced->replacement.as_deduced_class() ||
            deduced->replacement.is_dependent())
            deduced_later = type;
        typed.type = deduced->replacement;
    }
    if (Checked checked = template_variable_type(
            typed, specifiers, initializer || redundant, defines, type);
        !checked)
        return checked;
    if (!inline_)
        if (Checked checked =
                VariableRules(rules, {.in_class = member})
                    .in_class_initializer(meaning.id, type,
                                          specifiers.constexpr_, initializer);
            !checked)
            return checked;
    if (defines && !initializer && !member && !in_class) {
        if (Checked checked = VariableRules(rules).reference_initialized(
                meaning.id, type, false);
            !checked)
            return checked;
        if (Checked checked = VariableRules(rules).const_initialized(
                context, context.location(meaning.id), type,
                specifiers.constexpr_.kind);
            !checked)
            return checked;
    }
    Analysed<Template> declared = Failed{Failure::Diagnosed};
    if (syntax::is_template_id(meaning.id)) {
        SimpleTemplateId id(meaning.id);
        auto of = SpecializationRules(rules, place)
                      .specialized_template(id, DeclarationKind::Variable);
        if (!of)
            return of.failure();
        if (Checked checked = SpecializationRules(rules, place)
                                  .may_specialize(id.template_id().name(), *of);
            !checked)
            return checked;
        declared =
            SpecializationRules(rules, place)
                .partial_specialization(*of, id, parameters, constraints);
    } else {
        declared = TemplateDeclarationRules(rules, place)
                       .template_named(meaning.id, DeclarationKind::Variable,
                                       parameters, constraints, defines);
    }
    if (!declared)
        return declared.failure();
    declared->add_pragma_visibility(context, context.location(meaning.id));
    Optional<Variable> pattern;
    if (auto earlier = declared->pattern();
        earlier &&
        !(defines &&
          SpecializationRules(rules, place).respecializes(*declared))) {
        pattern = earlier->as_variable();
        Equivalence same =
            TemplateRules(context).equivalent(pattern->type(), type);
        if (same == Equivalence::Different &&
            !VariableRules(rules).differ_in_bound(pattern->type(), type))
            return context.ill_formed(meaning.id, "temp.over.link",
                                      "redefinition of '{}' with a different "
                                      "type: '{}' vs '{}'",
                                      name, type, pattern->type());
        if (auto array = type.as_array(); array && array->states_bound()) {
            context.complete_variable_type(*pattern, type);
            context.gains_definition(*pattern, context.location(meaning.id));
        }
        if (Checked agrees =
                same_import(context, *pattern, meaning.effects.symbol,
                            context.location(meaning.id));
            !agrees)
            return agrees;
        if (!defines)
            return done;
        if (pattern->is_defined())
            return context.ill_formed(meaning.id, "basic.def.odr",
                                      "redefinition of '{}'", name);
        if (initializer && pattern->initializer()) {
            Failed failed = context.ill_formed(
                initializer, "class.static.data",
                "static data member '{}' already has an initializer", name);
            context.note(pattern->where(), "previous initialization is here");
            return failed;
        }
        context.define_variable(*pattern, context.location(meaning.id),
                                pattern->is_inline());
    } else {
        /* [basic.scope.pdecl]/1: its initializer may name it */
        pattern = context.declare_hidden_variable(
            context.scope(), context.location(meaning.id), name, type,
            {.duration = StorageDuration::Static,
             .constexpr_ = constexpr_,
             .internal = static_ && !member,
             .defined = defines,
             .inline_ = inline_ || constexpr_,
             .constinit_ = static_cast<bool>(specifiers.constinit_),
             .thread_ = specifiers.thread_storage()});
        if (imported)
            pattern->add_symbol_attributes(
                context,
                {.requests = static_cast<uint16_t>(SymbolRequest::Imported)});
        pattern->add_advice(context, meaning.effects.symbol.advice);
        SymbolAttributes asked;
        asked.no_specializations = meaning.effects.symbol.no_specializations;
        asked.no_specializations_message =
            meaning.effects.symbol.no_specializations_message;
        if (asked.no_specializations)
            pattern->add_symbol_attributes(context, asked);
        declared->set_pattern(context, *pattern);
        if (pattern->has_internal_linkage())
            declared->mark_internal(context);
    }
    if (!initializer)
        return done;
    if (deducing_from)
        if (Checked checked = expanded(context, *deducing_from,
                                       deducing_from->where(), "initializer");
            !checked)
            return checked.failure();
    if (deduced_later) {
        context.deduced_when_instantiated(*pattern, *deduced_later);
        if (InitializationRules::is_direct(initializer))
            context.initialize_directly(*pattern);
        context.initialize_variable(*pattern, *deducing_from);
        return done;
    }
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Variable, .written = meaning.id});
    Analysed<Expression> value = Failed{Failure::Diagnosed};
    if (deducing_from)
        value = initialization.initialize_deduced(
            type, *deducing_from, InitializationRules::is_direct(initializer));
    else
        value = initialization.initialize(type, initializer);
    if (!value)
        return value.failure();
    if (Checked checked =
            expanded(context, *value, value->where(), "initializer");
        !checked)
        return checked.failure();
    context.initialize_variable(*pattern, *value);
    return done;
}

/* [temp.expl.spec]/3: "in any scope in which the corresponding primary
   template may be defined": a namespace enclosing its template's
   ([namespace.memdef]/2), or for a member its class */
Checked SpecializationRules::specialized_in_scope(Template of,
                                                  SyntaxElement name,
                                                  const char *form)
{
    const char *kind = "class";
    if (of.templated() == DeclarationKind::Variable)
        kind = "variable";
    Scope here = context.scope().outside_template_parameters();
    if (here == of.scope() ||
        (here.encloses(of.scope()) && here.kind() != ScopeKind::Class))
        return done;
    if (!of.scope().enclosing())
        return context.ill_formed(name, "temp.expl.spec",
                                  "{} template {} of '{}' must occur at global "
                                  "scope",
                                  kind, form, of.name());
    if (of.scope().kind() != ScopeKind::Class)
        return context.ill_formed(name, "temp.expl.spec",
                                  "{} template {} of '{}' not in a namespace "
                                  "enclosing '{}'",
                                  kind, form, of.name(), *of.scope().owner());
    Failed failed = context.ill_formed(
        name, "temp.expl.spec",
        "{} template {} of '{}' not in class '{}' or an enclosing namespace",
        kind, form, of.name(), *of.scope().owner());
    context.note(of.where(), "explicitly specialized declaration is here");
    return failed;
}

/* [temp.expl.spec]/1: an explicit specialization of a variable template,
   whose type and specifiers are its own */
Checked VariableTemplateRules::explicit_variable_specialization(
    const DeclaratorMeaning &meaning, const DeclSpecifiers &specifiers,
    SyntaxElement initializer)
{

    if (!syntax::is_template_id(meaning.id))
        return context.not_yet(meaning.id, "temp.expl.spec",
                               "this explicit-specialization");
    SimpleTemplateId id(meaning.id);
    auto of = SpecializationRules(rules, place)
                  .specialized_template(id, DeclarationKind::Variable);
    if (!of)
        return of.failure();
    if (Checked checked = SpecializationRules(rules, place)
                              .may_specialize(id.template_id().name(), *of);
        !checked)
        return checked;
    if (Checked counted = SpecializationRules(rules, place)
                              .template_headers(of->scope(), true, id);
        !counted)
        return counted;
    if (Checked checked =
            SpecializationRules(rules, place)
                .specialized_in_scope(*of, id.template_id().name());
        !checked)
        return checked;
    TemplateDeclarationRules(rules, place)
        .storage_of_specialization(specifiers);
    if (auto owner = of->scope().owner();
        owner && owner->as_class() && meaning.place.qualified)
        TemplateDeclarationRules(rules, place)
            .storage_outside_class(specifiers, *owner->as_class(),
                                   DeclarationKind::Variable);
    if (SpecializationRules(rules, place).kept_by_class_template(*of)) {
        ScratchFrame<TemplateParameter> none_written(context.scratch);
        EnteredScope head(context,
                          context.template_parameter_scope(none_written));

        return variable_template(meaning, specifiers, initializer, none_written,
                                 {}, true);
    }
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    {
        ScratchFrame<SyntaxElement> items(context.scratch);
        template_argument_items(id.template_id().arguments(), &items);
        ScratchFrame<TemplateArgument> given(context.scratch);
        if (Checked checked =
                SpecializationRules(rules, place)
                    .specialized_arguments(*of, items, id, &given);
            !checked)
            return checked;
        for (TemplateArgument argument : given)
            if (context.is_dependent(argument))
                return context.not_yet(id, "temp.expl.spec",
                                       "an explicit specialization with a "
                                       "dependent argument");
        OwnedArray<TemplateArgument> kept;
        for (TemplateArgument argument : given)
            kept.append(argument);
        return explicit_variable(*of, {kept.data(), kept.size()}, meaning,
                                 specifiers, initializer);
    }
}

/* [class.static.data]/3: the specialization for `arguments` a class template
   keeps, not inline, has its initializer in the class */
Checked VariableTemplateRules::initialized_in_class(
    Template of, CheckedSpan<const TemplateArgument> arguments,
    SyntaxElement at)
{
    if (!Declaration(of).instantiated_from())
        return done;
    TemplateRules templates(context);
    Substitution of_class(context, context.location(at));
    (void)templates.enclose(of, of_class);
    for (auto kept = of.origin().first_partial(); kept;
         kept = kept->next_partial()) {
        if (kept->parameter_count() || !kept->pattern())
            continue;
        Variable variable = *kept->pattern()->as_variable();
        if (variable.is_inline() || !variable.initializer())
            continue;
        if (!templates.specialized_for(of_class, *kept, arguments))
            continue;
        Failed failed = context.ill_formed(
            at, "class.static.data",
            "static data member '{}' already has an initializer", of.name());
        context.note(variable.where(), "previous initialization is here");
        return failed;
    }
    return done;
}

Checked VariableTemplateRules::explicit_variable(
    Template of, CheckedSpan<const TemplateArgument> arguments,
    const DeclaratorMeaning &meaning, const DeclSpecifiers &specifiers,
    SyntaxElement initializer)
{
    /* [temp.expl.spec]/15: of a static data member template, a definition
       when it is initialized */
    auto owner = of.scope().owner();
    bool defines =
        initializer || (!(owner && owner->as_class()) &&
                        specifiers.storage.kind != StorageClass::Extern);
    Type type = meaning.type;
    /* [dcl.spec.auto]: its type deduced from its own initializer */
    Optional<Expression> deducing_from;
    DeclaratorMeaning typed = meaning;
    if (type.as_deduced_class()) {
        DeclSpecifiers deducing = specifiers;
        auto deduced = VariableRules(rules).deduced_class_variable(
            meaning.id, type, deducing, initializer);
        if (!deduced)
            return deduced.failure();
        deducing_from = deduced->initial;
        typed.type = deduced->replacement;
    } else if (type.has_placeholder()) {
        Restore<Optional<Context::DeducingSpecialization>> deducing(
            context.deducing_specialization,
            Context::DeducingSpecialization{.of = of, .arguments = arguments});
        auto analysed = PlaceholderRules(context).placeholder_initializer(
            meaning.id, specifiers.placeholder, initializer);
        if (!analysed)
            return analysed.failure();
        auto deduced =
            PlaceholderRules(context).deduced_type(meaning.id, type, *analysed);
        if (!deduced)
            return deduced.failure();
        deducing_from = *analysed;
        typed.type = deduced->completed;
    }
    if (Checked checked = template_variable_type(
            typed, specifiers, static_cast<bool>(initializer), defines, type);
        !checked)
        return checked;
    Specializations published(context);
    Optional<Variable> made;
    if (auto earlier = published.find(of, arguments)) {
        made = earlier->declaration().as_variable();
        /* /7 (clang: "explicit specialization of 'v<int>' after
           instantiation") */
        if (made->explicitly() != Explicitly::Specialized)
            return context.ill_formed(meaning.id, "temp.expl.spec",
                                      "explicit specialization of '{}' after "
                                      "instantiation",
                                      Declaration(*made));
        if (defines && made->is_defined())
            return context.ill_formed(meaning.id, "basic.def.odr",
                                      "redefinition of '{}'",
                                      Declaration(*made));
        if (!(made->type() == type))
            return context.ill_formed(meaning.id, "basic.link",
                                      "redefinition of '{}' with a different "
                                      "type: '{}' vs '{}'",
                                      Declaration(*made), type, made->type());
        if (!defines)
            return done;
        context.define_variable(*made, context.location(meaning.id),
                                made->is_inline());
    } else {
        if (Checked once = initialized_in_class(of, arguments, meaning.id);
            defines && !once)
            return once;
        made = context.declare_hidden_variable(
            of.scope(), context.location(meaning.id), of.name(), type,
            {.duration = StorageDuration::Static,
             .constexpr_ = specifiers.constexpr_.kind != ConstexprKind::None,
             .internal = false,
             .defined = defines,
             .inline_ = static_cast<bool>(specifiers.inline_),
             .constinit_ = static_cast<bool>(specifiers.constinit_),
             .thread_ = specifiers.thread_storage()});
        published.add(of, arguments, *made);
        published.explicitly(*made, Explicitly::Specialized);
    }
    if (Checked asked =
            VariableRules(rules).variable_effects(*made, meaning.effects);
        !asked)
        return asked;
    if (!defines)
        return done;
    Location at = context.location(meaning.id);
    if (!initializer)
        return TemplateRules(context).default_initialized(*made, at);
    InitializationRules initialization(
        context,
        {.kind = InitializedEntity::Kind::Variable, .written = meaning.id});
    Analysed<Expression> value = Failed{Failure::Diagnosed};
    if (deducing_from)
        value = initialization.initialize_deduced(
            type, *deducing_from, InitializationRules::is_direct(initializer));
    else
        value = initialization.initialize(type, initializer);
    if (!value)
        return value.failure();
    return TemplateRules(context).initialized(*made, *value, at);
}

/* [temp.explicit]/2, /4: "If the explicit instantiation is for a variable
   template specialization, the unqualified-id in the declarator shall be a
   simple-template-id" */
Checked VariableTemplateRules::explicitly_instantiated_variable(
    const DeclaratorMeaning &meaning, bool definition)
{
    SimpleTemplateId id(meaning.id);
    auto of = SpecializationRules(rules, place)
                  .specialized_template(id, DeclarationKind::Variable);
    if (!of)
        return of.failure();
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    if (Checked checked =
            SpecializationRules(rules, place)
                .specialized_arguments(*of, items, id, &arguments);
        !checked)
        return checked;
    auto made = TemplateRules(context).variable_specialization(
        *of, arguments.span(), context.location(id));
    if (!made)
        return made.failure();
    /* /4: its declared type is the specialization's (clang's message) */
    if (!(made->type() == meaning.type))
        return context.ill_formed(meaning.id, "temp.explicit",
                                  "type '{}' of explicit instantiation of '{}' "
                                  "does not match expected type '{}'",
                                  meaning.type, of->name(), made->type());
    /* /7: "if an explicit instantiation of a template appears after a
       declaration of an explicit specialization for that template, the
       explicit instantiation has no effect" */
    Explicitly wanted = Explicitly::InstantiatedElsewhere;
    if (definition)
        wanted = Explicitly::Instantiated;
    if (Checked may = TemplateDeclarationRules(rules, place)
                          .may_instantiate(id, *made, made->explicitly(),
                                           meaning.place.qualified, definition);
        !may)
        return may;
    if (made->explicitly() == Explicitly::Specialized)
        return done;
    /* /14: "An explicit instantiation declaration shall not name a
       specialization of a template with internal linkage." */
    if (!definition && made->has_internal_linkage())
        return context.ill_formed(id, "temp.explicit",
                                  "explicit instantiation declaration of "
                                  "'{}', which has internal linkage",
                                  Declaration(*made));
    Specializations(context).explicitly(*made, wanted);
    if (definition && !made->is_defined())
        return context.ill_formed(id, "temp.explicit",
                                  "explicit instantiation of undefined "
                                  "variable template '{}'",
                                  of->name());
    return done;
}

/* the instantiations around an error that its notes list, the outermost ones
   (clang's -ftemplate-backtrace-limit, which counts five from each end) */
static constexpr uint32_t backtrace_limit = 10;

/* [temp.spec]/4, [temp.inst]/7: the specialization of the variable
   template `of` for `arguments`: from the partial specialization that
   matches or the primary template, its type substituted, and its
   initializer, copy-initialized ([dcl.init]/17) */
Analysed<Variable> TemplateRules::variable_specialization(
    Template of, CheckedSpan<const TemplateArgument> arguments, Location at)
{
    OwnedArray<TemplateArgument> copied;
    for (TemplateArgument argument : arguments)
        copied.append(argument);
    CheckedSpan<const TemplateArgument> kept(copied.data(), copied.size());
    Specializations published(context);
    if (auto found = published.find(of, kept)) {
        Variable variable = *found->declaration().as_variable();
        /* (an array's definition may give it its bound) */
        Checked defined = done;
        if (variable.type().is_array_of_unknown_bound())
            defined = define_specialization(variable);
        else if (evaluated_here())
            defined = initialized_late(variable, at);
        if (!defined)
            return defined.failure();
        odr_use(variable, at);
        return variable;
    }
    if (Checked checked = constraints_hold(of, kept, at); !checked)
        return checked.failure();
    uint32_t errors = context.errors();
    auto made = instantiate_variable(of, kept, at);
    if (context.errors() != errors &&
        context.instantiation_depth < backtrace_limit) {
        /* (an error that was reported is no substitution failure) */
        Diagnostics::Reported reported(context);
        context.note(at,
                     "in instantiation of variable template specialization "
                     "'{}' requested here",
                     of.name());
    }
    if (made)
        odr_use(*made, at);
    return made;
}

/* [temp.inst]/7: "Unless a variable template specialization is an explicit
   specialization or an explicitly instantiated ... specialization, the
   variable template specialization is implicitly instantiated when it is
   referenced in a context that requires a variable definition to exist or if
   the existence of the definition affects the semantics of the program": one
   an unevaluated operand named first, `at` the place that needs it */
Checked TemplateRules::initialized_late(Variable used, Location at)
{
    if (used.instantiation() != Instantiation::Used || used.initializer() ||
        !used.specialization())
        return done;
    Checked defined = define_specialization(used);
    if (!defined && defined.failure().why == Failure::Diagnosed &&
        context.instantiation_depth < backtrace_limit)
        context.note(at,
                     "in instantiation of variable template specialization "
                     "'{}' requested here",
                     used.name());
    return defined;
}

/* ... not made yet, its arguments satisfying the constraints */
Analysed<Variable> TemplateRules::instantiate_variable(
    Template of, CheckedSpan<const TemplateArgument> written, Location at)
{
    KeptAnswer answer(context);
    Specializations published(context);
    CheckedSpan<const TemplateArgument> kept = written;
    OwnedArray<TemplateArgument> deduced;
    auto partial = instantiated_from(of, kept, at, deduced);
    /* (an error in matching one is reported; [impl.clang] takes the
       primary template then) */
    if (!partial && partial.failure().why == Failure::Diagnosed)
        partial = Optional<Template>();
    if (!partial)
        return partial.failure();
    Template from = of;
    if (*partial) {
        from = **partial;
        kept =
            CheckedSpan<const TemplateArgument>(deduced.data(), deduced.size());
    }
    Optional<Declaration> declared = from.pattern();
    if (!declared || !declared->as_variable())
        return context.not_yet(at, "temp.pre",
                               "a variable template declared without its "
                               "type");
    Variable pattern = *declared->as_variable();
    /* (its initializer may name the next specialization) */
    if (Checked room = may_nest(at); !room)
        return room.failure();
    Deeper deeper(context.instantiation_depth);
    Substitution substitution(context, pattern.where(), from.depth(), kept);
    (void)enclose(of, substitution);
    ClosureIndex closures = context.next_closure();
    Type type = pattern.type();
    Optional<Expression> converted;
    if (pattern.declared_type().has_placeholder() ||
        pattern.declared_type().as_deduced_class()) {
        EnteredScope around(context, of.scope());
        auto found = substitution.deduced(pattern);
        if (!found)
            return found.failure();
        type = found->type;
        converted = found->initializer;
    } else {
        /* [class.access]/6: of a member template, the member's to use */
        EnteredScope around(context, of.scope());
        auto type_substituted = substitution.type(pattern.type());
        if (!type_substituted)
            return type_substituted.failure();
        if (!*type_substituted)
            return invalid_type(context, at, "temp.inst",
                                "a variable template's type invalid with "
                                "its arguments");
        type = **type_substituted;
        /* [basic.types]/8: void is no object type */
        if (type.is_void())
            return incomplete_variable_type(context, pattern.where(), type);
        /* [temp.spec]/8 */
        if (type.as_function_type())
            return context.ill_formed(pattern.where(), "temp.spec",
                                      "variable instantiated with function "
                                      "type '{}'",
                                      type);
    }
    /* (substituting may have used the same specialization) */
    if (auto made = published.find(of, written))
        return *made->declaration().as_variable();
    Variable made = context.declare_hidden_variable(
        of.scope(), at, pattern.name(), type,
        {.duration = StorageDuration::Static,
         .constexpr_ = pattern.is_constexpr(),
         .internal = pattern.has_internal_linkage(),
         .defined = pattern.is_defined(),
         .inline_ = pattern.is_inline(),
         .constinit_ = pattern.is_constinit(),
         .thread_ = pattern.thread_storage()});
    published.add(of, written, made);
    answer.is(made);
    context.instantiated_from(made, pattern);
    /* (a placeholder's type is deduced from the initializer above) */
    context.closures_written_in(closures, made, 0);
    /* (a template defined after this use: [temp.point]/7) */
    if (!made.is_defined()) {
        context.used_instantiations.append(
            {.function = made.index(),
             .depth = context.instantiation_depth,
             .at = made.where()});
        if (!pattern.initializer())
            return made;
    }
    /* (what an unevaluated operand names needs no definition, nor what a
       template or a default argument does until it is used: a constant
       evaluation that reads it asks for the initializer) */
    if (!evaluated_here() && !converted && pattern.initializer() &&
        !pattern.type().as_array()) {
        published.instantiation(made, Instantiation::Used);
        return made;
    }
    Checked defined = done;
    if (converted)
        defined = initialized(made, *converted, at);
    else
        defined = initialize_instance(made, pattern, substitution, at);
    if (!defined)
        return defined.failure();
    return made;
}

/* [dcl.array]/7, [dcl.init.aggr]/9: an array of unknown bound has the bound
   its initializer gives it */
void TemplateRules::bound_given(Variable made, Expression initial)
{
    if (made.type().is_array_of_unknown_bound() && initial.type().as_array())
        context.complete_variable_type(
            made, context.qualified(initial.type(), made.type().qualifiers()));
}

/* its initializer, from the pattern's */
Checked TemplateRules::initialize_instance(Variable made, Variable pattern,
                                           Substitution &substitution,
                                           Location at)
{
    EnteredScope around(context, made.scope());
    Diagnostics::Reported outside_immediate_context(context);
    DefinitionApart apart(context);
    if (made.is_defined())
        if (Checked completed = complete(made.type(), at); !completed)
            return completed;
    Optional<Expression> initializer = pattern.initializer();
    if (!initializer) {
        if (!made.is_defined())
            return done;
        return default_initialized(made, at);
    }
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    ClosureIndex closures = context.next_closure();
    auto value = substitution.expression(*initializer);
    if (value.diagnosed())
        initialization.check_omitted_elements(made, at);
    if (!value)
        return value.failure();
    /* [abi:closure-types]: "the initializers of inline or templated
       variables" */
    context.closures_written_in(closures, made, 0);
    Expression initial = *value;
    bound_given(made, initial);
    if (!(initial.type() == made.type())) {
        auto converted = initialization.copy_initialize(made.type(), initial);
        if (!converted)
            return converted.failure();
        initial = *converted;
    }
    return initialized(made, initial, at);
}

/* [dcl.init]/12: "If no initializer is specified for an object, the object
   is default-initialized." */
Checked TemplateRules::default_initialized(Variable made, Location at)
{
    if (!made.type().element_type().as_class())
        return done;
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    auto value =
        initialization.default_initialize(SyntaxElement(), at, made.type());
    if (!value)
        return value.failure();
    Optional<Expression> initial = *value;
    if (!initial && made.is_constexpr() && !made.type().is_dependent())
        initial = Expression(new (context) ValueInitialized(at, made.type()));
    if (!initial)
        return done;
    return initialized(made, *initial, at);
}

Checked TemplateRules::initialized(Variable made, Expression value, Location at)
{
    InitializationRules initialization(
        context, {.kind = InitializedEntity::Kind::Variable, .place = at});
    bound_given(made, value);
    if (Checked checked = initialization.check_constexpr(at, made, value);
        !checked)
        return checked;
    if (Checked checked = initialization.check_constinit(at, made, value);
        !checked)
        return checked;
    context.initialize_variable(made, value);
    return done;
}

/* [temp.point]/7: the definition of a specialization used before its
   template's */
Checked TemplateRules::define_specialization(Variable used)
{
    Optional<Declaration> from = used.instantiated_from();
    bool named_only =
        used.instantiation() == Instantiation::Used && !used.initializer();
    if ((used.is_defined() && !named_only) ||
        used.explicitly() == Explicitly::Specialized || !from ||
        !used.specialization())
        return done;
    /* ([class.static.data]/4: a const member's initializer is in its class,
       where it is declared alone) */
    if (!from->is_defined() &&
        !(named_only && from->as_variable()->initializer()))
        return done;
    if (named_only)
        Specializations(context).instantiation(used, Instantiation::Defining);
    Variable pattern = *from->as_variable();
    Template of = used.specialization()->of();
    OwnedArray<TemplateArgument> kept;
    for (TemplateArgument argument : used.specialization()->arguments())
        kept.append(argument);
    OwnedArray<TemplateArgument> deduced;
    auto partial = instantiated_from(of, {kept.data(), kept.size()},
                                     used.where(), deduced);
    if (!partial)
        return partial.failure();
    Template own = of;
    CheckedSpan<const TemplateArgument> arguments(kept.data(), kept.size());
    if (*partial) {
        own = **partial;
        arguments = {deduced.data(), deduced.size()};
    }
    Substitution substitution(context, pattern.where(), own.depth(), arguments);
    (void)enclose(of, substitution);
    if (!used.is_defined() && pattern.is_defined())
        context.define_variable(used, used.where(), used.is_inline());
    /* [dcl.array]/3: the bound the definition alone states */
    if (used.type().is_array_of_unknown_bound()) {
        auto type = substitution.type(pattern.type());
        if (!type)
            return type.failure();
        if (*type)
            context.complete_variable_type(used, **type);
    }
    if (used.initializer())
        return done;
    return initialize_instance(used, pattern, substitution, used.where());
}

} // namespace cplusplus::sema2
