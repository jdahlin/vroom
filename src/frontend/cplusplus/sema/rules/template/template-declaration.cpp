/*
 * template-declaration.cpp: [temp.pre] template-declarations, [temp.param]
 * template parameters.
 *
 *     template-declaration:
 *         template-head declaration
 *         template-head concept-definition
 *     template-head:
 *         'template' '<' template-parameter-list '>' requires-clause_opt
 *
 * A template is declared with its parameters; the declaration it templates
 * is analysed as far as it does not depend on them (a use of a parameter
 * is refused, as every name sema cannot look up yet).  Nothing is
 * instantiated yet.
 */
module;

#include <ranges>
#include <stdint.h>
#include "common/fail.h"

module cplusplus;

import :internal;
import :rules_basic;
import :rules_class;
import :rules_declaration;
import :rules_expression;
import :rules_initialization;
import :rules_template;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* [class.access]/6: the names of a template-head are used by the template
   the declaration declares, known after it (a friend's head may name
   private members): the ones not accessible to others checked again at
   the end of the declaration */
class DeferredHeadAccess
{
  public:
    explicit DeferredHeadAccess(Context &context)
        : context(context), entity(context.used_by.entity),
          deferring(context.defer_access, true),
          /* ([temp.mem]/1: the heads of a member template defined outside
             its class are of one declaration) */
          first(context.head_access.value_or(context.deferred_access.size()))
    {
    }
    DeferredHeadAccess(const DeferredHeadAccess &) = delete;
    DeferredHeadAccess &operator=(const DeferredHeadAccess &) = delete;
    void collected()
    {
        context.defer_access = false;
        context.head_access = first;
    }
    ~DeferredHeadAccess()
    {
        context.defer_access = false;
        context.head_access = none_value;
        for (uint32_t i = first; i < context.deferred_access.size(); i++) {
            Context::DeferredAccess one = context.deferred_access[i];
            (void)AccessRules(context).accessible(one.at, one.member,
                                                  one.naming);
        }
        context.deferred_access.resize(first);
    }

  private:
    Context &context;
    Restore<Optional<Declaration>> entity;
    Restore<bool> deferring;
    uint32_t first;
};

static Checked explicitly_instantiated_of(Context &context, Declaration member,
                                          SyntaxElement at, bool definition);
static Checked explicitly_instantiated_class(Context &context, Class c,
                                             SyntaxElement at, bool definition);
static Checked explicitly_instantiated_member(Context &context, Variable v,
                                              bool definition);
static Checked template_default_arguments(Context &context,
                                          const DeclaratorMeaning &meaning,
                                          Optional<Template> earlier);
static Checked template_redeclared(Context &context, SyntaxElement id,
                                   Template declared, Function pattern,
                                   const DeclSpecifiers &specifiers,
                                   FunctionParameters parameters, bool first);

void TemplateDeclarationRules::template_declaration(
    syntax::TemplateDeclaration written)
{
    Restore<bool> collecting(context.collecting_obligations, true);
    context.obligations.clear();
    DeferredHeadAccess access(context);
    /* [dcl.fct]/18: "The template-parameter-list ... consists of" the
       head's "followed by" the invented ones, unless its heads are the
       classes' ([temp.mem]/1) */
    SyntaxElement declared = syntax::templated_declaration(written);
    if (!place.heads && declared &&
        syntax::TemplateDeclaration::accepts(declared.kind()) &&
        extraneous_head(written))
        return;
    auto clause = abbreviated_clause(declared);
    if (!clause)
        return;
    ScratchFrame<PlaceholderParameter> placeholders(context.scratch);
    if (*clause)
        TemplateParameterRules(rules).placeholder_parameters(SyntaxRef(*clause),
                                                             &placeholders);
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    /* [temp.mem]/1: a member template's head after its class template's: that
       template with those parameters is its class here too
       ([temp.dep.type]/1) */
    Restore<Optional<const TemplateHeads &>> member_heads(
        context.nesting.member_heads, context.nesting.member_heads);
    Optional<Declaration> around_defined = context.nesting.member_defined;
    Restore<Optional<Declaration>> member_defined(
        context.nesting.member_defined, around_defined);
    Restore<SyntaxElement> member_qualifier(context.nesting.member_qualifier,
                                            context.nesting.member_qualifier);
    if (place.heads) {
        context.nesting.member_heads = place.heads;
        context.nesting.member_qualifier =
            declared_qualifier(context, declared);
    }
    if (!TemplateParameterRules(rules).template_head(written.template_head(),
                                                     &parameters))
        return;
    if (!no_c_linkage(written, declared, parameters))
        return;
    bool abbreviated = !placeholders.empty();
    if (abbreviated) {
        auto of_classes = heads_of_classes(declared, parameters);
        if (!of_classes)
            return;
        abbreviated = !*of_classes;
    }
    if (abbreviated && !TemplateParameterRules(rules).invented_parameters(
                           placeholders, &parameters))
        return;
    /* [temp.local]/6: the declaration is analysed in its parameters'
       scope */
    EnteredScope in_parameters(context,
                               context.template_parameter_scope(parameters));
    if (!TemplateParameterRules(rules).default_arguments(
            written.template_head().template_parameter_list(), &parameters))
        return;
    TemplateConstraints constraints;
    if (!ConstraintRules(rules).head_constraints(written.template_head(),
                                                 parameters, constraints))
        return;
    access.collected();
    context.nesting.member_heads = none_value;
    context.nesting.member_qualifier = {};
    context.nesting.member_defined = around_defined;
    AbbreviatedHead invents{.clause = *clause,
                            .placeholders = placeholders,
                            .parameters = parameters};
    DeclarationPlace inside = place;
    inside.abbreviated = none_value;
    if (abbreviated)
        inside.abbreviated = invents;
    if (ConceptDefinition concept_ = written.concept_definition()) {
        ConstraintRules(rules).concept_definition(concept_, parameters,
                                                  constraints);
        return;
    }
    TemplateHeads own{.outer = place.heads,
                      .parameters = parameters,
                      .constraints = constraints};
    inside.heads = own;
    TemplateDeclarationRules templated(rules, inside);
    if (!abbreviated && !placeholders.empty()) {
        (void)templated.abbreviated_template(declared, *clause, placeholders);
        return;
    }
    templated.templated_declaration(declared, parameters, constraints);
}

void TemplateDeclarationRules::templated_declaration(
    SyntaxElement declaration,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    syntax::Declaration(declaration)
        .visit(Overloaded{
            [&](syntax::Declaration d) {
                if (context.after_syntax_errors && syntax::in_error(d))
                    return;
                context.not_yet(d, syntax_kind_subclause(d.kind()),
                                syntax_kind_name(d.kind()));
            },
            /* [temp.mem]/1: the class template's, then the member's */
            [&](syntax::TemplateDeclaration d) { template_declaration(d); },
            /* [temp.expl.spec]/16: "the declaration shall not explicitly
               specialize a class member template if its enclosing class
               templates are not explicitly specialized as well" */
            [&](ExplicitSpecialization d) {
                context.ill_formed(syntax::specialized_declaration(d),
                                   "temp.expl.spec",
                                   "cannot specialize (with 'template<>') a "
                                   "member of an unspecialized template");
            },
            [&](SimpleDeclaration d) {
                templated_simple_declaration(d, parameters, constraints);
            },
            [&](FunctionDefinition d) {
                templated_function_definition(d, parameters, constraints);
            },
            [&](AliasDeclaration d) {
                alias_template(d, parameters, constraints);
            },
            /* [temp.deduct.guide] */
            [&](DeductionGuide d) {
                deduction_guide(d, parameters, constraints);
            },
        });
}

/* [temp.alias]/1: "A template-declaration in which the declaration is an
   alias-declaration declares the identifier to be an alias template"; its
   type-id is the pattern each template-id substitutes into (/2) */
void TemplateDeclarationRules::alias_template(
    syntax::AliasDeclaration written,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Restore<bool> observable(context.constraint_observable, true);
    /* [temp.alias]/2: what the defining-type-id requires of the arguments
       is kept with the template, to be asked where they are known; of the
       head's, those of a default argument, asked where it is used */
    Restore<bool> collecting(context.collecting_obligations, true);
    OwnedArray<Context::Obliged> of_defaults;
    for (const Context::Obliged &o : context.obligations)
        if (o.default_of)
            of_defaults.append(o);
    context.obligations.clear();
    for (const Context::Obliged &o : of_defaults)
        context.obligations.append(o);
    if (!rules.defines_no_type(written.defining_type_id(),
                               "a type alias template"))
        return;
    AliasAlignment alias;
    context.alias_named = none_value;
    UseAdvice advice;
    auto aliased = rules.alias_type(
        written,
        {.alias = alias, .advice = advice, .deferred = place.deferred});
    if (!aliased)
        return;
    Optional<DeclarationIndex> through = context.alias_named;
    if (alias.dependent) {
        context.not_yet(written, "dcl.align",
                        "an alias template of a dependent alignment");
        return;
    }
    /* ([class.mem]/5: a member is declared once) */
    Optional<Declaration> owner = context.scope().enclosing()->owner();
    bool member = owner && owner->as_class();
    auto declared =
        template_named(written.identifier(), DeclarationKind::TypeAlias,
                       parameters, constraints, member);
    if (!declared)
        return;
    /* [temp.alias]/1, [dcl.typedef]/3: declared again as the same type */
    if (auto before = declared->pattern()) {
        Type earlier = *before->as_type_alias();
        Equivalence same = TemplateRules(context).equivalent(earlier, *aliased);
        if (same == Equivalence::Unknown)
            context.not_yet(written, "temp.over.link",
                            "a redeclaration of this alias template");
        if (same == Equivalence::Different)
            context.ill_formed(written.identifier(), "temp.alias",
                               "type alias template redefinition with "
                               "different types ('{}' vs '{}')",
                               *aliased, earlier);
        return;
    }
    Declaration pattern = context.declare_type_alias(
        context.location(written.identifier()),
        context.name(written.identifier()), *aliased);
    SymbolAttributes asked;
    asked.advice = advice;
    if (!alias)
        pattern.add_symbol_attributes(context, asked);
    if (alias) {
        asked.alias_alignment = alias.bytes;
        pattern.add_symbol_attributes(context, asked);
        rules.carry_alias(*aliased, alias);
    }
    declared->set_pattern(context, pattern);
    context.set_obligations(*declared);
    if (through)
        if (Checked checked = ClassDeduction(context).written_through(
                *declared, *context.declaration(*through).as_template());
            !checked)
            return;
}

/* [temp.mem]/1: "A template can be declared within a class or class
   template; such a template is called a member template"; of a member
   function template's definition, its body analysed with the class's
   other member functions' once the class is complete ([class.mem]/7) */
Optional<MemberFunctionBody>
TemplateDeclarationRules::member_template(syntax::TemplateDeclaration written)
{
    if (written.concept_definition()) {
        context.not_yet(written.concept_definition(), "temp.concept",
                        "a concept-definition");
        return none_value;
    }
    Restore<bool> collecting(context.collecting_obligations, true);
    context.obligations.clear();
    DeferredHeadAccess access(context);
    SyntaxElement declared = syntax::templated_declaration(written);
    auto clause = abbreviated_clause(declared);
    if (!clause)
        return none_value;
    ScratchFrame<PlaceholderParameter> placeholders(context.scratch);
    if (*clause)
        TemplateParameterRules(rules).placeholder_parameters(SyntaxRef(*clause),
                                                             &placeholders);
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    if (!TemplateParameterRules(rules).template_head(written.template_head(),
                                                     &parameters) ||
        !TemplateParameterRules(rules).invented_parameters(placeholders,
                                                           &parameters))
        return none_value;
    EnteredScope in_parameters(context,
                               context.template_parameter_scope(parameters));
    if (!TemplateParameterRules(rules).default_arguments(
            written.template_head().template_parameter_list(), &parameters))
        return none_value;
    TemplateConstraints constraints;
    if (!ConstraintRules(rules).head_constraints(written.template_head(),
                                                 parameters, constraints))
        return none_value;
    access.collected();
    AbbreviatedHead invents{.clause = *clause,
                            .placeholders = placeholders,
                            .parameters = parameters};
    DeclarationPlace inside = place;
    inside.abbreviated = none_value;
    if (!placeholders.empty())
        inside.abbreviated = invents;
    /* (a member template of a specialization of this class's template: its
       head is counted as outside a class) */
    TemplateHeads own{
        .outer = {}, .parameters = parameters, .constraints = constraints};
    if (place.specializes_member_template)
        inside.heads = own;
    TemplateDeclarationRules templated(rules, inside);
    if (syntax::TemplateDeclaration::accepts(declared.kind()))
        return templated.nested_member_template(
            written, syntax::TemplateDeclaration(declared));
    return templated.templated_member(declared, parameters, constraints);
}

/* whether `id` is the name of the class analysis is in */
bool TemplateDeclarationRules::names_class(SyntaxElement id)
{
    auto owner = context.scope().outside_template_parameters().owner();
    return id && id.is_identifier() && owner && owner->as_class() &&
           context.name(id) == owner->name();
}

/* [class.mem]/20: no member template of a class T that is not a constructor
   has the name T (clang's words): reported */
bool TemplateDeclarationRules::named_as_class(SyntaxElement id)
{
    if (!names_class(id))
        return false;
    context.ill_formed(id, "class.mem",
                       "member '{}' has the same name as its class",
                       context.name(id));
    return true;
}

