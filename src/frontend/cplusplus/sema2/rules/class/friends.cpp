/*
 * friends.cpp: [class.friend] Friends: a class's friend declarations of
 * classes and functions, and [namespace.memdef]/3's functions a friend
 * declaration first declares.
 */
#include "../declaration/declarations.h"
#include "../basic/name-lookup.h"
#include "access.h"

namespace cplusplus::sema2
{

/* [namespace.memdef]/3: "the innermost enclosing namespace" of the class
   being defined; [class.friend]/11: of a local class, "the innermost
   enclosing non-class scope" */
static Scope befriended_scope(Scope region)
{
    while (region.kind() != ScopeKind::Namespace && !region.is_block())
        region = *region.enclosing();
    return region;
}

static const char *storage_class_spelling(StorageClass kind)
{
    switch (kind) {
    case StorageClass::Static:
        return "static";
    case StorageClass::Extern:
        return "extern";
    case StorageClass::Mutable:
        return "mutable";
    case StorageClass::None:
        break;
    }
    return "";
}

/* [class.friend]/3: "If the type specifier in a friend declaration
   designates a (possibly cv-qualified) class type, that class is declared
   as a friend; otherwise, the friend declaration is ignored"; /8: "No
   storage-class-specifier shall appear in the decl-specifier-seq of a
   friend declaration" (clang: of a function, virtual neither) */
void DeclarationRules::friend_declaration(
    syntax::MemberSimpleDeclaration written, Type type,
    const DeclSpecifiers &flags, const ScratchFrame<SyntaxElement> &declarators)
{
    Class befriending = *context.scope().owner()->as_class();
    if (flags.storage.kind != StorageClass::None) {
        context.ill_formed(flags.storage.at, "class.friend",
                           "'{}' is invalid in friend declarations",
                           storage_class_spelling(flags.storage.kind));
        return;
    }
    bool of_type = !flags.typeless;
    for (SyntaxElement member : declarators)
        of_type = of_type || syntax::qualified_or_template_declarator_id(
                                 syntax::declarator_of_gnu(member));
    if (flags.explicit_ || (!of_type && !flags.virtual_)) {
        context.not_yet(written, "class.friend",
                        "a friend declaration without a type-specifier");
        return;
    }
    if (flags.virtual_) {
        context.ill_formed(flags.virtual_, "class.friend",
                           "'virtual' is invalid in friend declarations");
        return;
    }
    if (declarators.empty()) {
        if (auto friend_class = type.as_class())
            context.befriend(befriending, *friend_class);
        return;
    }
    for (SyntaxElement member : declarators) {
        if (!member.is_token() &&
            MemberDeclaratorWithParts::accepts(member.kind())) {
            context.not_yet(member, "class.friend",
                            "a friend declarator with an initializer, "
                            "virt-specifier or attribute");
            continue;
        }
        if (SyntaxElement id = syntax::qualified_or_template_declarator_id(
                syntax::declarator_of_gnu(member))) {
            friend_member(member, id, type, flags);
            continue;
        }
        SyntaxElement gnu = syntax::gnu_declarator(member);
        Restore<DeclaratorOf> of(declarator_of, DeclaratorOf::Friend);
        auto meaning = declarator(syntax::declarator_of_gnu(member), type);
        if (!meaning)
            continue;
        meaning = entity_attributes(context, {}, flags.effects, gnu, *meaning,
                                    AttributeSubject::Declared);
        if (!meaning)
            continue;
        /* [class.friend]/1: "A friend of a class is a function or class" */
        if (!meaning->function) {
            context.ill_formed(meaning->id, "class.friend",
                               "friends can only be classes or functions");
            continue;
        }
        auto befriended = friend_function(*meaning, befriending, flags);
        if (befriended && flags.inline_)
            Function(*befriended).mark_inline(context);
        if (befriended)
            Function(*befriended)
                .add_symbol_attributes(context, meaning->effects.symbol);
    }
}

/* [dcl.meaning]/1, in clang's words (`context.scope()`: the region named) */
Failed DeclarationRules::unmatched_friend(SyntaxElement id, Name name)
{
    DiagnosticText written;
    context.format(written, "{}", name);
    if (ConversionFunctionId conversion = syntax::conversion_declarator_id(id))
        if (auto type = conversion_type(conversion))
            context.format(written, " {}", *type);
    auto owner = context.scope().owner();
    if (!owner)
        return context.ill_formed(id, "dcl.meaning",
                                  "friend declaration of '{}' does not match "
                                  "any declaration in the global namespace",
                                  written.text());
    if (owner->as_class())
        return context.ill_formed(id, "dcl.meaning",
                                  "friend declaration of '{}' does not match "
                                  "any declaration in '{}'",
                                  written.text(), *owner);
    return context.ill_formed(id, "dcl.meaning",
                              "friend declaration of '{}' does not match any "
                              "declaration in namespace '{}'",
                              written.text(), *owner);
}

/* [class.friend]/5, [temp.friend]/1: a friend named by a qualified-id or a
   template-id: the function of the class or namespace, or the specialization
   of its function template, the declaration matches; [dcl.meaning]/1:
   declared before */
void DeclarationRules::friend_member(SyntaxElement written, SyntaxElement id,
                                     Type type, const DeclSpecifiers &flags)
{
    Class befriending = *context.scope().owner()->as_class();
    DeferredAccessCheck access(context);
    Analysed<Scope> region = befriended_scope(context.scope());
    bool of_region = QualifiedId::accepts(id.kind());
    if (of_region)
        region = declarator_qualifier(QualifiedId(id), true);
    if (!region)
        return;
    if (auto owner = region->owner())
        if (auto of = owner->as_class(); of && of->is_pattern()) {
            context.not_yet(id, "temp.friend",
                            "a friend member of a dependent class");
            return;
        }
    Restore<bool> qualified(qualified_declarator, of_region);
    Restore<bool> constructor(constructor_declarator, flags.typeless);
    SyntaxElement gnu = syntax::gnu_declarator(written);
    auto meaning = [&] {
        /* (an unqualified one's names are those of the class) */
        Context::FriendDeclarator names{.granting = context.scope(),
                                        .region = context.scope()};
        if (of_region)
            names.region = *region;
        Restore<Optional<Context::FriendDeclarator>> friend_(
            context.friend_declarator, names);
        return declarator(syntax::declarator_of_gnu(written), type);
    }();
    access.collected();
    if (meaning)
        meaning = entity_attributes(context, {}, flags.effects, gnu, *meaning,
                                    AttributeSubject::Declared);
    if (!meaning)
        return;
    if (!meaning->function) {
        context.ill_formed(meaning->id, "class.friend",
                           "friends can only be classes or functions");
        return;
    }
    ParameterList parameters = context.parameter_list(meaning->parameters);
    bool dependent = meaning->type.is_dependent();
    for (Parameter p : parameters)
        dependent = dependent || p.type.is_dependent();
    if (dependent) {
        context.drop_parameters(meaning->parameters);
        context.not_yet(id, "temp.friend",
                        "a friend of dependent type named by a qualified-id "
                        "or a template-id");
        return;
    }
    EnteredScope in(context, *region);
    SyntaxElement name = meaning->id;
    Optional<Function> chosen;
    /* [temp.friend]/1: "if the name of the friend is a qualified-id and a
       matching non-template function is found in the specified class or
       namespace, the friend declaration refers to that function" */
    if (meaning->id.is_token() ||
        meaning->id.kind() != SyntaxKind::SimpleTemplateId) {
        /* [class.friend]/7: a constructor or destructor, too */
        if (!names_typeless(*meaning)) {
            context.drop_parameters(meaning->parameters);
            context.not_yet(id, "class.friend",
                            "a friend declaration without a type-specifier");
            return;
        }
        Analysed<LookupResult> found =
            context.lookup_in(*region, declared_name(meaning->id));
        if (found->empty() && !constructor_declarator)
            found = NameLookup(context).in_scope(
                *region, declared_name(meaning->id), context.location(id));
        if (!found)
            return;
        for (Declaration d : *found)
            if (auto f = d.as_function(); f && f->parameters() == parameters &&
                                          f->return_type() == meaning->type)
                chosen = f;
    }
    /* (a destructor without one has the declared one's, [except.spec]/8) */
    if (chosen &&
        (!chosen->name().is_destructor() || parameters.noexcept_written()))
        if (Checked same =
                same_exception_specification(meaning->id, *chosen, parameters);
            !same) {
            context.drop_parameters(meaning->parameters);
            return;
        }
    if (!chosen) {
        auto named = named_specialization(*meaning, none_value, none_value);
        if (!named) {
            context.drop_parameters(meaning->parameters);
            return;
        }
        if (named->matches == 1)
            chosen = named->chosen;
    }
    context.drop_parameters(meaning->parameters);
    if (!chosen) {
        if (!name.is_token() && SimpleTemplateId::accepts(name.kind()))
            name = SimpleTemplateId(name).template_id().name();
        (void)unmatched_friend(id, declared_name(name));
        return;
    }
    if (of_region)
        context.access_from = *region;
    context.access_as = *chosen;
    context.befriend(befriending, *chosen);
    if (flags.inline_)
        Function(*chosen).mark_inline(context);
    Function(*chosen).add_symbol_attributes(context, meaning->effects.symbol);
}

void DeclarationRules::friend_class_template(
    syntax::DeclSpecifierSeq specifiers,
    const ScratchFrame<TemplateParameter> &parameters)
{
    Optional<syntax::ElaboratedClassSpecifier> elaborated;
    for (SyntaxElement specifier : syntax::decl_specifiers(specifiers))
        if (!specifier.is_token() &&
            syntax::ElaboratedClassSpecifier::accepts(specifier.kind()))
            elaborated = syntax::ElaboratedClassSpecifier(specifier);
    if (!elaborated || !elaborated->identifier() ||
        elaborated->nested_name_specifier() ||
        elaborated->simple_template_id()) {
        context.not_yet(specifiers, "temp.friend",
                        "this friend template declaration");
        return;
    }
    record_friend_template(context.name(elaborated->identifier()),
                           context.location(elaborated->identifier()),
                           DeclarationKind::Class, parameters);
}

/* [temp.friend]/1: a friend template that is no definition: its name is
   recorded, the friendship of whatever template of the namespace has it
   (Class::is_friend); no lookup finds it ([namespace.memdef]/3) */
void DeclarationRules::record_friend_template(
    Name name, Location at, DeclarationKind templated,
    const ScratchFrame<TemplateParameter> &parameters)
{
    Class befriending = *context.scope().enclosing()->owner()->as_class();
    context.befriend(befriending, context.declare_hidden_template(
                                      befriended_scope(context.scope()), at,
                                      name, templated, parameters));
}

Optional<MemberFunctionBody> DeclarationRules::friend_function_template(
    const DeclaratorMeaning &meaning, Optional<Scope> region,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, const DeclSpecifiers &specifiers,
    bool definition)
{
    Class befriending = *context.scope().enclosing()->owner()->as_class();
    Scope target = befriended_scope(context.scope());
    Name name = declared_name(meaning.id);
    /* [temp.friend]/1: a function template of the class or namespace it
       names (of a class template's member, `friend void A<T>::f();`, not
       analysed yet) */
    if (region) {
        if (befriending.scope().is_template_parameters()) {
            context.drop_parameters(meaning.parameters);
            context.not_yet(meaning.id, "temp.friend",
                            "a friend template naming a member in a class "
                            "template");
            return none_value;
        }
        if (definition && region->owner()) {
            context.drop_parameters(meaning.parameters);
            context.ill_formed(meaning.id, "class.friend",
                               "friend function definition cannot be "
                               "qualified with '{}::'",
                               *region->owner());
            return none_value;
        }
        auto found = NameLookup(context).in_scope(*region, name, meaning.id);
        if (!found)
            return none_value;
        Optional<Template> matched;
        for (Declaration d : *found) {
            auto t = d.as_template();
            if (!t || t->templated() != DeclarationKind::Function)
                continue;
            Equivalence same = equivalent_function_template(
                *t, meaning, parameters, constraints);
            if (same == Equivalence::Unknown) {
                context.drop_parameters(meaning.parameters);
                context.not_yet(meaning.id, "temp.over.link",
                                "a friend template whose signature has this "
                                "dependent expression");
                return none_value;
            }
            if (same == Equivalence::Same)
                matched = t;
        }
        context.drop_parameters(meaning.parameters);
        EnteredScope in(context, *region);
        if (matched)
            context.befriend(befriending, *matched);
        else
            (void)unmatched_friend(meaning.id, name);
        return none_value;
    }
    /* [temp.friend]/9: one whose constraint depends on the enclosing
       template's parameters must be a definition: not checked yet */
    if (!definition && constraints.joined &&
        befriending.scope().is_template_parameters()) {
        context.drop_parameters(meaning.parameters);
        context.not_yet(meaning.id, "temp.friend",
                        "a constrained friend template of a class template");
        return none_value;
    }
    if (!definition) {
        context.drop_parameters(meaning.parameters);
        record_friend_template(name, context.location(meaning.id),
                               DeclarationKind::Function, parameters);
        return none_value;
    }
    /* [temp.friend]/2: a definition: a template of the namespace, hidden
       ([namespace.memdef]/3).  One of a class template's ([temp.friend]/4)
       and one of a declared template are not analysed yet */
    Optional<FriendIndex> cursor = befriending.first_friend();
    if (befriending.scope().is_template_parameters() ||
        context.lookup_in(target, name).begin() != LookupResult().end() ||
        context.next_hidden_friend(name, cursor)) {
        context.drop_parameters(meaning.parameters);
        context.not_yet(meaning.id, "temp.friend",
                        "this friend function template definition");
        return none_value;
    }
    Template declared = context.declare_hidden_template(
        target, context.location(meaning.id), name, DeclarationKind::Function,
        parameters);
    declared.constrain(context, constraints);
    context.redeclare_template(declared, parameters, true);
    context.collecting_obligations = false;
    context.set_obligations(declared);
    Function pattern =
        function_pattern(declared, meaning, specifiers.constexpr_.kind, true);
    pattern.mark_inline(context);
    pattern.mark_befriended_pattern(context);
    context.befriend(befriending, declared);
    return MemberFunctionBody{.function = pattern,
                              .parameters = meaning.parameters,
                              .body = syntax::FunctionBody()};
}

/* [class.friend]/5: "When a friend declaration refers to an overloaded
   name or operator, only the function specified by the parameter types
   becomes a friend"; [namespace.memdef]/3: a function not declared before
   in the innermost enclosing namespace is first declared there, its name
   not introduced ([basic.lookup.argdep]/4.3 finds it); /4: with "the
   linkage of the namespace of which it is a member" */
Analysed<Function>
DeclarationRules::friend_function(const DeclaratorMeaning &meaning,
                                  Class befriending,
                                  const DeclSpecifiers &flags)
{
    SyntaxElement id = meaning.id;
    if (meaning.parameters.of_object())
        return context.ill_formed(meaning.object_cv_written, "dcl.fct",
                                  "non-member function cannot have '{}' "
                                  "qualifier",
                                  meaning.parameters.object_qualifiers());
    ParameterList parameters = context.parameter_list(meaning.parameters);
    if (Checked named = named_types(id, meaning.type, parameters); !named)
        return named.failure();
    Name name = declared_name(id);
    if (name.is_allocation())
        return context.not_yet(id, "class.free",
                               "a friend allocation function");
    if (name.is_operator())
        if (Checked checked =
                operator_function(id, name, parameters, false, false);
            !checked)
            return checked.failure();
    Scope target = befriended_scope(context.scope());
    Optional<Function> earlier;
    for (Declaration previous : context.lookup_in(target, name))
        if (auto function = previous.as_function();
            function && function->parameters() == parameters)
            earlier = function;
    if (!earlier)
        earlier = context.hidden_friend(target, name, parameters);
    if (earlier) {
        /* [over.load]/2.1: "Function declarations that differ only in the
           return type ... cannot be overloaded" */
        if (!(earlier->declared_return_type() == meaning.type)) {
            Failed failed = context.ill_formed(
                id, "over.load",
                "functions that differ only in their return type cannot be "
                "overloaded");
            context.note(earlier->where(), "previous declaration is here");
            return failed;
        }
        if (earlier->constexpr_kind() != flags.constexpr_.kind)
            return context.ill_formed(id, "dcl.constexpr",
                                      "a redeclaration that differs in "
                                      "constexpr or consteval");
        /* [basic.link]/11: the types of its declarations are identical */
        if (Checked same =
                same_exception_specification(id, *earlier, parameters);
            !same)
            return same.failure();
        context.befriend(befriending, *earlier);
        return *earlier;
    }
    /* [class.friend]/11: of a local class, "if there is no prior
       declaration, the program is ill-formed" */
    if (target.is_block())
        return context.ill_formed(id, "class.friend",
                                  "cannot define friend function in a local "
                                  "class definition");
    Function declared = context.declare_hidden_function(
        target, context.location(id), name, meaning.type, meaning.parameters,
        flags.constexpr_.kind);
    context.befriend(befriending, declared);
    return declared;
}

/* [class.friend]/3: a friend elaborated-type-specifier: the class it
   names; [namespace.memdef]/3: one it would first declare is a member of
   the innermost enclosing namespace (refused) */
Analysed<Class>
DeclarationRules::friend_class(syntax::ElaboratedClassSpecifier written)
{
    if (written.attribute_specifier_seq())
        return context.not_yet(written, "dcl.type.elab",
                               "this elaborated-type-specifier");
    auto key = ClassKey::Struct;
    if (syntax::class_key(written).keyword() == StandardKeyword::Class)
        key = ClassKey::Class;
    else if (syntax::class_key(written).keyword() == StandardKeyword::Union)
        key = ClassKey::Union;
    /* (a qualified name or a template-id names a class declared before) */
    if (written.nested_name_specifier() || written.simple_template_id()) {
        /* (its arguments may name the class being defined, whose
           specialization's default arguments wait for it) */
        for (Optional<Scope> s = context.scope(); s; s = s->enclosing())
            if (written.simple_template_id() && s->is_template_parameters())
                return context.not_yet(written, "temp.friend",
                                       "a friend template-id in a template");
        auto found = elaborated_class_found(written, key);
        if (!found)
            return found.failure();
        if (!(*found)->as_class())
            return context.not_yet(written, "temp.friend",
                                   "a friend class of dependent type");
        return *(*found)->as_class();
    }
    Name name = context.name(written.identifier());
    /* [namespace.memdef]/3: "the lookup to determine whether the entity
       has been previously declared shall not consider any scopes outside
       the innermost enclosing namespace" */
    Scope target = befriended_scope(context.scope());
    auto looked_up =
        NameLookup(context, LookupFor::Type)
            .unqualified_within(target, name, written.identifier());
    if (!looked_up)
        return looked_up.failure();
    if (auto found = looked_up->first())
        if (auto named = found->as_class()) {
            /* [dcl.type.elab]/3: the class-key agrees with the class's
               (refused: a union named by struct or class) */
            if ((syntax::class_key(written).keyword() ==
                 StandardKeyword::Union) != (named->key() == ClassKey::Union))
                return context.not_yet(written, "dcl.type.elab",
                                       "a friend whose class-key does not "
                                       "agree with the class's");
            return *named;
        }
    /* [namespace.memdef]/3: first declared, a member of the namespace
       (one declared before, hidden, again) */
    Class befriending = *context.scope().owner()->as_class();
    Optional<Class> declared = target.hidden_class(name);
    if (!declared)
        declared = context.declare_hidden_class(
            target, context.location(written.identifier()), name, key);
    context.befriend(befriending, *declared);
    return *declared;
}

} // namespace cplusplus::sema2
