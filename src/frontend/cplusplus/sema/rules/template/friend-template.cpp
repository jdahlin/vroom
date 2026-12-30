/*
 * friend-template.cpp: [temp.friend] friend templates: which template a
 * friend declaration of a class (rules/class/friends.cpp) declares again,
 * and a class template's friend function templates, made for each of its
 * specializations.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_class;
import :rules_declaration;
import :rules_template;
import :context;
import :rules_basic;

extern "C++" {

namespace cplusplus::sema
{

static Checked
friend_template_defaults(Context &context,
                         const ScratchFrame<TemplateParameter> &parameters,
                         bool definition);

/* [temp.param]/14: the first of a friend declaration's parameters that needs
   a default template-argument, one before it having one */
static Optional<Location>
missing_default(const ScratchFrame<TemplateParameter> &parameters)
{
    bool defaulted = false;
    for (TemplateParameter parameter : parameters) {
        if (defaulted && !parameter.default_argument && !parameter.pack)
            return parameter.where;
        defaulted = defaulted || parameter.default_argument;
    }
    return none_value;
}

/* [temp.friend]/3: "When a friend declaration refers to a class template,
   all specializations of that class template, whether implicitly
   instantiated, partially specialized or explicitly specialized, are
   friends"; [namespace.memdef]/3: the lookup for an earlier declaration
   considers the classes around it and the innermost enclosing namespace,
   which else gets the template, its name found by no lookup */
void FriendRules::friend_class_template(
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
    /* [temp.friend]/7: "Friend declarations shall not declare partial
       specializations" */
    if (elaborated && elaborated->simple_template_id()) {
        if (elaborated->nested_name_specifier()) {
            auto named =
                qualifier(context, elaborated->nested_name_specifier(), false);
            if (!named)
                return;
            if (named->dependent && !named->dependent->as_class()) {
                unsupported_friend(*elaborated, *named->dependent, parameters,
                                   true);
                return;
            }
        }
        context.ill_formed(*elaborated, "temp.friend",
                           "partial specialization cannot be declared as a "
                           "friend");
        return;
    }
    /* [impl.clang] */
    if (!elaborated || !elaborated->identifier()) {
        context.ill_formed(specifiers, "temp.friend",
                           "friend type templates must use an elaborated type");
        return;
    }
    /* ([impl.clang]: looked at in a class template's instantiations) */
    if (!parameters.empty() && parameters[0].position.depth == 0)
        (void)friend_template_defaults(context, parameters, false);
    SyntaxElement id = elaborated->identifier();
    Name name = context.name(id);
    Scope of_class = context.scope().outside_template_parameters();
    Class befriending = *of_class.owner()->as_class();
    if (elaborated->nested_name_specifier()) {
        qualified_friend_class_template(befriending, *elaborated, parameters,
                                        constraints);
        return;
    }
    if (place.first_member_head) {
        (void)TemplateDeclarationRules(rules, place)
            .extraneous_member_head(place.first_member_head);
        return;
    }
    Optional<Template> found;
    Scope region = of_class;
    for (Optional<Scope> s = of_class; s; s = s->enclosing()) {
        region = *s;
        context.share_with_friend(region, name);
        /* (the same template whether it is found or declared here) */
        context.aside(true);
        LookupResult declared = context.declared_in(region, name);
        context.aside(false);
        for (Declaration d : declared)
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
        if (auto key = class_key(syntax::class_key(*elaborated)))
            declared.declare_key(context, *key);
        ClassRules(rules, place).note_displacement(id, declared);
        context.friend_templates.append(declared.index());
        context.befriend(befriending, declared);
        if (auto missing = missing_default(parameters))
            context.friend_defaults.append({.befriending = befriending,
                                            .declared = declared,
                                            .missing = *missing});
        return;
    }
    befriend_class_template(befriending, *found, id, parameters, constraints);
    if (auto missing = missing_default(parameters))
        context.friend_defaults.append({.befriending = befriending,
                                        .declared = *found,
                                        .missing = *missing,
                                        .declared_before = true});
}

void FriendRules::befriend_class_template(
    Class befriending, Template found, SyntaxElement id,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    /* (a friend declaration in a class template wrote its parameters below
       that template's) */
    ComparedDepths compared(context, found, parameters);
    if (TemplateDeclarationRules(rules, place)
            .same_template_head(found, parameters) != Equivalence::Same) {
        (void)TemplateDeclarationRules(rules, place)
            .other_template_head(id, found, parameters);
        return;
    }
    Equivalence same =
        TemplateRules(context).equivalent(found.constraints(), constraints);
    if (same == Equivalence::Unknown) {
        context.not_yet(id, "temp.over.link",
                        "a friend declaration whose requires-clause has this "
                        "dependent expression");
        return;
    }
    if (same == Equivalence::Different) {
        Context::OtherConstraints differ =
            TemplateDeclarationRules(rules, place)
                .other_constraints(id, found, parameters, constraints);
        if (!befriending.is_pattern()) {
            (void)TemplateDeclarationRules::constraints_differ(context, found,
                                                               differ);
            return;
        }
        /* ([impl.clang]: compared for each specialization of the class; a
           member template's with its arguments) */
        if (found.scope().kind() != ScopeKind::Class)
            context.friend_constraints.append({.befriending = befriending,
                                               .declared = found,
                                               .differ = differ});
    }
    ClassRules(rules, place).note_displacement(id, found);
    context.befriend(befriending, found);
}