Optional<MemberFunctionBody> TemplateDeclarationRules::templated_member(
    SyntaxElement declaration,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    /* [temp.mem]/1: a member class template */
    if (MemberSimpleDeclaration::accepts(declaration.kind())) {
        MemberSimpleDeclaration d(declaration);
        SyntaxElement one = d.member_declarator_list();
        if (!one)
            one = d.identifier();
        /* (a declarator takes the leading attributes with it) */
        if (one) {
            member_template_declaration(d, one, parameters, constraints);
            return none_value;
        }
        if (d.attribute_specifier_seq() || !d.decl_specifier_seq()) {
            context.not_yet(d, "temp.mem",
                            "a member template other than a member function "
                            "template's definition or a member class "
                            "template");
            return none_value;
        }
        if (syntax::has_friend_specifier(d.decl_specifier_seq())) {
            FriendRules(rules, place)
                .friend_class_template(d.decl_specifier_seq(), parameters,
                                       constraints);
            return none_value;
        }
        class_template(d.decl_specifier_seq(), parameters, constraints);
        return none_value;
    }
    if (ClangFriendTypeDeclaration::accepts(declaration.kind())) {
        FriendRules(rules, place)
            .templated_friend_types(ClangFriendTypeDeclaration(declaration),
                                    parameters);
        return none_value;
    }
    Optional<MemberFunctionBody> body;
    if (AliasDeclaration::accepts(declaration.kind()) &&
        named_as_class(AliasDeclaration(declaration).identifier()))
        return none_value;
    syntax::Declaration(declaration)
        .visit(Overloaded{
            [&](syntax::Declaration other) {
                context.not_yet(
                    other, "temp.mem",
                    "a member template other than a member function "
                    "template's definition");
            },
            [&](FunctionDefinition d) {
                body = member_function_template(d, parameters, constraints);
            },
            [&](AliasDeclaration d) {
                alias_template(d, parameters, constraints);
            },
            /* [temp.deduct.guide] */
            [&](DeductionGuide d) {
                deduction_guide(d, parameters, constraints);
            },
        });
    return body;
}

Failed TemplateDeclarationRules::extraneous_member_head(SyntaxElement head)
{
    return context.ill_formed(head, "temp.mem",
                              "extraneous template parameter list in template "
                              "specialization or out-of-line template "
                              "definition");
}

/* [temp.friend]/5: only a friend that is a member of a class template's
   specializations has more than one head in a class */
Optional<MemberFunctionBody> TemplateDeclarationRules::nested_member_template(
    syntax::TemplateDeclaration outer, syntax::TemplateDeclaration inner)
{
    DeclarationPlace inside = place;
    if (!place.first_member_head)
        inside.first_member_head = outer;
    SyntaxElement declared = syntax::templated_declaration(inner);
    syntax::DeclSpecifierSeq specifiers;
    if (MemberSimpleDeclaration::accepts(declared.kind()))
        specifiers = MemberSimpleDeclaration(declared).decl_specifier_seq();
    else if (FunctionDefinition::accepts(declared.kind()))
        specifiers = FunctionDefinition(declared).decl_specifier_seq();
    if (AliasDeclaration::accepts(declared.kind())) {
        context.ill_formed(declared, "temp.mem",
                           "extraneous template parameter list in alias "
                           "template declaration");
        return none_value;
    }
    if (!syntax::TemplateDeclaration::accepts(declared.kind()) &&
        (!specifiers || !syntax::has_friend_specifier(specifiers))) {
        (void)extraneous_member_head(inside.first_member_head);
        return none_value;
    }
    return TemplateDeclarationRules(rules, inside).member_template(inner);
}

Optional<MemberFunctionBody> TemplateDeclarationRules::member_function_template(
    FunctionDefinition d, const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    if (d.virt_specifier_seq()) {
        context.not_yet(d, "temp.mem", "this member function template");
        return none_value;
    }
    auto declared = member_function_template_declared(
        d.attribute_specifier_seq(), d.decl_specifier_seq(),
        syntax::function_declarator(d), parameters, constraints,
        d.requires_clause(), true);
    if (!declared)
        return none_value;
    if (d.function_body().defaulted()) {
        (void)FunctionDefinitionRules(rules).not_defaulted(
            d.function_body(),
            ComparisonRules::is_comparison(declared->function.name()));
        return none_value;
    }
    if (d.function_body().deleted()) {
        (void)FunctionDefinitionRules(rules).deleted_definition(
            d.function_body(), declared->function, false);
        return none_value;
    }
    keep_function_declarator(context, declared->function, d);
    return MemberFunctionBody{.function = declared->function,
                              .parameters = declared->parameters,
                              .body = d.function_body()};
}

/* [temp.mem]/1: a member function template declared without its body, or
   [temp.static]: a static data member template */
void TemplateDeclarationRules::member_template_declaration(
    MemberSimpleDeclaration d, SyntaxElement one,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    SyntaxElement initializer;
    if (!one.is_token() && MemberDeclaratorWithParts::accepts(one.kind())) {
        syntax::MemberDeclaratorParts parts =
            syntax::member_declarator_parts(MemberDeclaratorWithParts(one));
        if (parts.initializer && parts.declarator && !parts.bit_field) {
            one = parts.declarator;
            initializer = parts.initializer;
        }
    }
    (void)member_function_template_declared(
        d.attribute_specifier_seq(), d.decl_specifier_seq(), one, parameters,
        constraints, syntax::member_requires_clause(d), false, initializer);
}

