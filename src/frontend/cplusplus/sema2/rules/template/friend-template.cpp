/*
 * friend-template.cpp: [temp.friend] friend templates: which template a
 * friend declaration of a class (rules/class/friends.cpp) declares again,
 * and a class template's friend function templates, made for each of its
 * specializations.
 */
#include "templates.h"
#include "../basic/name-lookup.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

/* [temp.friend]/3: "When a friend declaration refers to a class template,
   all specializations of that class template, whether implicitly
   instantiated, partially specialized or explicitly specialized, are
   friends"; [namespace.memdef]/3: the lookup for an earlier declaration
   considers the classes around it and the innermost enclosing namespace,
   which else gets the template, its name found by no lookup */
void DeclarationRules::friend_class_template(
    syntax::DeclSpecifierSeq specifiers,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Optional<syntax::ElaboratedClassSpecifier> elaborated;
    for (SyntaxElement specifier : syntax::decl_specifiers(specifiers))
        /* [dcl.type.cv]/1: a cv-qualifier needs a declarator here */
        if (specifier.is_token() &&
            (specifier.keyword() == StandardKeyword::Const ||
             specifier.keyword() == StandardKeyword::Volatile)) {
            context.ill_formed(specifier, "class.friend",
                               "'const' and 'volatile' are invalid in a "
                               "friend declaration of a class");
            return;
        } else if (!specifier.is_token() &&
                   syntax::ElaboratedClassSpecifier::accepts(specifier.kind()))
            elaborated = syntax::ElaboratedClassSpecifier(specifier);
    if (!elaborated || !elaborated->identifier() ||
        elaborated->nested_name_specifier() ||
        elaborated->simple_template_id()) {
        context.not_yet(specifiers, "temp.friend",
                        "this friend template declaration");
        return;
    }
    if (Checked checked = friend_template_defaults(parameters, false); !checked)
        return;
    SyntaxElement id = elaborated->identifier();
    Name name = context.name(id);
    Scope of_class = *context.scope().enclosing();
    Class befriending = *of_class.owner()->as_class();
    Optional<Template> found;
    Scope region = of_class;
    for (Optional<Scope> s = of_class; s; s = s->enclosing()) {
        region = *s;
        for (Declaration d : context.lookup_in(region, name))
            if (auto t = d.as_template();
                t && t->templated() == DeclarationKind::Class)
                found = t;
        if (found || region.kind() == ScopeKind::Namespace)
            break;
    }
    if (!found)
        found = context.friend_template(region, name, DeclarationKind::Class);
    if (!found) {
        Template declared =
            context.declare_hidden_template(region, context.location(id), name,
                                            DeclarationKind::Class, parameters);
        declared.constrain(context, constraints);
        context.friend_templates.append(declared.index());
        context.befriend(befriending, declared);
        return;
    }
    if (same_template_head(*found, parameters) != Equivalence::Same ||
        TemplateRules(context).equivalent(found->constraints(), constraints) !=
            Equivalence::Same) {
        context.not_yet(id, "temp.over.link",
                        "a friend declaration with another template-head");
        return;
    }
    context.befriend(befriending, *found);
}

/* [temp.param]/12: "If a friend declaration specifies a default
   template-argument expression, that declaration shall be a definition
   and shall be the only declaration of the function template" */
Checked DeclarationRules::friend_template_defaults(
    const ScratchFrame<TemplateParameter> &parameters, bool definition)
{
    for (TemplateParameter parameter : parameters)
        if (parameter.default_argument && !definition)
            return context.ill_formed(parameter.where, "temp.param",
                                      "a default template argument on a "
                                      "friend template declaration");
    return done;
}

/* [temp.friend]/1: a function template of the class or namespace it names
   (of a class template's member, `friend void A<T>::f();`, not analysed
   yet) */
void DeclarationRules::qualified_friend_template(
    const DeclaratorMeaning &meaning, Scope region,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool definition, bool of_template)
{
    Class befriending = *context.scope().enclosing()->owner()->as_class();
    Name name = declared_name(meaning.id);
    if (of_template) {
        context.drop_parameters(meaning.parameters);
        context.not_yet(meaning.id, "temp.friend",
                        "a friend template naming a member in a class "
                        "template");
        return;
    }
    if (definition && region.owner()) {
        context.drop_parameters(meaning.parameters);
        context.ill_formed(meaning.id, "class.friend",
                           "friend function definition cannot be "
                           "qualified with '{}::'",
                           *region.owner());
        return;
    }
    auto found = NameLookup(context).in_scope(region, name, meaning.id);
    if (!found)
        return;
    Optional<Template> matched;
    for (Declaration d : *found) {
        auto t = d.as_template();
        if (!t || t->templated() != DeclarationKind::Function)
            continue;
        Equivalence same =
            equivalent_function_template(*t, meaning, parameters, constraints);
        if (same == Equivalence::Unknown) {
            context.drop_parameters(meaning.parameters);
            context.not_yet(meaning.id, "temp.over.link",
                            "a friend template whose signature has this "
                            "dependent expression");
            return;
        }
        if (same == Equivalence::Same)
            matched = t;
    }
    context.drop_parameters(meaning.parameters);
    EnteredScope in(context, region);
    if (matched)
        context.befriend(befriending, *matched);
    else
        (void)unmatched_friend(meaning.id, name);
}