/* [impl.clang] -Wunsupported-friend: the members of a dependent class
   `of` a friend template befriends are not told from others: the class has
   no access control, or, for a member class template (whose own head
   follows that of `of`'s template-id), no such friend */
void FriendRules::unsupported_friend(
    SyntaxElement at, Type of,
    const ScratchFrame<TemplateParameter> &parameters, bool is_class)
{
    UnexpandedPacks named;
    named.every = true;
    unexpanded_packs(context, of, named);
    bool own = !of.as_template_parameter() && parameters.empty();
    for (const UnexpandedPack &p : named)
        own = own || (p.parameter && !parameters.empty() &&
                      !of.as_template_parameter() &&
                      p.parameter->depth == parameters[0].position.depth);
    Class befriending =
        *context.scope().outside_template_parameters().owner()->as_class();
    if (is_class && !own) {
        context.warning(context.location(at), "unsupported-friend",
                        "dependent nested name specifier for friend template "
                        "declaration is not supported; ignoring this friend "
                        "declaration");
        return;
    }
    context.warning(context.location(at), "unsupported-friend",
                    "dependent nested name specifier for friend class "
                    "declaration is not supported; turning off access control "
                    "for '{}'",
                    Declaration(befriending).name());
    context.open_classes.append(befriending.index());
}

/* [temp.friend]/3, [dcl.type.elab]/1: a class template declared before in
   the namespace or class the qualified name is of; a member of the current
   instantiation is found in the pattern */
void FriendRules::qualified_friend_class_template(
    Class befriending, syntax::ElaboratedClassSpecifier written,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    auto named = qualifier(context, written.nested_name_specifier(), false);
    if (!named)
        return;
    Optional<QualifiedRegion> region = named->region;
    if (named->dependent) {
        auto current = named->dependent->as_class();
        if (!current) {
            unsupported_friend(written.identifier(), *named->dependent,
                               parameters, true);
            return;
        }
        region = QualifiedRegion::of_class(*current);
    }
    if (place.first_member_head) {
        (void)TemplateDeclarationRules(rules, place)
            .extraneous_member_head(place.first_member_head);
        return;
    }
    SyntaxElement id = written.identifier();
    Name name = context.name(id);
    auto found =
        QualifiedNameRules(context).lookup(*region, name, id, LookupFor::Type);
    if (!found)
        return;
    for (Declaration d : *found)
        if (auto t = d.as_template();
            t && t->templated() == DeclarationKind::Class) {
            befriend_class_template(befriending, *t, id, parameters,
                                    constraints);
            return;
        }
    context.ill_formed(id, "dcl.type.elab",
                       "no class template named '{}' for a friend "
                       "declaration to refer to",
                       name);
}

/* [temp.param]/12: "If a friend declaration specifies a default
   template-argument expression, that declaration shall be a definition
   and shall be the only declaration of the function template" */
static Checked
friend_template_defaults(Context &context,
                         const ScratchFrame<TemplateParameter> &parameters,
                         bool definition)
{
    for (TemplateParameter parameter : parameters)
        if (parameter.default_argument && !definition)
            return context.ill_formed(parameter.where, "temp.param",
                                      "default template argument not permitted "
                                      "on a friend template");
    return done;
}

/* [temp.friend]/9: whether a constraint of a friend template at `depth`
   "depends on a template parameter from an enclosing template": it names
   one, through a typedef-name too, or an enclosing class template by its
   injected-class-name.  A member of the current instantiation whose own
   type names none (S::value) does not count, [impl.clang] */
static bool names_enclosing_parameter(const Context &context,
                                      Optional<Expression> constraint,
                                      uint16_t depth)
{
    if (!constraint)
        return false;
    UnexpandedPacks named;
    named.every = true;
    named.types = true;
    unexpanded_packs(context, *constraint, named);
    bool enclosing = named.current_instantiation;
    for (const UnexpandedPack &p : named)
        enclosing = enclosing || (p.parameter && p.parameter->depth < depth);
    return enclosing;
}

/* whether the signature `meaning` declares names a parameter of a template
   around the friend declaration, above `depth` */