Optional<MemberFunctionBody>
TemplateDeclarationRules::member_function_template_declared(
    SyntaxElement leading, syntax::DeclSpecifierSeq written_specifiers,
    SyntaxElement declarator_written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints, SyntaxElement requires_clause,
    bool definition, SyntaxElement initializer)
{
    /* [dcl.fct.def.general]/1: they appertain to the template's
       specializations, as to a function's */
    DeclSpecifiers specifiers{.attributes = leading,
                              .placeholder_allowed = true,
                              .class_template_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    if (written_specifiers)
        return_type = rules.decl_specifier_seq(
            written_specifiers, true, specifiers, {.deferred = place.deferred});
    if (!return_type)
        return none_value;
    SyntaxElement gnu = syntax::gnu_declarator(declarator_written);
    declarator_written = syntax::declarator_of_gnu(declarator_written);
    /* [dcl.meaning]/1: a friend member of a class or namespace */
    Optional<Scope> region;
    if (QualifiedId id = syntax::qualified_declarator_id(declarator_written);
        id && specifiers.friend_) {
        auto written = qualifier(context, id.nested_name_specifier(), true);
        if (!written)
            return none_value;
        if (written->dependent && !written->dependent->as_class()) {
            SyntaxElement unqualified = id.identifier();
            if (!unqualified)
                unqualified = id.unqualified_id();
            /* [class.friend]/1 */
            if (!syntax::declared_parameters(declarator_written))
                context.ill_formed(unqualified, "class.friend",
                                   "friends can only be classes or functions");
            else
                FriendRules(rules, place)
                    .unsupported_friend(unqualified, *written->dependent,
                                        parameters, false);
            return none_value;
        }
        if (place.first_member_head) {
            (void)extraneous_member_head(place.first_member_head);
            return none_value;
        }
        auto named = rules.declarator_qualifier(
            id, DeclarationRules::QualifiedOf::Friend);
        if (!named)
            return none_value;
        region = *named;
    } else if (place.first_member_head) {
        (void)extraneous_member_head(place.first_member_head);
        return none_value;
    }
    auto meaning = [&] {
        Optional<Context::FriendDeclarator> names;
        if (region)
            names = Context::FriendDeclarator{
                .granting = *context.scope().enclosing(), .region = *region};
        Restore<Optional<Context::FriendDeclarator>> friend_(
            context.friend_declarator, names);
        return rules.declarator(declarator_written, *return_type,
                                {.of = rules.declarator_of_member(specifiers),
                                 .qualified = static_cast<bool>(region),
                                 .immediate = specifiers.constexpr_.kind ==
                                              ConstexprKind::Consteval,
                                 .specifiers = specifiers.written,
                                 .template_id = true,
                                 .abbreviated = place.abbreviated,
                                 .deferred = place.deferred});
    }();
    if (!meaning || !rules.return_placeholder(specifiers, *meaning))
        return none_value;
    /* [temp.constr.decl]/3: its trailing requires-clause too */
    if (!ConstraintRules(rules).trailing_constraint(requires_clause, *meaning,
                                                    constraints))
        return none_value;
    /* [temp.pre]/3: "A declaration introduced by a template declaration of
       a variable is a variable template"; [temp.mem]: a static data member
       template */
    if (!meaning->function && !specifiers.typeless && !specifiers.typedef_ &&
        !specifiers.friend_ && !specifiers.virtual_ && !specifiers.explicit_) {
        if (named_as_class(meaning->id))
            return none_value;
        meaning = entity_attributes(context, leading, specifiers.effects, gnu,
                                    *meaning, AttributeSubject::Declared);
        if (meaning)
            (void)VariableTemplateRules(rules, place)
                .variable_template(*meaning, specifiers, initializer,
                                   parameters, constraints, true);
        return none_value;
    }
    if (initializer) {
        context.not_yet(initializer, "dcl.fct.def",
                        "an initializer of a function declarator");
        return none_value;
    }
    meaning = entity_attributes(context, leading, specifiers.effects, gnu,
                                *meaning, AttributeSubject::Function);
    if (!meaning)
        return none_value;
    /* [class.ctor]/1: a declarator of the class's name and no
       type-specifier declares a constructor */
    if (!written_specifiers)
        specifiers.typeless = true;
    if (!rules.names_typeless(specifiers.typeless, *meaning)) {
        context.not_yet(declarator_written, "temp.mem",
                        "this member function template");
        return none_value;
    }
    /* [temp.mem]/3: "A member function template shall not be virtual" */
    if (specifiers.virtual_) {
        context.ill_formed(specifiers.virtual_, "temp.mem",
                           "'virtual' cannot be specified on member function "
                           "templates");
        return none_value;
    }
    if (meaning->function && !specifiers.typeless && !specifiers.friend_ &&
        names_class(meaning->id)) {
        context.ill_formed(meaning->id, "class.ctor",
                           "constructor cannot have a return type");
        return none_value;
    }
    /* [temp.mem]/2: "A destructor shall not be a member template." */
    if (meaning->function && context.name(meaning->id).is_destructor()) {
        context.ill_formed(meaning->id, "temp.mem",
                           "a destructor shall not be a member template");
        return none_value;
    }
    /* [class.conv.fct] */
    bool conversion =
        meaning->function && context.name(meaning->id).is_conversion();
    if (conversion && !specifiers.friend_ &&
        !ConversionFunctionRules(rules).conversion_specifiers(specifiers,
                                                              meaning->id))
        return none_value;
    /* [class.static.mfct]: static, of its specializations; [class.free]/1,
       /5: an allocation or deallocation function always */
    bool static_ =
        specifiers.storage.kind == StorageClass::Static ||
        (meaning->function && context.name(meaning->id).is_allocation());
    if (specifiers.friend_ && !specifiers.typedef_ &&
        specifiers.storage.kind == StorageClass::None && meaning->function)
        return FriendRules(rules, place)
            .friend_function_template(*meaning, region, parameters, constraints,
                                      specifiers, definition);
    if (specifiers.typedef_ || specifiers.friend_ ||
        (specifiers.storage.kind != StorageClass::None && !static_) ||
        (specifiers.explicit_ && !meaning->names_constructor && !conversion) ||
        !meaning->function) {
        context.not_yet(declarator_written, "temp.mem",
                        "this member function template");
        return none_value;
    }
    /* [class.static.mfct]/2: "A static member function shall not be
       declared const, volatile, or const volatile." */
    if (static_ && meaning->parameters.of_object()) {
        context.ill_formed(meaning->object_cv_written, "class.static.mfct",
                           "static member function cannot have '{}' "
                           "qualifier",
                           meaning->parameters.object_qualifiers());
        return none_value;
    }
    if (!rules.explicit_object_member(*meaning, static_, false))
        return none_value;
    if (!static_overload_allowed(*meaning, parameters, constraints, static_))
        return none_value;
    auto declared =
        function_template_named(*meaning, parameters, constraints, definition);
    if (!declared)
        return none_value;
    bool first = !declared->pattern();
    Function pattern = function_pattern(*declared, *meaning,
                                        specifiers.constexpr_.kind, definition);
    if (!FunctionRules(rules).noreturn_declared(*meaning, leading, pattern,
                                                first))
        return none_value;
    if (definition)
        pattern.mark_inline(context);
    if (static_)
        pattern.mark_static_member(context);
    if (meaning->names_constructor && !pattern.is_constructor())
        pattern.mark_constructor_template_of(
            context, *context.scope().enclosing()->owner()->as_class());
    rules.declared_explicit(pattern, specifiers);
    keep_member_declarator(context, pattern);
    return MemberFunctionBody{.function = pattern,
                              .parameters = meaning->parameters,
                              .body = syntax::FunctionBody()};
}

/* what an explicit instantiation asks for its symbols: [ext:gnu_attributes]
   the visibility, [ext:microsoft_declspec] the import */
static void add_symbol_requests(Context &context, Declaration declared,
                                const AttributeEffects &effects)
{
    SymbolAttributes asked;
    asked.visibility = effects.symbol.visibility;
    if (effects.symbol.asks(SymbolRequest::Imported))
        asked.requests = static_cast<uint16_t>(SymbolRequest::Imported);
    if (!(asked == SymbolAttributes()))
        declared.add_symbol_attributes(context, asked);
}

/*
 * [temp.explicit]/2:
 *
 *     explicit-instantiation:
 *         'extern'_opt 'template' declaration
 *
 * "If the explicit instantiation is for a class or member class, the
 * elaborated-type-specifier in the declaration shall include a
 * simple-template-id; otherwise, the declaration shall be a
 * simple-declaration whose init-declarator-list comprises a single
 * init-declarator that does not have an initializer" (/4)
 */
Checked
TemplateDeclarationRules::explicit_instantiation(ExplicitInstantiation written)
{
    bool definition = !syntax::explicit_instantiation_declaration(written);
    Checked result = done;
    written.declaration().visit(Overloaded{
        /* [temp.explicit]/2: it has no function-body */
        [&](FunctionDefinition f) {
            result = context.ill_formed(f, "temp.explicit",
                                        "explicit template instantiation "
                                        "cannot have a definition");
        },
        [&](OpaqueEnumDeclaration e) {
            result = context.ill_formed(
                e, "temp.explicit",
                "enumerations cannot be explicitly instantiated");
        },
        [&](syntax::Declaration other) {
            result = context.not_yet(other, "temp.explicit",
                                     "this explicit-instantiation");
        },
        [&](SimpleDeclaration d) {
            SyntaxElement list = syntax::init_declarator_list(d);
            /* [temp.spec]/6: "The usual access checking rules do not apply
               to names in a declaration of an explicit instantiation or
               explicit specialization" */
            DeferredAccessCheck access(context);
            /* ([dcl.stc]/1 is not checked against the template's, as clang) */
            DeclSpecifiers specifiers{.placeholder_allowed = true,
                                      .thread_allowed = true};
            /* (a constructor's, a destructor's and a conversion function's
               have none) */
            Analysed<Type> type = Type::fundamental(FundamentalType::Void);
            if (d.decl_specifier_seq())
                type = rules.decl_specifier_seq(
                    d.decl_specifier_seq(), static_cast<bool>(list), specifiers,
                    {.explicit_instantiation = true});
            else
                specifiers.typeless = true;
            access.waived();
            if (!type) {
                result = type.failure();
                return;
            }
            /* [ext:gnu_attributes]: before the declaration as among its
               specifiers; of what they ask, the symbols' visibility */
            if (Checked checked =
                    attributes(context, d.attribute_specifier_seq(),
                               AttributeSubject::Declared, specifiers.effects);
                !checked) {
                result = checked.failure();
                return;
            }
            SymbolAttributes others =
                specifiers.effects.symbol.without_visibility();
            /* (of a class's, each member's: not analysed) */
            if (!definition && list)
                others.take_back(SymbolRequest::Imported);
            if (!(others == SymbolAttributes())) {
                result = no_effects(context, specifiers.effects);
                if (!result)
                    return;
            }
            /* /3: "An explicit instantiation shall not use a
               storage-class-specifier ... An explicit instantiation of a
               function template ... shall not use the inline, constexpr,
               or consteval specifiers" (of a variable's, the declarator
               tells) */
            if (specifiers.inline_ ||
                specifiers.constexpr_.kind == ConstexprKind::Consteval ||
                specifiers.storage.kind != StorageClass::None) {
                result = context.ill_formed(
                    d.decl_specifier_seq(), "temp.explicit",
                    "an explicit instantiation with a storage class, inline "
                    "or consteval specifier");
                return;
            }
            if (specifiers.typedef_ || specifiers.friend_ ||
                specifiers.virtual_) {
                result =
                    context.not_yet(d.decl_specifier_seq(), "temp.explicit",
                                    "an explicit instantiation with "
                                    "these specifiers");
                return;
            }
            if (!list) {
                auto c = type->as_class();
                /* [temp.explicit]/2: "a template class name": [impl.clang]
                   an enumeration is no template */
                if (type->as_enumeration()) {
                    result = context.ill_formed(
                        d, "temp.explicit",
                        "explicit instantiation of non-templated type");
                    return;
                }
                if (!c) {
                    result = context.not_yet(d, "temp.explicit",
                                             "this explicit-instantiation");
                    return;
                }
                /* (a member class of one is named qualified too) */
                bool qualified = false;
                for (SyntaxElement specifier :
                     syntax::decl_specifiers(d.decl_specifier_seq()))
                    if (!specifier.is_token() &&
                        syntax::ElaboratedClassSpecifier::accepts(
                            specifier.kind()))
                        qualified = static_cast<bool>(
                            syntax::ElaboratedClassSpecifier(specifier)
                                .nested_name_specifier());
                /* [temp.explicit]/4: a template-id's, or a member class of a
                   class template specialization */
                if (!c->specialization() &&
                    !(qualified && Declaration(*c).instantiated_from())) {
                    result = context.ill_formed(
                        d, "temp.explicit",
                        "explicit instantiation of the non-templated type "
                        "'{}'",
                        Type::of_class(*c));
                    return;
                }
                result = may_instantiate(d, *c, c->explicitly(), qualified,
                                         definition);
                if (c->explicitly() != Explicitly::Specialized)
                    add_symbol_requests(context, *c, specifiers.effects);
                if (result)
                    result = explicitly_instantiated_class(context, *c, d,
                                                           definition);
                return;
            }
            result = explicitly_instantiated_function(d, *type, specifiers,
                                                      definition);
        },
    });
    return result;
}

/* [temp.explicit]/4: in an enclosing namespace of its template, the
   template's for an unqualified name ([impl.clang]: not asked of a variable
   template's, which a using-directive may find); [temp.spec]/5.1, [temp.explicit]/14:
   defined once, and declared before */
Checked TemplateDeclarationRules::may_instantiate(SyntaxElement at,
                                                  Declaration named,
                                                  Explicitly before,
                                                  bool qualified,
                                                  bool definition)
{
    if (!context.scope().encloses(named.scope()) ||
        (!qualified && !named.as_variable() &&
         !SpecializationRules(rules, place)
              .in_namespace_of(context.scope(), named)))
        return context.ill_formed(at, "temp.explicit",
                                  "explicit instantiation of '{}' not in its "
                                  "template's namespace",
                                  named);
    if (before != Explicitly::Instantiated)
        return done;
    if (definition)
        return context.ill_formed(
            at, "temp.spec", "duplicate explicit instantiation of '{}'", named);
    return context.ill_formed(at, "temp.explicit",
                              "explicit instantiation declaration of '{}' "
                              "after its definition",
                              named);
}

/* [temp.explicit]/10, /11: `member` of an explicitly instantiated class */
static Checked explicitly_instantiated_of(Context &context, Declaration member,
                                          SyntaxElement at, bool definition)
{
    TemplateRules templates(context);
    Specializations published(context);
    /* [ext:gnu_attributes]: left implicit; a virtual one the class's
       table needs */
    if (member.asks(SymbolRequest::Excluded)) {
        auto f = member.as_function();
        if (!definition || !f || !f->is_virtual() || f->is_pure())
            return done;
        if (Checked defined = templates.define(*f); !defined)
            return defined.failure();
        return done;
    }
    if (auto e = member.as_enumeration(); e && definition)
        if (Checked made = templates.define(*e); !made)
            return made.failure();
    if (auto v = member.as_variable())
        if (Checked made =
                explicitly_instantiated_member(context, *v, definition);
            !made)
            return made.failure();
    Optional<Declaration> from = member.instantiated_from();
    /* [temp.explicit]/11: "is also an explicit instantiation of the same
       kind (declaration or definition) of each of its members" */
    if (auto nested = member.as_class();
        nested && from && from->as_class() && from->as_class()->is_defined() &&
        nested->explicitly() != Explicitly::Specialized) {
        if (Checked made =
                explicitly_instantiated_class(context, *nested, at, definition);
            !made)
            return made.failure();
        return done;
    }
    auto f = member.as_function();
    if (!f || f->explicitly() == Explicitly::Specialized)
        return done;
    /* ([basic.def.odr]/8: the class's virtual table has it) */
    if (definition && f->is_virtual() && f->is_defaulted() &&
        !f->is_deleted() && SpecialMemberRules::is_copy_member(*f))
        return SpecialMemberRules(context).define_defaulted(*f);
    if (!from || !from->as_function() ||
        (definition && !from->as_function()->body() &&
         !from->as_function()->is_defaulted_later()))
        return done;
    /* [temp.explicit]/10: "... those members that ... satisfy the
       constraints" */
    auto satisfied = templates.satisfies(*f, context.location(at));
    if (!satisfied)
        return satisfied.failure();
    if (!*satisfied)
        return done;
    if (!definition) {
        published.instantiated_elsewhere(member);
        return done;
    }
    published.explicitly(*f, Explicitly::Instantiated);
    /* (a static_assert that fails leaves the member defined) */
    uint32_t errors = context.errors();
    Checked defined = templates.define(*f);
    if (!defined || context.errors() != errors)
        context.note(context.location(at),
                     "in instantiation of member function '{}' "
                     "requested here",
                     member);
    return defined;
}

/* [temp.explicit]/5: "A definition of a class template ... shall precede an
   explicit instantiation" */
static Failed undefined_class(Context &context, Class c, SyntaxElement at)
{
    Optional<Declaration> from = Declaration(c).instantiated_from();
    auto of = Declaration(c).scope().owner();
    Failed failed{Failure::Diagnosed};
    if (from && of && of->as_class()) {
        failed = context.ill_formed(at, "temp.explicit",
                                    "explicit instantiation of undefined "
                                    "member class '{}' of class template "
                                    "'{}'",
                                    Declaration(c).name(),
                                    Type::of_class(*of->as_class()));
    } else {
        failed = context.ill_formed(at, "temp.explicit",
                                    "explicit instantiation of undefined "
                                    "template '{}'",
                                    Type::of_class(c));
        if (auto specialization = c.specialization())
            from = TemplateRules::origin(specialization->of());
    }
    if (from)
        context.note(from->where(), "explicit instantiation refers here");
    return failed;
}

/* [temp.explicit]/12: "An explicit instantiation definition that names a
   class template specialization explicitly instantiates the class
   template specialization and is an explicit instantiation definition of
   only those members that have been defined at the point of
   instantiation" */
static Checked explicitly_instantiated_class(Context &context, Class c,
                                             SyntaxElement at, bool definition)
{
    TemplateRules templates(context);
    /* [temp.explicit]/10, /12: the class instantiated first ([impl.clang]:
       by a declaration too, which other classes may be instantiated in the
       order of) */
    uint32_t errors = context.errors();
    context.explicitly_instantiated_at = context.location(at);
    Checked made = templates.complete(c);
    context.explicitly_instantiated_at = none_value;
    /* [temp.explicit]/5: "A definition of a class template ... shall
       precede an explicit instantiation of that entity unless ...
       preceded by an explicit specialization" */
    if (made && !c.is_defined() && c.explicitly() != Explicitly::Specialized)
        return undefined_class(context, c, at);
    if (context.errors() != errors)
        context.note(context.location(at),
                     "in instantiation of template class '{}' requested "
                     "here",
                     Type::of_class(c));
    if (!made)
        return made.failure();
    /* (each member's errors are its own) */
    Failures failed;
    for (Declaration member : c.members())
        failed.add(explicitly_instantiated_of(context, member, at, definition));
    /* ([basic.def.odr]/8: its virtual table is emitted, whose destructor,
       defaulted or implicit, calls those of its subobjects) */
    if (definition && c.is_defined() && c.virtual_destructor_slot())
        context.mark_constructed(c, context.location(at), ObjectUse::Destroyed);
    Specializations published(context);
    Explicitly declared = Explicitly::InstantiatedElsewhere;
    if (definition)
        declared = Explicitly::Instantiated;
    if (c.explicitly() != Explicitly::Specialized &&
        c.explicitly() != Explicitly::Instantiated)
        published.explicitly(c, declared);
    if (failed)
        return failed.failed();
    return done;
}

/* the static data member `v` with its class */
static Checked explicitly_instantiated_member(Context &context, Variable v,
                                              bool definition)
{
    Optional<Declaration> from = v.instantiated_from();
    if (!from || !from->as_variable() || !from->is_defined() ||
        v.explicitly() == Explicitly::Specialized)
        return done;
    Specializations published(context);
    if (!definition) {
        published.instantiated_elsewhere(v);
        return done;
    }
    published.explicitly(v, Explicitly::Instantiated);
    return TemplateRules(context).define(v);
}

/* [temp.explicit]/4: "If the explicit instantiation is for a function or
   member function, the unqualified-id in the declarator shall be either a
   template-id or, where all template arguments can be deduced, a
   template-name"; [temp.deduct.decl]/1: the arguments deduced from the
   declaration's type */
Checked TemplateDeclarationRules::explicitly_instantiated_function(
    SimpleDeclaration written, Type returns, const DeclSpecifiers &specifiers,
    bool definition)
{
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(syntax::init_declarator_list(written),
                             &declarators);
    if (declarators.size() != 1 ||
        syntax::init_declarator_parts(declarators[0]).initializer)
        return context.ill_formed(written, "temp.explicit",
                                  "an explicit instantiation of more than "
                                  "one declarator or with an initializer");
    SyntaxElement declarator_written =
        syntax::init_declarator_parts(declarators[0]).declarator;
    /* [temp.explicit]/4: a member named by a qualified-id is looked up
       where the nested-name-specifier nominates */
    Scope target = context.scope();
    DeferredAccessCheck access(context);
    QualifiedId qualified_id =
        syntax::qualified_declarator_id(declarator_written);
    if (qualified_id) {
        auto nominated = rules.declarator_qualifier(
            qualified_id, DeclarationRules::QualifiedOf::Instantiation);
        if (!nominated)
            return nominated.failure();
        target = *nominated;
    }
    EnteredScope entered(context, target);
    auto meaning =
        rules.declarator(declarator_written, returns,
                         {.qualified = static_cast<bool>(qualified_id),
                          .specifiers = specifiers.written,
                          .template_id = true});
    access.waived();
    if (!meaning)
        return meaning.failure();
    if (!rules.names_typeless(specifiers.typeless, *meaning))
        return context.not_yet(written, "temp.explicit",
                               "this explicit-instantiation");
    if (Checked checked = rules.return_placeholder(specifiers, *meaning);
        !checked)
        return checked.failure();
    /* /3; [dcl.constexpr]/9: "A constexpr specifier used in an object
       declaration declares the object as const" */
    if (specifiers.constexpr_.kind == ConstexprKind::Constexpr) {
        if (meaning->function)
            return context.ill_formed(specifiers.constexpr_.at, "temp.explicit",
                                      "explicit instantiation cannot be "
                                      "'constexpr'");
        DeclaratorMeaning constant = *meaning;
        constant.type = context.qualified(constant.type, {.const_ = true});
        meaning = constant;
    }
    if (!meaning->function) {
        if (syntax::is_template_id(meaning->id))
            return VariableTemplateRules(rules, place)
                .explicitly_instantiated_variable(*meaning, definition);
        context.drop_parameters(meaning->parameters);
        /* /4: a static data member of a class template */
        Optional<Variable> member;
        if (qualified_id && meaning->id.is_token())
            if (auto found = target.find(context.name(meaning->id)))
                member = found->as_variable();
        if (member && member->instantiated_from() &&
            member->type() == meaning->type) {
            add_symbol_requests(context, *member, specifiers.effects);
            if (Checked made = explicitly_instantiated_member(context, *member,
                                                              definition);
                !made)
                return made;
            /* /7: the definition "shall be present", here or later */
            if (definition && !member->is_defined() &&
                member->explicitly() != Explicitly::Specialized) {
                Specializations(context).explicitly(*member,
                                                    Explicitly::Instantiated);
                context.used_instantiations.append(
                    {.function = member->index(),
                     .at = context.location(meaning->id),
                     .required = true});
            }
            return done;
        }
        if (meaning->id.is_token())
            if (auto found = target.find(context.name(meaning->id)))
                if (auto of = found->as_template();
                    of && of->templated() == DeclarationKind::Variable) {
                    Failed failed = context.ill_formed(
                        meaning->id, "temp.explicit",
                        "explicit instantiation of '{}' must specify a "
                        "template argument list",
                        of->name());
                    context.note(Declaration(*of).where(),
                                 "explicit instantiation refers here");
                    return failed;
                }
        return context.not_yet(meaning->id, "temp.explicit",
                               "an explicit instantiation of a variable");
    }
    auto named = SpecializationRules(rules, place)
                     .named_specialization(*meaning, none_value, none_value);
    if (!named) {
        context.drop_parameters(meaning->parameters);
        return named.failure();
    }
    SyntaxElement id = named->id;
    Optional<Function> chosen = named->chosen;
    uint32_t matches = named->matches;
    Name name = named->name;
    /* (clang: "explicit instantiation of 'f' does not refer to a function
       template, variable template, member function, member class, or
       static data member") */
    if (matches != 1)
        return context.ill_formed(id, "temp.explicit",
                                  "explicit instantiation of '{}' does not "
                                  "refer to a function template, variable "
                                  "template, member function, member class, "
                                  "or static data member",
                                  name);
    if (Checked may =
            may_instantiate(id, *chosen, chosen->explicitly(),
                            static_cast<bool>(qualified_id), definition);
        !may)
        return may;
    /* [temp.expl.spec]/7: one explicitly specialized is as it is */
    if (chosen->explicitly() == Explicitly::Specialized)
        return done;
    add_symbol_requests(context, *chosen, specifiers.effects);
    /* /14: "An explicit instantiation declaration shall not name a
       specialization of a template with internal linkage." */
    if (!definition && chosen->has_internal_linkage())
        return context.ill_formed(id, "temp.explicit",
                                  "explicit instantiation declaration of "
                                  "'{}', which has internal linkage",
                                  Declaration(*chosen));
    TemplateRules templates(context);
    Specializations published(context);
    if (!definition) {
        /* /11: of one not instantiated here before */
        if (chosen->explicitly() == Explicitly::No)
            published.explicitly(*chosen, Explicitly::InstantiatedElsewhere);
        return done;
    }
    published.explicitly(*chosen, Explicitly::Instantiated);
    uint32_t errors = context.errors();
    Checked defined = templates.define(*chosen);
    if (!defined || context.errors() != errors) {
        Function(*chosen).body_failed(context);
        context.note(context.location(id),
                     "in instantiation of function template "
                     "specialization '{}' requested here",
                     Declaration(*chosen));
    }
    if (!defined)
        return defined;
    /* /7: "the definition of a function template ... or a member function
       ... of a class template shall be present", here or later */
    if (!chosen->body() && !chosen->is_deleted() && !chosen->is_defaulted())
        context.used_instantiations.append({.function = chosen->index(),
                                            .at = context.location(id),
                                            .required = true});
    return done;
}

/* [temp.param]: the position of the next parameter of the template-head
   being read: its depth the template-heads enclosing it (each a region of
   template parameters, [temp.local]/6), its index the parameters before
   it */
TemplateParameterPosition
next_template_position(Scope current,
                       const ScratchFrame<TemplateParameter> &parameters)
{
    return {.depth = current.template_levels(),
            .index = static_cast<uint16_t>(parameters.size())};
}

/*
 * [temp.param]/1:
 *
 *     template-parameter-list:
 *         template-parameter
 *         template-parameter-list ',' template-parameter
 */
Checked TemplateParameterRules::template_head(
    syntax::TemplateHead written, ScratchFrame<TemplateParameter> *parameters)
{
    for (syntax::TemplateParameter p :
         written.template_parameter_list().template_parameters())
        if (Checked checked = template_parameter(p, parameters); !checked)
            return checked.failure();
    return parameters_distinct(*parameters);
}

/* [temp.local]/6: "The name of a template-parameter shall not be
   redeclared within its scope (including nested scopes)" */
Checked TemplateParameterRules::parameters_distinct(
    const ScratchFrame<TemplateParameter> &parameters)
{
    /* (each part's errors are its own) */
    Failures failed;
    for (uint32_t i = 0; i < parameters.size(); i++) {
        TemplateParameter parameter = parameters[i];
        for (TemplateParameter earlier : std::views::take(parameters, i))
            if (parameter.name && earlier.name &&
                *parameter.name == *earlier.name) {
                failed.add(context.ill_formed(
                    parameter.where, "temp.local",
                    "redeclaration of a template parameter"));
                break;
            }
        if (!parameter.name)
            continue;
        bool renamed = false;
        for (Optional<Scope> around = context.scope().enclosing();
             around && !renamed; around = around->enclosing()) {
            if (!around->is_template_parameters())
                continue;
            renamed = around->renames_parameters();
            auto outer = around->find(*parameter.name);
            if (outer && outer->as_template_parameter()) {
                failed.add(context.ill_formed(
                    parameter.where, "temp.local",
                    "declaration of '{}' shadows template parameter",
                    *parameter.name));
                break;
            }
        }
    }
    if (failed)
        return failed.failed();
    return done;
}

/* whether `given` has the identifier `name` */
static bool names(Context &context, SyntaxElement given, Name name)
{
    ScratchFrame<SyntaxElement> tokens(context.scratch);
    syntax::tokens_of(given, &tokens);
    for (SyntaxElement token : tokens)
        if (token.is_identifier() && context.name(token) == name)
            return true;
    return false;
}

/* the scope parameter `i`'s default argument is in: [basic.scope.pdecl]/12:
   "The point of declaration for a template parameter is immediately after its
   complete template-parameter", so a default that names its own parameter or
   a later one names what is outside (template <class A = A<int>>) */
static Scope default_argument_scope(Context &context, uint32_t i,
                                    SyntaxElement given,
                                    const ScratchFrame<TemplateParameter> &all)
{
    Scope region = context.scope();
    bool named = false;
    for (TemplateParameter later : std::views::drop(all, i))
        named = named ||
                (given && later.name && names(context, given, *later.name));
    if (!named)
        return region;
    ScratchFrame<TemplateParameter> earlier(context.scratch);
    for (uint32_t k = 0; k < i; k++)
        earlier.append(all[k]);
    EnteredScope outside(context, *region.enclosing());
    return context.template_parameter_scope(earlier, region.template_levels());
}

/* the class template (or its member class) a member template is declared in,
   from the scope `at` of its parameters */
static Optional<Class> pattern_around(Scope at)
{
    Optional<Scope> region = at;
    while (region && region->kind() == ScopeKind::TemplateParameters)
        region = region->enclosing();
    if (!region || !region->owner())
        return none_value;
    auto owner = region->owner()->as_class();
    if (!owner || !owner->is_pattern())
        return none_value;
    return owner;
}

/* [temp.param]/12: "A default template-argument is a template-argument
   ([temp.arg]) specified after = in a template-parameter"; analysed here,
   in the parameters' scope, for each use to substitute the arguments
   before it into ([temp.deduct]/5) */
Checked TemplateParameterRules::default_arguments(
    TemplateParameterList written, ScratchFrame<TemplateParameter> *parameters)
{
    uint32_t i = 0;
    Failures failed;
    for (syntax::TemplateParameter p : written.template_parameters()) {
        TemplateParameter parameter = (*parameters)[i];
        uint32_t obliged = context.obligations.size();
        Checked analysed = p.visit(Overloaded{
            [&](syntax::TemplateParameter) -> Checked { return done; },
            [&](TypeParameter t) -> Checked {
                SyntaxElement given =
                    syntax::type_parameter_parts(t).default_argument;
                if (!given)
                    return done;
                if (t.template_head()) {
                    auto named =
                        TemplateArgumentRules(rules).template_template_argument(
                            given);
                    if (!named)
                        return named.failure();
                    /* [basic.scope.pdecl]/12: the parameter is not yet
                       declared in its own default: one that names it names
                       what is outside (template <... class A = A>) */
                    if (parameter.template_ &&
                        named->kind == TemplateArgumentKind::Template &&
                        named->template_index() == *parameter.template_) {
                        EnteredScope outside(context,
                                             *context.scope().enclosing());
                        named = TemplateArgumentRules(rules)
                                    .template_template_argument(given);
                        if (!named)
                            return named.failure();
                    }
                    /* (a dependent one is checked when it is used) */
                    if (named->kind ==
                        TemplateArgumentKind::DependentTemplate) {
                        parameter.default_type = named->type;
                        return done;
                    }
                    Template own = context.parameter_template(parameter);
                    if (Checked matches =
                            TemplateRules(context).template_matches(
                                own, context.named_template(*named),
                                context.location(given), {}, {});
                        !matches)
                        return matches;
                    parameter.default_template = named->template_index();
                    return done;
                }
                EnteredScope declared(
                    context,
                    default_argument_scope(context, i, given, *parameters));
                Analysed<Type> type = Failed{Failure::Diagnosed};
                if (given.is_token())
                    type = rules.simple_type_specifier(given);
                else
                    type = rules.type_id(given);
                if (!type)
                    return type.failure();
                parameter.default_type = type->stored();
                return done;
            },
            [&](ParameterDeclaration d) -> Checked {
                SyntaxElement given =
                    syntax::parameter_declaration_parts(d).default_argument;
                if (!given)
                    return done;
                /* (a constant expression: no immediate invocation of its own,
                   and evaluated where it is used) */
                EnteredScope declared(
                    context,
                    default_argument_scope(context, i, given, *parameters));
                Restore<bool> immediate(context.nesting.immediate, true);
                ClosureIndex closures = context.next_closure();
                /* ([over.over]/1.8: the parameter is a target) */
                auto value = ExpressionRules(context).operand_of_target(given);
                if (!value)
                    return value.failure();
                if (closures.precedes(context.next_closure()))
                    if (auto owner = pattern_around(context.scope()))
                        context.closures_written_in(closures, *owner, 0);
                parameter.default_value = value->index();
                return done;
            },
        });
        /* (the other default arguments all the same) */
        if (!analysed) {
            Failed failure = analysed.failure();
            if (context.stems_from_error(failure) && !context.is_trapping()) {
                parameter.default_refused = true;
                parameters->set(i, parameter);
            } else {
                failed.add(analysed);
            }
            i++;
            continue;
        }
        for (uint32_t k = obliged; k < context.obligations.size(); k++)
            context.obligations[k].default_of = i;
        parameters->set(i, parameter);
        i++;
    }
    if (failed)
        return failed.failed();
    return done;
}

/*
 * [temp.param]/1:
 *
 *     template-parameter:
 *         type-parameter
 *         parameter-declaration
 */
Checked TemplateParameterRules::template_parameter(
    syntax::TemplateParameter written,
    ScratchFrame<TemplateParameter> *parameters)
{
    return written.visit(Overloaded{
        [&](syntax::TemplateParameter p) -> Checked {
            return context.not_yet(p, syntax_kind_subclause(p.kind()),
                                   syntax_kind_name(p.kind()));
        },
        [&](TypeParameter p) { return type_parameter(p, parameters); },
        [&](ParameterDeclaration p) {
            return non_type_parameter(p, parameters);
        },
    });
}

/*
 * [temp.param]/1:
 *
 *     type-parameter:
 *         type-parameter-key '...'_opt identifier_opt
 *         type-parameter-key identifier_opt '=' type-id
 *         type-constraint '...'_opt identifier_opt
 *         type-constraint identifier_opt '=' type-id
 *         template-head type-parameter-key '...'_opt identifier_opt
 *         template-head type-parameter-key identifier_opt '=' id-expression
 *
 * the default type-id is not analysed: it may name earlier parameters
 */
Checked TemplateParameterRules::type_parameter(
    syntax::TypeParameter written, ScratchFrame<TemplateParameter> *parameters)
{
    TemplateParameter parameter{
        .kind = TemplateParameterKind::Type,
        .name = none_value,
        .where = context.location(written),
        .position = next_template_position(context.scope(), *parameters),
        .pack = false,
        .default_argument = none_value};
    syntax::TypeParameterParts parts = syntax::type_parameter_parts(written);
    parameter.pack = parts.pack;
    parameter.position.pack = parts.pack;
    if (parts.identifier) {
        parameter.name = context.name(parts.identifier);
        parameter.where = context.location(parts.identifier);
    }
    if (parts.default_argument)
        parameter.default_argument = context.location(parts.default_argument);
    if (written.template_head()) {
        parameter.kind = TemplateParameterKind::Template;
        return template_template_parameter(written, parameter, parameters);
    }
    parameters->append(parameter);
    return done;
}

static Location parameter_at(const Context &context, SyntaxElement written,
                             SyntaxElement id)
{
    if (id)
        return context.location(id);
    return context.location(written);
}

/*
 * [temp.param]/1: a non-type template-parameter is a parameter-declaration
 *
 *     parameter-declaration:
 *         attribute-specifier-seq_opt decl-specifier-seq declarator
 *         attribute-specifier-seq_opt decl-specifier-seq declarator '=' initializer-clause
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt
 *         attribute-specifier-seq_opt decl-specifier-seq abstract-declarator_opt '=' initializer-clause
 *
 * a declarator that is an identifier alone; the default argument is not
 * analysed: it may name earlier parameters
 */
Checked TemplateParameterRules::non_type_parameter(
    syntax::ParameterDeclaration written,
    ScratchFrame<TemplateParameter> *parameters)
{
    if (Checked checked = attributes(context, written.attribute_specifier_seq(),
                                     AttributeSubject::Parameter);
        !checked)
        return checked.failure();
    /* [temp.param]/6: a non-type template-parameter "shall have one of the
       following (possibly cv-qualified) types: a structural type ..."
       ([temp.param]/7: a scalar type is one): any fundamental type but
       void */
    TemplateParameterPosition position =
        next_template_position(context.scope(), *parameters);
    /* [basic.scope.pdecl]/12: "The point of declaration for a template
       parameter is immediately after its complete template-parameter":
       the earlier ones are named in its type (template <class T, T v>) */
    Scope region = context.scope();
    if (!parameters->empty())
        region = context.template_parameter_scope(*parameters);
    Analysed<Type> type = Failed{Failure::Diagnosed};
    Restore<bool> folded(context.alias_folded, false);

    /* /8: "Types shall not be defined in a template-parameter
       declaration." */
    if (Checked checked = rules.defines_no_type(written.decl_specifier_seq(),
                                                "a type specifier");
        !checked)
        return checked.failure();
    {
        EnteredScope earlier(context, region);
        /* (/6.4: "a type that contains a placeholder type") */
        DeclSpecifiers specifiers{.placeholder_allowed = true,
                                  .class_template_allowed = true,
                                  .constrains = false};
        type = rules.decl_specifier_seq(written.decl_specifier_seq(), true,
                                        specifiers);
        /* [temp.param]/8: "A storage class shall not be specified in a
           template-parameter declaration." */
        if (type && (specifiers.storage.kind != StorageClass::None ||
                     specifiers.typedef_ ||
                     specifiers.constexpr_.kind != ConstexprKind::None ||
                     specifiers.inline_))
            return context.ill_formed(written, "temp.param",
                                      "a storage class, typedef, constexpr "
                                      "or inline on a template parameter");
        if (type)
            if (Checked checked = rules.not_member_function(specifiers);
                !checked)
                return checked;
        if (type)
            if (Checked checked = rules.not_constinit(specifiers); !checked)
                return checked;
    }
    /* ([impl.clang]: one whose type is in error is an int, and the template
       is declared) */
    if (!type && type.failure().why == Failure::Diagnosed &&
        !context.is_trapping())
        type = Type::fundamental(FundamentalType::Int);
    if (!type)
        return type.failure();
    TemplateParameter parameter{.kind = TemplateParameterKind::NonType,
                                .name = none_value,
                                .where = context.location(written),
                                .position = position,
                                .pack = false,
                                .default_argument = none_value};
    syntax::ParameterDeclarationParts parts =
        syntax::parameter_declaration_parts(written);
    SyntaxElement id = parts.identifier;
    bool pack = static_cast<bool>(parts.ellipsis);
    BoundsCollector bounds(context);
    if (parts.declarator) {
        EnteredScope earlier(context, region);
        auto meaning = rules.parameter_declarator(
            parts.declarator, *type, {.trailing_placeholder = true});
        if (!meaning)
            return meaning.failure();
        type = meaning->type;
        id = meaning->id;
        /* (an abstract-pack-declarator's `...` declares no name) */
        pack = pack || meaning->pack || syntax::declares_pack(written);
    }
    /* /10: "A non-type template-parameter of type 'array of T' or of
       function type T is adjusted to be of type 'pointer to T'" */
    type = context.adjusted_parameter(*type);
    if (bounds.any_variable())
        return context.ill_formed(parameter_at(context, written, id),
                                  "temp.param",
                                  "non-type template parameter of variably "
                                  "modified type '{}'",
                                  *type);
    /* [temp.variadic]/2, [temp.param]/17: a pack whose type names packs is
       their expansion, one parameter for each element */
    if (pack && has_unexpanded_pack(context, *type))
        type = context.pack_expansion(*type);
    /* (a lambda-expression's may be in the pattern of an expansion) */
    Location named_at = parameter_at(context, written, id);
    if (!context.within.in_expanded_head)
        if (Checked checked = expanded(context, *type, named_at,
                                       "non-type template parameter type");
            !checked)
            return checked.failure();
    parameter.pack = pack;
    parameter.position.pack = pack;
    if (id) {
        parameter.name = context.name(id);
        parameter.where = context.location(id);
    }
    if (parts.default_argument)
        parameter.default_argument = context.location(parts.default_argument);
    StructuralPlace named;
    if (id)
        named.id = parameter.where;
    /* /6 */
    if (Checked checked =
            TemplateRules(context).structural(*type, parameter.where, named);
        !checked)
        return checked.failure();
    parameter.type_written_dependent = context.alias_folded;
    parameter.type = type->stored();
    parameters->append(parameter);
    return done;
}

/* [temp.pre]/2: the declaration "shall declare or define a function, a
   class, or a variable"; [temp.pre]/5: "the init-declarator-list in the
   declaration shall contain at most one declarator" */
void TemplateDeclarationRules::templated_simple_declaration(
    syntax::SimpleDeclaration written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints)
{
    DeclSpecifiers leading{.attributes = written.attribute_specifier_seq()};
    SyntaxElement list = syntax::init_declarator_list(written);
    if (!list) {
        if (auto e = syntax::enum_specifier_of(written.decl_specifier_seq())) {
            (void)EnumerationRules(rules, place)
                .member_enumeration_definition(*e);
            return;
        }
        class_template(written.decl_specifier_seq(), parameters, constraints);
        return;
    }
    /* (the parser keeps one of more declarators as tokens) */
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(list, &declarators);
    syntax::InitDeclaratorParts parts =
        syntax::init_declarator_parts(declarators[0]);
    Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                          context.nesting.member_defined);
    QualifiedId id = syntax::qualified_declarator_id(parts.declarator);
    if (id) {
        auto region = member_region(id.nested_name_specifier());
        if (!region)
            return;
        auto own = own_head(*region, id);
        if (!own)
            return;
        if (!*own) {
            (void)static_member_definition(written, id, parts);
            return;
        }
    }
    DeferredAccessCheck access(context);
    DeclSpecifiers specifiers{.placeholder_allowed = true,
                              .class_template_allowed = true,
                              .thread_allowed = true};
    auto type = rules.decl_specifier_seq(written.decl_specifier_seq(), true,
                                         specifiers);
    if (!type)
        return;
    /* [temp.pre]/2: a template declares no typedef-name */
    /* (a constructor template is not analysed yet) */
    if (specifiers.typeless || specifiers.explicit_) {
        context.not_yet(written, "temp.mem", "a constructor template");
        return;
    }
    if (specifiers.typedef_) {
        context.ill_formed(written.decl_specifier_seq(), "temp.pre",
                           "a typedef in a template-declaration");
        return;
    }
    if (!parts.requires_clause)
        parts.requires_clause =
            syntax::simple_declaration_requires_clause(written);
    /* [temp.static]/1, [temp.mem]/1: outside its class or namespace, in
       its region */
    Scope around = context.scope();

    if (id) {
        auto nominated = rules.declarator_qualifier(
            id, DeclarationRules::QualifiedOf::Templated);
        if (!nominated)
            return;
        context.used_by.region = *nominated;
        around = head_scope(*nominated);
    }
    EnteredScope in_head(context, around);
    /* ([temp.class.spec]/1: a template-id as the declarator-id) */
    auto meaning = rules.declarator(parts.declarator, *type,
                                    {.qualified = static_cast<bool>(id),
                                     .specifiers = specifiers.written,
                                     .template_id = true,
                                     .abbreviated = place.abbreviated,
                                     .deferred = place.deferred});
    access.collected();
    if (!meaning || !rules.return_placeholder(specifiers, *meaning))
        return;
    if (!ConstraintRules(rules).trailing_constraint(parts.requires_clause,
                                                    *meaning, constraints))
        return;
    meaning =
        entity_attributes(context, leading.attributes, specifiers.effects,
                          parts.gnu, *meaning, meaning->declared(false, false));
    if (!meaning)
        return;
    /* [dcl.fct]/12: a typedef-name's function type declares one too */
    meaning = FunctionRules(rules).through_function_type(*meaning);
    if (meaning->function) {
        /* [temp.pre]/4: "In a function template declaration, the last
           component of the declarator-id shall not be a template-id" */
        if (syntax::is_template_id(meaning->id)) {
            context.drop_parameters(meaning->parameters);
            context.ill_formed(meaning->id, "temp.pre",
                               "function template partial specialization is "
                               "not allowed");
            return;
        }
        if (parts.initializer) {
            context.not_yet(parts.initializer, "dcl.fct.def",
                            "an initializer of a function declarator");
            return;
        }
        if (!function_template_storage(specifiers, meaning->place.qualified))
            return;
        /* (the templated declarations are recovery points, as
           declaration()'s: a failure is reported, the next one analysed) */
        auto declared =
            function_template_named(*meaning, parameters, constraints, false);
        if (!declared)
            return;
        bool first = !declared->pattern();
        Function pattern = function_pattern(*declared, *meaning,
                                            specifiers.constexpr_.kind, false);
        if (!template_redeclared(context, meaning->id, *declared, pattern,
                                 specifiers, meaning->parameters, first))
            return;
        /* [dcl.inline]/2: and so each specialization */
        if (specifiers.inline_)
            pattern.mark_inline(context);
        (void)FunctionRules(rules).noreturn_declared(
            *meaning, leading.attributes, pattern, first);
        keep_template_declarator(context, pattern, written);
        return;
    }
    (void)VariableTemplateRules(rules, place)
        .variable_template(*meaning, specifiers, parts.initializer, parameters,
                           constraints);
}