/* [temp.friend]/1: a friend function template: the template of the
   innermost enclosing namespace it declares again, or a new one there that
   only argument-dependent lookup finds ([namespace.memdef]/3); of a class
   template, one for each of its specializations (TemplateRules::
   instantiate_friend_template), recorded with the class template */
Optional<MemberFunctionBody> DeclarationRules::friend_function_template(
    const DeclaratorMeaning &meaning, Optional<Scope> region,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, const DeclSpecifiers &specifiers,
    bool definition)
{
    Class befriending = *context.scope().enclosing()->owner()->as_class();
    Scope target = *context.scope().enclosing();
    while (target.kind() != ScopeKind::Namespace)
        target = *target.enclosing();
    bool of_template = !parameters.empty() && parameters[0].position.depth != 0;
    if (Checked checked = friend_template_defaults(parameters, definition);
        !checked) {
        context.drop_parameters(meaning.parameters);
        return none_value;
    }
    if (region) {
        qualified_friend_template(meaning, *region, parameters, constraints,
                                  definition, of_template);
        return none_value;
    }
    /* [temp.friend]/9: one whose constraint depends on the enclosing
       template's parameters is another template for each specialization,
       a member-like one: not told apart yet */
    if (of_template && constraints.joined) {
        context.drop_parameters(meaning.parameters);
        context.not_yet(meaning.id, "temp.friend",
                        "a constrained friend template of a class template");
        return none_value;
    }
    Optional<Template> declared;
    if (of_template) {
        declared = context.declare_hidden_template(
            target, context.location(meaning.id), declared_name(meaning.id),
            DeclarationKind::Function, parameters);
        context.redeclare_template(*declared, parameters, definition);
        context.collecting_obligations = false;
        context.set_obligations(*declared);
    } else {
        auto named = function_template_named(meaning, parameters, constraints,
                                             definition, target);
        if (!named) {
            context.drop_parameters(meaning.parameters);
            return none_value;
        }
        declared = *named;
    }
    bool first = !declared->pattern();
    Function pattern = function_pattern(*declared, meaning,
                                        specifiers.constexpr_.kind, definition);
    if (first)
        pattern.mark_befriended_pattern(context);
    context.befriend(befriending, *declared);
    if (!definition)
        return none_value;
    pattern.mark_inline(context);
    return MemberFunctionBody{.function = pattern,
                              .parameters = meaning.parameters,
                              .body = syntax::FunctionBody()};
}

/* [temp.friend]/1: the friend function template of a class template, with
   the arguments of its specialization `made`: another declaration of a
   template of the namespace, or one of its own; [temp.inst]/3: the
   definition where a specialization of it is used */
Checked TemplateRules::instantiate_friend_template(Substitution &substitution,
                                                   Template friend_, Class made)
{
    Function pattern = *friend_.pattern()->as_function();
    auto returns = substitution.type(pattern.return_type());
    if (!returns)
        return returns.failure();
    auto parameters = substitution.parameters(pattern);
    if (!parameters)
        return parameters.failure();
    if (!*returns || !*parameters)
        return context.ill_formed(friend_.where(), "temp.inst",
                                  "a friend's type invalid with the "
                                  "template's arguments");
    Scope region = friend_.scope();
    Function function = context.declare_hidden_function(
        region, friend_.where(), friend_.name(), **returns, **parameters,
        pattern.constexpr_kind());
    if (pattern.is_inline())
        function.mark_inline(context);
    function.mark_friend_of_instance(context, made);
    context.instantiated_from(function, pattern);
    Template declared =
        context.declare_friend_template_instance(region, friend_, function);
    if (Checked own = member_parameters(substitution, declared); !own)
        return own;
    context.instantiated_from(declared, friend_);
    ScratchFrame<Template> others(context.scratch);
    for (Declaration d : context.lookup_in(region, friend_.name()))
        if (auto t = d.as_template();
            t && t->templated() == DeclarationKind::Function)
            others.append(*t);
    for (DeclarationIndex i : context.friend_templates) {
        Template t = *context.declaration(i).as_template();
        if (t.is_hidden() && t.name() == friend_.name() &&
            t.scope() == region && t.templated() == DeclarationKind::Function)
            others.append(t);
    }
    Optional<Template> earlier;
    for (Template t : others) {
        Equivalence same = equivalent(t, declared);
        if (same == Equivalence::Unknown)
            return context.not_yet(friend_.where(), "temp.over.link",
                                   "a friend function template whose "
                                   "signature has this dependent expression");
        if (same == Equivalence::Same)
            earlier = t;
    }
    if (!earlier) {
        context.friend_templates.append(declared.index());
        context.befriend(made, declared);
        return done;
    }
    context.befriend(made, *earlier);
    if (!friend_.is_defined())
        return done;
    /* [basic.def.odr]/1 */
    if (earlier->is_defined() || !(earlier->definition() == *earlier)) {
        Failed failed =
            context.ill_formed(friend_.where(), "basic.def.odr",
                               "redefinition of '{}'", friend_.name());
        context.note(earlier->where(), "previous definition is here");
        return failed;
    }
    earlier->define_by(context, declared);
    return done;
}

} // namespace cplusplus::sema2