static bool signature_names_enclosing(const Context &context,
                                      const DeclaratorMeaning &meaning,
                                      const TemplateConstraints &constraints,
                                      uint16_t depth)
{
    UnexpandedPacks named;
    named.every = true;
    named.types = true;
    unexpanded_packs(context, meaning.type, named);
    for (Parameter parameter : context.parameter_list(meaning.parameters))
        unexpanded_packs(context, parameter.type, named);
    bool enclosing = false;
    for (const UnexpandedPack &p : named)
        enclosing = enclosing || (p.parameter && p.parameter->depth < depth);
    return enclosing ||
           names_enclosing_parameter(context, constraints.joined, depth) ||
           names_enclosing_parameter(context, meaning.trailing_requires_clause,
                                     depth);
}

/* [temp.friend]/1: a function template of the class or namespace it names,
   the same one for each specialization of a class template it is written in
   (of a dependent class's member, `friend void A<T>::f();`, not analysed
   yet) */
void FriendRules::qualified_friend_template(
    const DeclaratorMeaning &meaning, Scope region,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, ConstexprKind constexpr_,
    bool definition, bool of_template)
{
    Class befriending = *context.scope().enclosing()->owner()->as_class();
    Name name = rules.declared_name(meaning);
    /* (a member that a specialization's arguments make another: not told
       apart) */
    if (of_template &&
        signature_names_enclosing(context, meaning, constraints,
                                  parameters[0].position.depth)) {
        context.drop_parameters(meaning.parameters);
        context.not_yet(meaning.id, "temp.friend",
                        "a friend template naming a member whose signature "
                        "names a parameter of the class template");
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
        Equivalence same = TemplateDeclarationRules(rules, place)
                               .equivalent_function_template(
                                   *t, meaning, parameters, constraints);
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
    if (matched && !AccessRules(context).befriended(
                       context.location(meaning.id), *matched))
        return;
    EnteredScope in(context, region);
    if (!matched) {
        (void)unmatched_friend(meaning.id, name);
        return;
    }
    /* [dcl.constexpr]/1 */
    if (auto pattern = matched->pattern())
        if (Checked same = same_constexpr(context, meaning.id,
                                          *pattern->as_function(), constexpr_);
            !same)
            return;
    context.befriend(befriending, *matched);
}

/* [temp.friend]/1: a friend function template: the template of the
   innermost enclosing namespace it declares again, or a new one there that
   only argument-dependent lookup finds ([namespace.memdef]/3); of a class
   template, one for each of its specializations (TemplateRules::
   instantiate_friend_template), recorded with the class template */
Optional<MemberFunctionBody> FriendRules::friend_function_template(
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
    if (Checked checked =
            friend_template_defaults(context, parameters, definition);
        !checked) {
        context.drop_parameters(meaning.parameters);
        return none_value;
    }
    (void)defaults_to_the_end(context,
                              context.parameter_list(meaning.parameters));
    /* (of a namespace, with the class template's parameters in its signature:
       which of the namespace's it is, each specialization's arguments say) */
    bool of_instance = region && of_template && !definition &&
                       region->kind() == ScopeKind::Namespace &&
                       signature_names_enclosing(context, meaning, constraints,
                                                 parameters[0].position.depth);
    if (of_instance)
        target = *region;
    else if (region) {
        qualified_friend_template(meaning, *region, parameters, constraints,
                                  specifiers.constexpr_.kind, definition,
                                  of_template);
        return none_value;
    }
    /* [temp.friend]/9: "A friend function template with a constraint that
       depends on a template parameter from an enclosing template shall be a
       definition." */
    bool constrained = constraints.joined || meaning.trailing_requires_clause;
    context.share_with_friend(target, rules.declared_name(meaning));
    bool dependent = false;
    if (of_template && !definition && constrained) {
        uint16_t depth = parameters[0].position.depth;
        dependent =
            names_enclosing_parameter(context, constraints.joined, depth) ||
            names_enclosing_parameter(context, meaning.trailing_requires_clause,
                                      depth);
        /* (recovery, as clang's [impl.clang]: the declaration is then taken
           as one of the namespace's, so that no access error follows from
           this one) */
        if (dependent)
            context.ill_formed(meaning.id, "temp.friend",
                               "a friend declaration with a constraint that "
                               "depends on an enclosing template parameter "
                               "must be a definition");
    }
    if (of_template && !definition && constrained && !dependent) {
        /* one equivalent to a template declared in the namespace names
           nothing of the classes around the friend declaration */
        Optional<Template> matched;
        for (Declaration d :
             context.declared_in(target, rules.declared_name(meaning)))
            if (auto t = d.as_template();
                t && t->templated() == DeclarationKind::Function &&
                TemplateDeclarationRules(rules, place)
                        .equivalent_function_template(*t, meaning, parameters,
                                                      constraints) ==
                    Equivalence::Same)
                matched = t;
        if (matched) {
            context.drop_parameters(meaning.parameters);
            context.befriend(befriending, *matched);
            return none_value;
        }
        /* [namespace.memdef]/3: else first declared here, the namespace's,
           which argument-dependent lookup alone finds */
    }
    Optional<Template> declared;
    if (of_template) {
        declared = context.declare_hidden_template(
            target, context.location(meaning.id), rules.declared_name(meaning),
            DeclarationKind::Function, parameters);
        declared->constrain(context, constraints);
        context.redeclare_template(*declared, parameters, definition);
        context.collecting_obligations = false;
        context.set_obligations(*declared);
    } else {
        auto named =
            TemplateDeclarationRules(rules, place)
                .function_template_named(meaning, parameters, constraints,
                                         definition, target);
        if (!named) {
            context.drop_parameters(meaning.parameters);
            return none_value;
        }
        declared = *named;
    }
    bool first = !declared->pattern();
    Function pattern =
        TemplateDeclarationRules(rules, place)
            .function_pattern(*declared, meaning, specifiers.constexpr_.kind,
                              definition);
    if (first)
        pattern.mark_befriended_pattern(context);
    /* [dcl.constexpr]/1 (a recovery point: a friend all the same) */
    else
        (void)same_constexpr(context, meaning.id, pattern,
                             specifiers.constexpr_.kind);
    /* [ext:gnu_attributes]: what the friend declaration asks of the
       function's symbol, its abi_tag every declaration's */
    if (Checked same = same_abi_tag(context, pattern, meaning.effects.symbol,
                                    context.location(meaning.id));
        !same)
        return none_value;
    pattern.add_symbol_attributes(context, meaning.effects.symbol);
    context.befriend(befriending, *declared);
    if (!definition)
        return none_value;
    pattern.mark_defined_in_class(context,
                                  static_cast<bool>(specifiers.inline_));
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
        return invalid_type(context, friend_.where(), "temp.inst",
                            "a friend's type invalid with the "
                            "template's arguments");
    Scope region = friend_.scope();
    Function function = context.declare_hidden_function(
        region, friend_.where(), friend_.name(), **returns, **parameters,
        pattern.constexpr_kind());
    if (pattern.is_inline())
        function.mark_inline(context);
    /* (not a constrained one only declared, the namespace's own:
       [abi:mangling]) */
    if (friend_.is_defined() ||
        (!friend_.constraints().joined && !pattern.trailing_requires_clause()))
        function.mark_friend_of_instance(context, made);
    context.instantiated_from(function, pattern);
    Template declared =
        context.declare_friend_template_instance(region, friend_, function);
    if (Checked own = member_parameters(substitution, declared); !own)
        return own;
    context.instantiated_from(declared, friend_);
    ScratchFrame<Template> others(context.scratch);
    /* [temp.friend]/9: "Such a constrained friend function or function
       template declaration does not declare the same function or function
       template as a declaration in any other scope." */
    bool own =
        names_enclosing_parameter(context, friend_.constraints().joined,
                                  friend_.depth()) ||
        names_enclosing_parameter(context, pattern.trailing_requires_clause(),
                                  friend_.depth());
    /* (a declaration alone that depends is ill-formed, diagnosed at the
       class template; recovery as clang's [impl.clang]: every function
       template of the name is a friend, so that no access error follows) */
    if (own && !friend_.is_defined()) {
        for (Declaration d : context.declared_in(region, friend_.name()))
            if (auto t = d.as_template();
                t && t->templated() == DeclarationKind::Function)
                context.befriend(made, *t);
        return done;
    }
    if (own) {
        function.mark_friend_constraint_enclosing(context);
        /* (declared twice in the one class) */
        for (Optional<FriendIndex> next = made.first_friend(); next;)
            if (auto t = context.next_friend(next).as_template();
                t && t->name() == friend_.name() &&
                t->templated() == DeclarationKind::Function &&
                t->scope() == region)
                others.append(*t);
    } else {
        for (Declaration d : context.declared_in(region, friend_.name()))
            if (auto t = d.as_template();
                t && t->templated() == DeclarationKind::Function)
                others.append(*t);
        for (DeclarationIndex i : context.friend_templates) {
            Template t = *context.declaration(i).as_template();
            if (t.is_hidden() && t.name() == friend_.name() &&
                t.scope() == region &&
                t.templated() == DeclarationKind::Function)
                others.append(t);
        }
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
    /* [dcl.constexpr]/1 */
    if (auto before = earlier->pattern())
        if (Checked same =
                same_constexpr(context, friend_.where(), *before->as_function(),
                               pattern.constexpr_kind());
            !same)
            return same;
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

} // namespace cplusplus::sema

} // extern "C++"