/* [temp.static]/1: "A definition for a static data member or static data
   member template may be provided in a namespace scope enclosing the
   definition of the static member's class template": the pattern of each
   specialization's member's ([temp.inst]/3) */
Checked TemplateDeclarationRules::static_member_definition(
    syntax::SimpleDeclaration written, QualifiedId id,
    syntax::InitDeclaratorParts parts)
{
    /* (as a member function's: no function template's signature) */
    Restore<bool> signature(context.collecting_obligations, false);
    DeferredAccessCheck access(context);
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .placeholder_allowed = true,
                              .class_template_allowed = true,
                              .thread_allowed = true};
    auto type = rules.decl_specifier_seq(written.decl_specifier_seq(), true,
                                         specifiers);
    if (!type)
        return type.failure();
    if (specifiers.typedef_)
        return context.ill_formed(written.decl_specifier_seq(), "temp.pre",
                                  "a typedef in a template-declaration");
    if (specifiers.typeless || specifiers.explicit_ || specifiers.virtual_ ||
        specifiers.friend_)
        return context.not_yet(written, "temp.static",
                               "a member's definition with these "
                               "specifiers");
    auto nominated = rules.declarator_qualifier(id);
    if (!nominated)
        return nominated.failure();
    context.used_by.region = *nominated;
    EnteredScope entered(context, *nominated);
    Scope head = head_scope(*nominated);
    Analysed<DeclaratorMeaning> meaning = [&] {
        EnteredScope in_head(context, head);
        return rules.declarator(
            parts.declarator, *type,
            {.qualified = true, .specifiers = specifiers.written});
    }();
    access.collected();
    if (!meaning)
        return meaning.failure();
    if (meaning->function || meaning->type.as_function_type()) {
        context.drop_parameters(meaning->parameters);
        return context.ill_formed(meaning->id, "class.mfct",
                                  "out-of-line declaration of a member must "
                                  "be a definition");
    }
    meaning =
        entity_attributes(context, specifiers.attributes, specifiers.effects,
                          parts.gnu, *meaning, meaning->declared(false, false));
    if (!meaning)
        return meaning.failure();
    auto previous = nominated->find(context.name(meaning->id));
    if (!previous)
        return rules.no_previous_declaration(*meaning, false, true);
    if (!previous->as_variable())
        return context.ill_formed(meaning->id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");

    bool in_class = static_cast<bool>(previous->as_variable()->initializer());
    auto defined = VariableRules(rules, {.head = head})
                       .variable_definition(meaning->id, meaning->type,
                                            specifiers, parts.initializer);
    if (!defined)
        return defined.failure();
    /* (the call of a default constructor is an initializer too, made where
       the member is defined and not with its class) */
    context.define_outside(*defined, parts.initializer ||
                                         (!in_class && defined->initializer()));
    return VariableRules(rules).variable_effects(*defined, meaning->effects);
}

/* [dcl.stc]/5, [class.static.data]/1: a storage-class-specifier is the
   member-declaration's, not of `kind` of `of` declared outside it; reported
   ([impl.clang]: a warning of a class template's function) */
void TemplateDeclarationRules::storage_outside_class(
    const DeclSpecifiers &specifiers, Class of, DeclarationKind kind)
{
    if (specifiers.storage.kind == StorageClass::Extern &&
        kind == DeclarationKind::Variable)
        context.ill_formed(specifiers.storage.at, "dcl.stc",
                           "static data member definition cannot specify a "
                           "storage class");
    if (specifiers.storage.kind != StorageClass::Static)
        return;
    if (kind == DeclarationKind::Function && of.is_pattern())
        context.extension_warning(
            context.location(specifiers.storage.at), "microsoft-template",
            "'static' can only be specified inside the class definition");
    else
        context.ill_formed(specifiers.storage.at, "dcl.stc",
                           "'static' can only be specified inside the "
                           "class definition");
}

/* [dcl.stc]/1: "A storage-class-specifier other than thread_local shall not
   be specified in an explicit specialization": a warning alone
   ([impl.clang]) */
void TemplateDeclarationRules::storage_of_specialization(
    const DeclSpecifiers &specifiers)
{
    if (specifiers.storage.kind == StorageClass::Static ||
        specifiers.storage.kind == StorageClass::Extern)
        context.extension_warning(
            context.location(specifiers.storage.at),
            "explicit-specialization-storage-class",
            "explicit specialization cannot have a storage class");
}

/* [dcl.stc]/8, /1: a function template's storage-class-specifiers are a
   function's; /5: "static" on a member is for its declaration in the class
   ([impl.clang]'s messages) */
Checked TemplateDeclarationRules::function_template_storage(
    const DeclSpecifiers &specifiers, bool qualified)
{
    if (Checked checked = rules.not_thread_local(specifiers); !checked)
        return checked;
    if (Checked checked = rules.not_constinit(specifiers); !checked)
        return checked;
    /* (a member template's virtual is refused before, [temp.mem]/3) */
    if (specifiers.virtual_)
        return rules.not_member_function(specifiers);
    if (specifiers.storage.kind == StorageClass::Mutable)
        return context.ill_formed(specifiers.storage.at, "dcl.stc",
                                  "a mutable function");
    if (place.specializes_member_template)
        storage_of_specialization(specifiers);
    if (auto owner = context.scope().enclosing()->owner();
        owner && owner->as_class() && qualified)
        storage_outside_class(specifiers, *owner->as_class(),
                              DeclarationKind::Function);
    return done;
}

/* [basic.link]/3.1: a function template "explicitly declared static" has
   internal linkage, as its specializations; [dcl.stc]/6: each declaration
   of it implies the same (one without static keeps the first's);
   [dcl.constexpr]/1: and the same constexpr or consteval */
static Checked template_redeclared(Context &context, SyntaxElement id,
                                   Template declared, Function pattern,
                                   const DeclSpecifiers &specifiers,
                                   FunctionParameters parameters, bool first)
{
    if (!first)
        merge_null_arguments(context, pattern, parameters);
    if (!first && pattern.constexpr_kind() != specifiers.constexpr_.kind)
        return same_constexpr(context, id, pattern, specifiers.constexpr_.kind);
    if (specifiers.storage.kind != StorageClass::Static ||
        pattern.has_internal_linkage() ||
        declared.scope().kind() == ScopeKind::Class)
        return done;
    if (!first)
        return context.ill_formed(pattern.where(), "dcl.stc",
                                  "a static declaration after a non-static "
                                  "one");
    declared.mark_internal(context);
    pattern.mark_internal(context);
    return done;
}

/* [temp.param]/18: whether the template parameter pack `parameter` is a pack
   expansion, of the packs that its type or its own parameters name */
static bool is_expansion(Context &context, const TemplateParameter &parameter)
{
    if (parameter.kind == TemplateParameterKind::NonType)
        return context.bound_type(parameter.type)
            .as_pack_expansion()
            .has_value();
    if (parameter.kind != TemplateParameterKind::Template)
        return false;
    UnexpandedPacks named;
    unexpanded_in_head(context, context.parameter_template(parameter), named);
    return !named.empty();
}

/* [temp.param]/14: "If a template-parameter of a class template, variable
   template, or alias template has a default template-argument, each
   subsequent template-parameter shall either have a default
   template-argument supplied or be a template parameter pack." */
static Checked
defaults_in_order(Context &context,
                  const ScratchFrame<TemplateParameter> &parameters,
                  Optional<Template> earlier = none_value)
{
    /* (each part's errors are its own) */
    Failures failed;
    bool defaulted = false;
    uint32_t next = 0;
    for (TemplateParameter parameter : parameters) {
        /* /13: "The set of default template-arguments available for use is
           obtained by merging the default arguments from all prior
           declarations of the template" */
        uint32_t i = next++;
        if (!parameter.default_argument && earlier &&
            i < earlier->parameter_count())
            parameter.default_argument = earlier->parameter(i).default_argument;
        if (defaulted && !parameter.default_argument && !parameter.pack) {
            failed.add(
                context.ill_formed(parameter.where, "temp.param",
                                   "a template parameter missing a default "
                                   "argument after one that has one"));
            continue;
        }
        defaulted = defaulted || parameter.default_argument;
        /* /14: "If a template-parameter of a primary class template ... is
           a template parameter pack, it shall be the last
           template-parameter." (one that is the expansion of packs around
           it, of as many parameters as those have, need not) */
        if (parameter.pack && next != parameters.size() &&
            !is_expansion(context, parameter)) {
            failed.add(
                context.ill_formed(parameter.where, "temp.param",
                                   "a template parameter pack that is not "
                                   "the last template parameter"));
            continue;
        }
    }
    if (failed)
        return failed.failed();
    return done;
}

/* [dcl.attr.grammar]: GNU attributes may follow a class-specifier,
   appertaining to the class (their alignment: class_attributes): the one
   other specifier of `specifiers` ({}: none or several); none: they ask
   what nothing here takes, refused */
Optional<SyntaxElement> TemplateDeclarationRules::sole_class_specifier(
    syntax::DeclSpecifierSeq specifiers)
{
    SyntaxElement only, constant;
    uint32_t others = 0;
    for (SyntaxElement specifier : syntax::decl_specifiers(specifiers)) {
        if (!specifier.is_token() &&
            specifier.is(SyntaxKind::GnuAttributeSpecifier)) {
            AttributeEffects effects;
            if (!attributes(context, specifier, AttributeSubject::Declared,
                            effects))
                return none_value;
            if (!(effects.symbol.without_alignment() == SymbolAttributes()) ||
                effects.vector.at) {
                (void)no_effects(context, effects);
                return none_value;
            }
            continue;
        }
        if (specifier.is(StandardKeyword::Constexpr) ||
            specifier.is(StandardKeyword::Consteval) ||
            specifier.is(StandardKeyword::Constinit)) {
            constant = specifier;
            continue;
        }
        only = specifier;
        others++;
    }
    /* [dcl.constexpr]/1 */
    if (constant && others == 1 && !only.is_token()) {
        Optional<ClassKey> key;
        if (ClassSpecifier::accepts(only.kind()))
            key =
                class_key(syntax::class_key(ClassSpecifier(only).class_head()));
        else if (syntax::ElaboratedClassSpecifier::accepts(only.kind()))
            key = class_key(
                syntax::class_key(syntax::ElaboratedClassSpecifier(only)));
        const char *kind = "enum";
        if (key)
            kind = class_key_spelling(*key);
        const char *written = "constexpr";
        if (constant.is(StandardKeyword::Consteval))
            written = "consteval";
        else if (constant.is(StandardKeyword::Constinit))
            written = "constinit";
        context.ill_formed(constant, "dcl.constexpr", "{} cannot be marked {}",
                           kind, written);
        return none_value;
    }
    if (others != 1)
        return SyntaxElement();
    return only;
}

/*
 * [temp.class]/1: "A class template defines the layout and operations for
 * an unbounded set of related types": a class-specifier or
 * elaborated-type-specifier, the whole declaration.  Its definition is
 * analysed as a class of the parameters' region (as far as it depends on no
 * parameter), whose name inside it is the class, as the
 * injected-class-name would be ([temp.local]/1).
 */
void TemplateDeclarationRules::class_template(
    syntax::DeclSpecifierSeq specifiers,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Restore<bool> none(context.collecting_obligations, false);
    auto found = sole_class_specifier(specifiers);
    if (!found)
        return;
    SyntaxElement only = *found;
    if (!only || only.is_token()) {
        context.not_yet(specifiers, "dcl.pre",
                        "a template-declaration without declarators");
        return;
    }
    SyntaxElement named;
    if (ClassSpecifier::accepts(only.kind()) &&
        !ClassSpecifier(only).class_head().class_head_name())
        named = ClassSpecifier(only).class_head().identifier();
    else if (ElaboratedClassSpecifier::accepts(only.kind()))
        named = ElaboratedClassSpecifier(only).identifier();
    if (named_as_class(named))
        return;
    DeclSpecifier(only).visit(Overloaded{
        [&](DeclSpecifier s) {
            context.not_yet(s, syntax_kind_subclause(s.kind()),
                            syntax_kind_name(s.kind()));
        },
        [&](ClassSpecifier s) {
            /* [temp.class.spec]/1: a simple-template-id there (beside
               one, the identifier is the class-virt-specifier) */
            if (s.class_head().class_head_name() ||
                !s.class_head().identifier()) {
                s.class_head().class_head_name().visit(Overloaded{
                    [&](ClassHeadName name) {
                        qualified_class_template(s, name, specifiers,
                                                 parameters, constraints);
                    },
                    [&](SimpleTemplateId id) {
                        (void)SpecializationRules(rules, place)
                            .partial_class_specialization(
                                s, id, parameters, constraints, specifiers);
                    },
                });
                return;
            }
            auto declared = template_named(s.class_head().identifier(),
                                           DeclarationKind::Class, parameters,
                                           constraints, true);
            if (!declared)
                return;
            /* [temp.class]: the class specializations are made from */
            (void)ClassRules(rules, place)
                .class_specifier(s, *declared, specifiers);
        },
        [&](ElaboratedClassSpecifier s) {
            /* [temp.class.spec]/1: a partial specialization declared alone */
            if (SimpleTemplateId id = s.simple_template_id();
                id && !s.attribute_specifier_seq()) {
                /* /4: by a qualified name, in the template's region and
                   with its parameters */
                if (s.nested_name_specifier()) {
                    qualified_partial_declaration(s, id, parameters,
                                                  constraints);
                    return;
                }
                auto of = SpecializationRules(rules, place)
                              .specialized_template(id, DeclarationKind::Class);
                if (of)
                    declare_partial(*of, id, parameters, constraints);
                return;
            }
            if (!s.identifier()) {
                context.not_yet(s, "dcl.type.elab",
                                "this elaborated-type-specifier");
                return;
            }
            AttributeEffects effects;
            if (!attributes(context, s.attribute_specifier_seq(),
                            AttributeSubject::Class, effects))
                return;
            auto declared =
                template_named(s.identifier(), DeclarationKind::Class,
                               parameters, constraints, false);
            if (!declared)
                return;
            if (auto key = class_key(syntax::class_key(s)))
                declared->declare_key(context, *key);
            if (!same_abi_tag(context, *declared, effects.symbol,
                              context.location(s.identifier())) ||
                !ClassRules(rules, place)
                     .template_attributes(s, s.identifier(), *declared, false,
                                          effects))
                return;
            if (!(effects.symbol == SymbolAttributes()))
                (void)no_effects(context, effects);
            declared->add_pragma_visibility(context,
                                            context.location(s.identifier()));
        },
    });
}

/* [temp.mem.class]/1: "A member class of a class template may be defined
   outside the class template definition in which it is declared"; [temp.mem]:
   a member class template, or a partial specialization of a template of a
   class or namespace, declared outside it */
void TemplateDeclarationRules::qualified_class_template(
    ClassSpecifier written, ClassHeadName name,
    syntax::DeclSpecifierSeq specifiers,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    syntax::QualifiedClassHeadName qualified =
        syntax::qualified_class_head_name(name);
    SyntaxElement id = qualified.class_name;
    if (!id || !qualified.nested_name_specifier) {
        context.not_yet(written, "temp.class", "this class template's head");
        return;
    }
    DeferredAccessCheck access(context);
    Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                          context.nesting.member_defined);
    auto region = member_region(qualified.nested_name_specifier);
    if (!region)
        return;
    if (region->kind() == QualifiedRegion::Kind::Enumeration) {
        context.not_yet(written, "temp.class", "this class template's head");
        return;
    }
    auto own = own_head(*region, name);
    if (!own)
        return;
    context.used_by.region = region->members();
    access.collected();
    if (!*own) {
        (void)ClassRules(rules, place)
            .class_specifier(written, none_value, specifiers);
        return;
    }
    if (!id.is_token() && !encloses_primary(SimpleTemplateId(id), *region))
        return;
    EnteredScope in_head(context, head_scope(region->members()));
    if (!id.is_token()) {
        (void)SpecializationRules(rules, place)
            .partial_class_specialization(written, SimpleTemplateId(id),
                                          parameters, constraints, specifiers);
        return;
    }
    if (!region->members().find(context.name(id))) {
        (void)not_found_in(context, id, *region, "class template");
        return;
    }
    auto declared = template_named(id, DeclarationKind::Class, parameters,
                                   constraints, true);
    if (declared)
        (void)ClassRules(rules, place)
            .class_specifier(written, *declared, specifiers);
}

/* [temp.class.spec]/6: "A class template partial specialization may be
   declared in any scope in which the corresponding primary template may be
   defined" */
bool TemplateDeclarationRules::encloses_primary(SimpleTemplateId id,
                                                QualifiedRegion region)
{
    Scope here = context.scope().outside_template_parameters();
    if (here.encloses(region.members()))
        return true;
    if (region.kind() == QualifiedRegion::Kind::Class) {
        context.ill_formed(id, "temp.class.spec",
                           "class template partial specialization of '{}' not "
                           "in class '{}' or an enclosing namespace",
                           context.name(id.template_id().name()),
                           *region.owner());
        return false;
    }
    context.ill_formed(id, "temp.class.spec",
                       "class template partial specialization of '{}' not in a "
                       "namespace enclosing '{}'",
                       context.name(id.template_id().name()), *region.owner());
    return false;
}

void TemplateDeclarationRules::qualified_partial_declaration(
    ElaboratedClassSpecifier written, SimpleTemplateId id,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    DeferredAccessCheck access(context);
    Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                          context.nesting.member_defined);
    auto region = member_region(written.nested_name_specifier());
    if (!region)
        return;
    if (context.scope().outside_template_parameters().kind() ==
        ScopeKind::Class) {
        SyntaxElement name = id.template_id().name();
        context.ill_formed(name, "dcl.meaning",
                           "non-friend class member '{}' cannot have a "
                           "qualified name",
                           context.name(name));
        return;
    }
    auto own = own_head(*region, written);
    if (!own)
        return;
    if (!*own || region->kind() == QualifiedRegion::Kind::Enumeration) {
        context.not_yet(written, "temp.class.spec",
                        "a partial specialization of a member template "
                        "declared by a qualified name");
        return;
    }
    if (!encloses_primary(id, *region))
        return;
    context.used_by.region = region->members();
    access.collected();
    EnteredScope in_head(context, head_scope(region->members()));
    auto of = SpecializationRules(rules, place)
                  .specialized_template(id, DeclarationKind::Class);
    if (of)
        declare_partial(*of, id, parameters, constraints);
}

void TemplateDeclarationRules::declare_partial(
    Template of, SimpleTemplateId id,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    if (auto declared =
            SpecializationRules(rules, place)
                .partial_specialization(of, id, parameters, constraints, false))
        ClassRules(rules, place).note_displacement(id, *declared);
}

/* whether the constraint names a non-type template parameter's value */
static bool names_value_parameter(Context &context, Expression constraint);

static bool names_value_parameter(Context &context, Specialization arguments)
{
    for (uint32_t i = 0; i < arguments.argument_count(); i++) {
        TemplateArgument argument = arguments.argument(i);
        if (argument.kind == TemplateArgumentKind::Expression &&
            names_value_parameter(context,
                                  context.expression(*argument.dependent)))
            return true;
        if (argument.kind == TemplateArgumentKind::Pack &&
            names_value_parameter(context, context.elements(argument)))
            return true;
    }
    return false;
}

static bool names_value_parameter(Context &context, Expression constraint)
{
    if (constraint.kind() == ExpressionKind::TemplateParameterValue)
        return true;
    if (constraint.kind() == ExpressionKind::VariableTemplateId)
        return names_value_parameter(
            context, context.specialization(constraint.written_variable()));
    for (Expression operand : constraint.operands())
        if (names_value_parameter(context, operand))
            return true;
    return false;
}

/* [temp.pre]/2: a function template's definition */
void TemplateDeclarationRules::templated_function_definition(
    syntax::FunctionDefinition written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints)
{
    /* [temp.mem.func]/1: a member of a class template, defined outside
       it */
    QualifiedId qualified_id =
        syntax::qualified_declarator_id(syntax::function_declarator(written));
    if (qualified_id) {
        Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                              context.nesting.member_defined);
        auto region = member_region(qualified_id.nested_name_specifier());
        if (!region)
            return;
        auto own = own_head(*region, qualified_id);
        if (!own)
            return;
        /* [temp.mem]/1, [temp.pre]/2: a template of a namespace or of a
           class, the innermost head its own */
        if (*own) {
            DeferredAccessCheck access(context);
            auto nominated = rules.declarator_qualifier(qualified_id);
            if (!nominated)
                return;
            context.used_by.region = *nominated;
            access.collected();
            /* [temp.expl.spec]/16: a member template of an implicit
               specialization, specialized ([impl.clang]: one constrained by
               the value of a template parameter matches no declaration) */
            if (auto owner = nominated->owner();
                owner && owner->as_class() &&
                owner->as_class()->specialization() &&
                constraints.requires_clause &&
                names_value_parameter(context, *constraints.requires_clause)) {
                SyntaxElement named = qualified_id.unqualified_id();
                if (!named)
                    named = qualified_id.identifier();
                context.ill_formed(
                    qualified_id, "temp.expl.spec",
                    "out-of-line definition of '{}' does not match any "
                    "declaration in '{}'",
                    context.name(syntax::unqualified_name(named).name), *owner);
                return;
            }
            function_template_definition(written, parameters, constraints,
                                         head_scope(*nominated), true);
            return;
        }
        /* (a class template's member is no function template: its types
           are what they are in the class, `decltype(N + 1)` an int) */
        Restore<bool> signature(context.collecting_obligations, false);
        (void)FunctionDefinitionRules(rules, place)
            .function_definition(written);
        return;
    }
    DeferredAccessCheck access(context);
    access.collected();
    function_template_definition(written, parameters, constraints,
                                 context.scope(), false);
}

void TemplateDeclarationRules::function_template_definition(
    syntax::FunctionDefinition written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints, Scope declared_in, bool qualified)
{
    if (written.virt_specifier_seq() ||
        (!written.decl_specifier_seq() && !qualified)) {
        context.not_yet(written, "temp.pre",
                        "this function template definition");
        return;
    }
    /* [dcl.fct.def.general]/1: "The optional attribute-specifier-seq in a
       function-definition appertains to the function": to each
       specialization */
    Restore<bool> deferring(context.defer_access, true);
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    if (written.decl_specifier_seq())
        return_type = rules.decl_specifier_seq(written.decl_specifier_seq(),
                                               true, specifiers);
    else
        specifiers.typeless = true;
    if (!return_type)
        return;
    /* [basic.lookup.unqual]/8: of a member's definition the names after its
       declarator-id alone are looked up in the class */
    EnteredScope in(context, declared_in);
    auto meaning =
        rules.declarator(syntax::function_declarator(written), *return_type,
                         {.qualified = qualified,
                          .specifiers = specifiers.written,
                          .abbreviated = place.abbreviated,
                          .deferred = place.deferred});
    context.defer_access = false;
    if (!meaning || !rules.return_placeholder(specifiers, *meaning))
        return;
    if (!ConstraintRules(rules).trailing_constraint(written.requires_clause(),
                                                    *meaning, constraints))
        return;
    meaning = entity_attributes(context, written.attribute_specifier_seq(),
                                specifiers.effects, {}, *meaning,
                                AttributeSubject::Function);
    if (!meaning)
        return;
    if (specifiers.explicit_) {
        context.ill_formed(specifiers.explicit_, "dcl.fct.spec",
                           "'explicit' can only be specified inside the class "
                           "definition");
        return;
    }
    if (!rules.names_typeless(specifiers.typeless, *meaning)) {
        context.not_yet(written, "temp.mem", "a constructor template");
        return;
    }
    if (specifiers.typedef_) {
        context.ill_formed(written.decl_specifier_seq(), "dcl.typedef",
                           "typedef in a function definition");
        return;
    }
    if (!function_template_storage(specifiers, meaning->place.qualified))
        return;
    if (!meaning->function) {
        context.not_yet(written.declarator(), "dcl.fct.def.general",
                        "a function definition whose declarator declares "
                        "no function");
        return;
    }
    auto declared =
        function_template_named(*meaning, parameters, constraints, true);
    if (!declared && qualified &&
        declared.failure().why == Failure::Diagnosed) {
        /* (its body analysed all the same) */
        Function alone = context.declare_hidden_function(
            context.scope(), context.location(meaning->id),
            rules.declared_name(*meaning), meaning->type, meaning->parameters,
            specifiers.constexpr_.kind);
        (void)FunctionDefinitionRules(rules).function_body(
            written.function_body(), meaning->type, meaning->parameters, alone);
    }
    if (!declared)
        return;
    bool first = !declared->pattern();
    Function pattern =
        function_pattern(*declared, *meaning, specifiers.constexpr_.kind, true);
    if (!template_redeclared(context, meaning->id, *declared, pattern,
                             specifiers, meaning->parameters, first))
        return;
    if (pattern.member_of())
        pattern.mark_declared_outside(context);
    /* [dcl.inline]/2: and so each specialization */
    if (specifiers.inline_)
        pattern.mark_inline(context);
    if (!FunctionRules(rules).noreturn_declared(
            *meaning, written.attribute_specifier_seq(), pattern, first))
        return;
    if (!FunctionRules(rules).import_defined(*meaning, pattern))
        return;
    if (written.function_body().deleted()) {
        (void)FunctionDefinitionRules(rules).deleted_definition(
            written.function_body(), pattern, !first);
        return;
    }
    if (written.function_body().defaulted()) {
        (void)FunctionDefinitionRules(rules).not_defaulted(
            written.function_body(),
            ComparisonRules::is_comparison(pattern.name()));
        return;
    }
    keep_function_declarator(context, pattern, written);
    /* [temp.res]/8: the definition is analysed once, into the pattern's
       body of dependent nodes ([temp.dep]) that each specialization's
       definition is instantiated from ([temp.inst]) */
    (void)FunctionDefinitionRules(rules).function_body(
        written.function_body(), meaning->type, meaning->parameters, pattern);
}

/* [temp.pre]: the function a function template's specializations are
   made from, declared once (a later declaration's parameters are the
   first's: [temp.over.link]) in the parameters' region, where no lookup
   finds it; a definition's parameters are kept for its body, whose names
   they are ([temp.over.link]/5: names do not matter), as a function's
   definition after its declaration */
Function TemplateDeclarationRules::function_pattern(
    Template declared, const DeclaratorMeaning &meaning,
    ConstexprKind constexpr_kind, bool definition)
{
    if (auto earlier = declared.pattern()) {
        if (!definition)
            context.drop_parameters(meaning.parameters);
        return *earlier->as_function();
    }
    Function pattern = context.declare_hidden_function(
        context.scope(), context.location(meaning.id),
        rules.declared_name(meaning), meaning.type, meaning.parameters,
        constexpr_kind);
    if (place.deferred)
        place.deferred->declared(pattern, meaning.parameters, context.scope());
    declared.set_pattern(context, pattern);
    return pattern;
}

static bool same_parameter_types(ParameterList here, ParameterList there)
{
    if (here.size() != there.size())
        return false;
    auto other = there.begin();
    for (Parameter parameter : here) {
        if (parameter.type != (*other).type)
            return false;
        ++other;
    }
    return true;
}

/* [temp.param]/15: "A template-parameter shall not be given default
   arguments by two different declarations in the same scope." */
static Checked one_default_each(Context &context,
                                const ScratchFrame<TemplateParameter> &given,
                                Template earlier)
{
    uint32_t i = 0;
    for (TemplateParameter before : earlier.parameters()) {
        Optional<Location> again = given[i++].default_argument;
        if (again && before.default_argument)
            return context.ill_formed(*again, "temp.param",
                                      "a template parameter given a default "
                                      "argument twice");
    }
    return done;
}

static const char *parameter_kind(TemplateParameterKind kind)
{
    switch (kind) {
    case TemplateParameterKind::Type:
        return "template type parameter";
    case TemplateParameterKind::NonType:
        return "non-type template parameter";
    case TemplateParameterKind::Template:
        return "template template parameter";
    }
    VBUG("no kind of template-parameter");
}

static bool constraint_refused(const Context &context,
                               const TemplateParameter &parameter)
{
    bool refused = false;
    for (Location where : context.refused_constraints)
        refused = refused || where == parameter.where;
    return refused;
}

/* [temp.param]/13, [temp.class]: how the template-head of a redeclaration
   of `earlier` differs from its own (clang's words) */
Failed TemplateDeclarationRules::other_template_head(
    SyntaxElement id, Template earlier,
    const ScratchFrame<TemplateParameter> &parameters)
{
    static constexpr const char *label = "temp.over.link";
    if (earlier.parameter_count() != parameters.size()) {
        const char *many = "few";
        if (parameters.size() > earlier.parameter_count())
            many = "many";
        Location head = context.location(id);
        if (!parameters.empty())
            head = parameters[0].where;
        Failed failed = context.ill_formed(
            head, label, "too {} template parameters in template redeclaration",
            many);
        context.note(Declaration(earlier).where(),
                     "previous template declaration is here");
        return failed;
    }
    Failures failed;
    for (uint32_t i = 0; i < parameters.size(); i++) {
        TemplateParameter mine = parameters[i];
        TemplateParameter before = earlier.parameter(i);
        if (mine.kind != before.kind) {
            failed.add(context.ill_formed(mine.where, label,
                                          "template parameter has a different "
                                          "kind in template redeclaration"));
            context.note(before.where, "previous template declaration is here");
            continue;
        }
        const char *kind = parameter_kind(mine.kind);
        if (mine.pack != before.pack) {
            const char *mine_pack = "";
            const char *before_pack = " pack";
            if (mine.pack) {
                mine_pack = " pack";
                before_pack = "";
            }
            failed.add(context.ill_formed(mine.where, label,
                                          "{}{} conflicts with previous {}{}",
                                          kind, mine_pack, kind, before_pack));
            context.note(before.where, "previous {}{} declared here", kind,
                         before_pack);
            continue;
        }
        if (!constraint_refused(context, mine) &&
            TemplateRules(context).equivalent(before, mine) !=
                Equivalence::Different)
            continue;
        if (mine.kind == TemplateParameterKind::Template) {
            failed.add(context.ill_formed(mine.where, label,
                                          "template parameter has a different "
                                          "kind in template template parameter "
                                          "redeclaration"));
            context.note(before.where,
                         "previous template template parameter is here");
            continue;
        }
        failed.add(context.ill_formed(
            mine.where, label,
            "template non-type parameter has a different type '{}' in template "
            "redeclaration",
            context.bound_type(mine.type)));
        context.note(before.where,
                     "previous non-type template parameter with type '{}' is "
                     "here",
                     context.bound_type(before.type));
    }
    if (failed)
        return failed.failed();
    return context.not_yet(id, label,
                           "a redeclaration with another template-head");
}

/* [temp.over.link]/6: "Two template-heads are equivalent if their
   template-parameter-lists have the same length, corresponding
   template-parameters are equivalent and are both declared with
   type-constraints that are equivalent if either template-parameter is
   declared with a type-constraint, and if either template-head has a
   requires-clause, they both have requires-clauses and the corresponding
   constraint-expressions are equivalent." */
Context::OtherConstraints TemplateDeclarationRules::other_constraints(
    SyntaxElement id, Template earlier,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    TemplateRules templates(context);
    auto written = [&](Optional<ExpressionIndex> constraint) {
        Optional<Expression> value;
        if (constraint)
            value = context.expression(*constraint);
        return value;
    };
    for (uint32_t i = 0; i < parameters.size(); i++) {
        TemplateParameter mine = parameters[i];
        TemplateParameter before = earlier.parameter(i);
        Optional<Expression> constraint = written(mine.type_constraint);
        if (templates.equivalent(constraint, written(before.type_constraint)) !=
            Equivalence::Different)
            continue;
        if (constraint)
            return {.where = constraint->where(), .type_constraint = true};
        return {.where = mine.where, .type_constraint = true};
    }
    if (constraints.requires_clause)
        return {.where = constraints.requires_clause->where()};
    return {.where = context.location(id)};
}

Failed
TemplateDeclarationRules::constraints_differ(Context &context, Template earlier,
                                             Context::OtherConstraints of)
{
    const char *which = "requires clause";
    if (of.type_constraint)
        which = "type constraint";
    Failed failed =
        context.ill_formed(of.where, "temp.over.link",
                           "{} differs in template redeclaration", which);
    context.note(Declaration(earlier).where(),
                 "previous template declaration is here");
    return failed;
}

Analysed<Template> TemplateDeclarationRules::template_named(
    SyntaxElement id, DeclarationKind templated,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool definition)
{
    Name name = context.name(id);
    /* [temp.local]/6: "A template-parameter shall not have the same name
       as the template name." */
    for (TemplateParameter parameter : parameters)
        if (parameter.name && *parameter.name == name)
            return context.ill_formed(id, "temp.local",
                                      "a template parameter with the name "
                                      "of its template");
    /* (analysis is in the parameters' region: the template is a member of
       the scope around it) */
    Scope around = *context.scope().enclosing();
    {
        EnteredScope in(context, around);
        if (templated == DeclarationKind::Class ||
            templated == DeclarationKind::TypeAlias)
            redeclared_parameter(context, context.location(id), name);
        if (Checked own = type_after_using(context, id, name); !own)
            return own.failure();
    }
    auto previous = around.find(name);
    /* (declared by a friend declaration only: visible from here) */
    bool was_hidden = false;
    if (!previous)
        if (auto befriended =
                context.friend_template(around, name, templated)) {
            context.reveal(*befriended);
            previous = Declaration(*befriended);
            was_hidden = true;
        }
    if (!previous) {
        if (Checked checked = defaults_in_order(context, parameters); !checked)
            return checked.failure();
        Template declared = context.declare_template(context.location(id), name,
                                                     templated, parameters);
        declared.constrain(context, constraints);
        context.redeclare_template(declared, parameters, definition);
        context.used_by.entity = declared;
        /* (of the head's default arguments, asked where one is used) */
        context.set_obligations(declared);
        return declared;
    }
    auto earlier = previous->as_template();
    /* [basic.scope.declarative]/4 */
    if (!earlier || earlier->templated() != templated)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    /* (a friend declaration in a class template declared it, its parameters
       below that template's; a class template specialization's member
       template, those of its pattern) */
    ComparedDepths compared(context, *earlier, parameters);
    if (same_template_head(*earlier, parameters) != Equivalence::Same)
        return other_template_head(id, *earlier, parameters);
    /* [temp.over.link]/6: its constraints too (the first declaration's
       having none is part of it; a class template specialization's member
       template has its pattern's) */
    Equivalence same = TemplateRules(context).equivalent(
        earlier->constraints_written().constraints(), constraints);
    if (same == Equivalence::Unknown)
        return context.not_yet(id, "temp.over.link",
                               "a redeclaration whose requires-clause has "
                               "this dependent expression");
    if (same == Equivalence::Different)
        return constraints_differ(
            context, *earlier,
            other_constraints(id, *earlier, parameters, constraints));
    /* [basic.def.odr]/1 */
    if (definition && earlier->is_defined() &&
        !SpecializationRules(rules, place).respecializes(*earlier))
        return context.ill_formed(id, "basic.def.odr",
                                  "redefinition of a template");
    if (Checked checked = AccessRules(context).redeclared(id, *earlier);
        !checked)
        return checked.failure();
    /* [temp.param]/15: "A template-parameter shall not be given default
       arguments by two different declarations in the same scope." */
    uint32_t next = 0;
    for (TemplateParameter parameter : parameters) {
        TemplateParameter before = earlier->parameter(next++);
        if (parameter.default_argument && before.default_argument)
            return context.ill_formed(*parameter.default_argument, "temp.param",
                                      "a template parameter given a default "
                                      "argument twice");
    }
    if (Checked checked = defaults_in_order(context, parameters, *earlier);
        !checked)
        return checked.failure();
    /* [temp.friend]/1: a friend declaration in a class template wrote its
       parameters at that template's depth: the ones written here are the
       template's */
    if (was_hidden) {
        context.replace_template_parameters(*earlier, parameters);
        earlier->constrain(context, constraints);
    }
    context.redeclare_template(*earlier, parameters, definition);
    context.declared_again(*earlier, context.location(id));
    context.used_by.entity = *earlier;
    if (Checked again = redeclared_in_module(context, id, *earlier); !again)
        return again.failure();
    return *earlier;
}

Analysed<Template> TemplateDeclarationRules::function_template_named(
    const DeclaratorMeaning &meaning,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool definition,
    Optional<Scope> befriended_in)
{
    /* (the signature is analysed: the body has none) */
    context.collecting_obligations = false;
    SyntaxElement id = meaning.id;
    Name name = rules.declared_name(meaning);
    for (TemplateParameter parameter : parameters)
        if (parameter.name && *parameter.name == name)
            return context.ill_formed(id, "temp.local",
                                      "a template parameter with the name "
                                      "of its template");
    /* (analysis is in the parameters' region: the template is a member of
       the scope around it) */
    Scope around = befriended_in.value_or(*context.scope().enclosing());
    /* [basic.start.main]/1: "main" is not a template */
    if (around.is_global() && name == context.name_of("main"))
        return context.ill_formed(id, "basic.start.main",
                                  "'main' declared as a template");
    Optional<Template> earlier;
    LookupResult found = context.declared_in(around, name);
    for (auto it = found.begin(); it != found.end(); ++it) {
        Declaration d = *it;
        /* [basic.scope.declarative]/4: "they shall all refer to the same
           entity, or all refer to functions and function templates" (a
           class or enumeration of the name is hidden by them,
           [basic.scope.hiding]/2) */
        if (d.as_class() || d.as_enumeration())
            continue;
        auto t = d.as_template();
        if (d.as_base_using())
            continue;
        if (!d.as_function() &&
            (!t || t->templated() != DeclarationKind::Function))
            return context.ill_formed(id, "basic.scope.declarative",
                                      "redefinition as a different kind of "
                                      "entity");
        /* [temp.over.link]/7: one that is not equivalent is another
           template of the name, an overload ([temp.over]); a function is
           never one ([temp.over.link]/1) */
        if (!t)
            continue;
        Equivalence equivalence = equivalent_function_template(
            *t, meaning, parameters, constraints,
            !it.entry().is_using() || around.kind() != ScopeKind::Class);
        if (equivalence == Equivalence::Unknown)
            return context.not_yet(id, "temp.over.link",
                                   "a function template whose signature has "
                                   "this dependent expression, redeclared or "
                                   "overloaded");
        /* ([impl.clang]: clang hides it too when the heads differ in
           length alone, against [namespace.udecl]/14: GH58571) */
        bool hides = false;
        if (equivalence == Equivalence::Different && it.entry().is_using() &&
            around.kind() == ScopeKind::Class &&
            t->parameter_count() != parameters.size()) {
            auto pattern = t->pattern();
            hides = pattern && pattern->as_function() &&
                    pattern->as_function()->parameters() ==
                        context.parameter_list(meaning.parameters);
        }
        if (equivalence == Equivalence::Different && !hides) {
            if (Checked checked =
                    template_overloads_by_object(id, *t, meaning, parameters);
                !checked)
                return checked.failure();
            continue;
        }
        /* [namespace.udecl]/14: equivalent to one a using-declaration
           introduced */
        if (it.entry().is_using() && around.kind() == ScopeKind::Class) {
            context.hide_using(it.entry().introduction());
            continue;
        }
        if (it.entry().is_using())
            return using_conflict(context, context.location(id), it.entry());
        earlier = t;
    }
    /* [temp.friend]: or one only friend declarations declared */
    for (DeclarationIndex i : context.friend_templates) {
        Template t = *context.declaration(i).as_template();
        if (earlier || !t.is_hidden() || !(t.name() == name) ||
            !(t.scope() == around) ||
            t.templated() != DeclarationKind::Function)
            continue;
        Equivalence same =
            equivalent_function_template(t, meaning, parameters, constraints);
        if (same == Equivalence::Unknown)
            return context.not_yet(id, "temp.over.link",
                                   "a function template a friend declaration "
                                   "with this dependent expression declares");
        if (same == Equivalence::Same)
            earlier = t;
    }
    if (Checked checked = template_default_arguments(context, meaning, earlier);
        !checked)
        return checked.failure();
    if (earlier && earlier->is_hidden() && !befriended_in)
        context.reveal(*earlier);
    /* [dcl.meaning]/1 */
    if (!earlier && meaning.place.qualified) {
        EnteredScope named(context, around);
        return rules.no_previous_declaration(meaning, true, definition);
    }
    if (!earlier) {
        Optional<Template> made;
        if (befriended_in) {
            made = context.declare_hidden_template(
                around, context.location(id), name, DeclarationKind::Function,
                parameters);
            context.friend_templates.append(made->index());
        } else {
            if (around.is_global())
                declare_builtin(context, name, context.location(id));
            made =
                context.declare_template(context.location(id), name,
                                         DeclarationKind::Function, parameters);
        }
        Template declared = *made;
        declared.constrain(context, constraints);
        context.redeclare_template(declared, parameters, definition);
        context.used_by.entity = declared;
        context.set_obligations(declared);
        return declared;
    }
    if (auto pattern = earlier->pattern())
        if (Checked same = FunctionRules(rules, place.deferred)
                               .same_exception_specification(
                                   id, *pattern->as_function(),
                                   context.parameter_list(meaning.parameters));
            !same)
            return same.failure();
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... template" (clang's words) */
    if (definition &&
        !SpecializationRules(rules, place).respecializes(*earlier) &&
        (earlier->is_defined() || !(earlier->definition() == *earlier))) {
        Failed failed = context.ill_formed(id, "basic.def.odr",
                                           "redefinition of '{}'", name);
        context.note(earlier->pattern()->where(),
                     "previous definition is here");
        return failed;
    }
    if (Checked checked = one_default_each(context, parameters, *earlier);
        !checked)
        return checked.failure();
    /* (one a class template's friend declaration made for a specialization
       keeps that declaration's requires-clause, whose parameter depths the
       symbols would have) */
    if (!befriended_in && around.kind() != ScopeKind::Class &&
        earlier->instantiated_from() && !earlier->origin().is_defined() &&
        (constraints.requires_clause || constraints.trailing))
        return context.not_yet(id, "temp.friend",
                               "a friend template with a requires-clause "
                               "declared by the namespace after a class "
                               "template's specialization");
    if (place.specializes_member_template && earlier->instantiated_from()) {
        Template head = context.declare_hidden_template(
            around, context.location(id), name, DeclarationKind::Function,
            parameters);
        head.constrain(context, constraints);
        earlier->specialize_by(context, head);
    }
    context.redeclare_template(*earlier, parameters, definition);
    context.declared_again(*earlier, context.location(id));
    context.used_by.entity = *earlier;
    if (Checked again = redeclared_in_module(context, id, *earlier); !again)
        return again.failure();
    return *earlier;
}

/* [over.load]/2.2: "member function template declarations with the same
   name, parameter-type-list, and template-head, cannot be overloaded if
   any of them is a static member function" (nor, [impl.clang], of another
   trailing requires-clause or return type: another template) */
Checked TemplateDeclarationRules::static_overload_allowed(
    const DeclaratorMeaning &meaning,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool is_static)
{
    Scope around = *context.scope().enclosing();
    for (Declaration d :
         context.declared_in(around, rules.declared_name(meaning))) {
        auto t = d.as_template();
        if (!t || t->templated() != DeclarationKind::Function || !t->pattern())
            continue;
        Function other = *t->pattern()->as_function();
        if (other.is_static_member() == is_static ||
            same_template_head(*t, parameters) != Equivalence::Same ||
            !same_parameter_types(context.parameter_list(meaning.parameters),
                                  other.parameters()))
            continue;
        TemplateConstraints there =
            TemplateRules(context).enclosed_constraints(*t);
        if (TemplateRules(context).equivalent(
                FunctionSignature{.returns = other.declared_return_type(),
                                  .parameters = other.parameters(),
                                  .constraints = there},
                FunctionSignature{.returns = meaning.type,
                                  .parameters = other.parameters(),
                                  .constraints = constraints}) ==
            Equivalence::Different)
            continue;
        return context.ill_formed(meaning.id, "over.load",
                                  "static and non-static member functions "
                                  "with the same parameter types cannot be "
                                  "overloaded");
    }
    return done;
}

/* [over.load]/2.3: ... and member function templates of one template head
   and parameter-type-list all have a ref-qualifier or none has */
Checked TemplateDeclarationRules::template_overloads_by_object(
    SyntaxElement id, Template earlier, const DeclaratorMeaning &meaning,
    const ScratchFrame<TemplateParameter> &parameters)
{
    auto pattern = earlier.pattern();
    if (!pattern)
        return done;
    Function function = *pattern->as_function();
    /* [class.conv.fct]/1: one of another type has another name */
    if (function.name().is_conversion() &&
        TemplateRules(context).equivalent(function.declared_return_type(),
                                          meaning.type) != Equivalence::Same)
        return done;
    ParameterList here = context.parameter_list(meaning.parameters);
    ParameterList there = function.parameters();
    if ((here.object_qualifiers().ref == RefQualifier::None) ==
            (there.object_qualifiers().ref == RefQualifier::None) ||
        !same_parameter_types(here, there) ||
        same_template_head(earlier, parameters) != Equivalence::Same)
        return done;
    return MemberRules(rules).overloads_by_object(id, function, here, false);
}

/* [dcl.fct.default]/4: a function template is given its default arguments
   by its first declaration alone (a later one is kept for functions only),
   "each parameter subsequent to a parameter with a default argument" having
   one, or being a pack or expanded from one */
static Checked
template_default_arguments(Context &context, const DeclaratorMeaning &meaning,
                           Optional<Template> earlier = none_value)
{
    bool defaulted = false;
    for (Parameter parameter : context.parameter_list(meaning.parameters)) {
        if (earlier && parameter.has_default)
            return context.ill_formed(parameter.where, "dcl.fct.default",
                                      "default arguments cannot be added to "
                                      "a function template already declared");
        if (defaulted && !parameter.has_default &&
            !parameter.type.as_pack_expansion())
            return context.ill_formed(parameter.where, "dcl.fct.default",
                                      "missing default argument on parameter");
        defaulted = defaulted || parameter.has_default;
    }
    return done;
}

/* [temp.over.link]/7: "Two function templates are equivalent if they are
   declared in the same scope, have the same name, have equivalent
   template-heads, and have return types, parameter lists, and trailing
   requires-clauses (if any) that are equivalent" (TemplateRules::
   equivalent) */
Equivalence TemplateDeclarationRules::equivalent_function_template(
    Template earlier, const DeclaratorMeaning &meaning,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool returns)
{
    Equivalence same = same_template_head(earlier, parameters);
    if (same == Equivalence::Different)
        return same;
    Optional<Declaration> pattern = earlier.pattern();
    if (!pattern || !pattern->as_function())
        return Equivalence::Different;
    Function f = *pattern->as_function();
    /* (one made of a class template's friend declaration: deeper) */
    ComparedDepths compared(context, earlier, parameters);
    Restore<bool> substituted(context.equivalent_to_substituted,
                              !(earlier.origin() == earlier));
    /* ([namespace.udecl]/14: a member hides a using-declaration's whatever
       it returns) */
    Type earlier_returns = f.declared_return_type();
    if (!returns && !Declaration(earlier).name().is_conversion())
        earlier_returns = meaning.type;
    return both(
        same, TemplateRules(context).equivalent(
                  FunctionSignature{
                      .returns = earlier_returns,
                      .parameters = f.parameters(),
                      .constraints =
                          TemplateRules(context).enclosed_constraints(earlier)},
                  FunctionSignature{
                      .returns = meaning.type,
                      .parameters = context.parameter_list(meaning.parameters),
                      .constraints = constraints}));
}

/* [temp.over.link]/6: "Two template-heads are equivalent if their
   template-parameter-lists have the same length, corresponding
   template-parameters are equivalent" */
Equivalence TemplateDeclarationRules::same_template_head(
    Template earlier, const ScratchFrame<TemplateParameter> &parameters)
{
    if (earlier.parameter_count() != parameters.size())
        return Equivalence::Different;
    /* (one of a friend declaration in a class template: deeper) */
    ComparedDepths compared(context, earlier, parameters);
    Equivalence result = Equivalence::Same;
    for (uint32_t i = 0; i < parameters.size(); i++)
        result = both(result, TemplateRules(context).equivalent(
                                  earlier.parameter(i), parameters[i]));
    return result;
}

} // namespace cplusplus::sema

} // extern "C++"
