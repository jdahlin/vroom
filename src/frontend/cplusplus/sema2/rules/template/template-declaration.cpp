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
 * is refused, as every name sema2 cannot look up yet).  Nothing is
 * instantiated yet.
 */
#include "../declaration/attributes.h"
#include "../basic/qualified-lookup.h"
#include "../declaration/declarations.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../basic/name-lookup.h"
#include "../class/access.h"
#include "../class/defaulted-comparison.h"
#include "templates.h"
#include "../../context/encodable.h"
#include "../../context/specializations.h"
#include <algorithm>
#include <ranges>

namespace cplusplus::sema2
{

void DeclarationRules::template_declaration(syntax::TemplateDeclaration written)
{
    Restore<bool> collecting(context.collecting_obligations, true);
    context.obligations.clear();
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    if (!template_head(written.template_head(), &parameters))
        return;
    /* [temp.local]/6: the declaration is analysed in its parameters'
       scope */
    EnteredScope in_parameters(context,
                               context.template_parameter_scope(parameters));
    if (!default_arguments(written.template_head().template_parameter_list(),
                           &parameters))
        return;
    TemplateConstraints constraints;
    if (!head_constraints(written.template_head(), parameters, constraints))
        return;
    if (ConceptDefinition concept_ = written.concept_definition()) {
        concept_definition(concept_, parameters, constraints);
        return;
    }
    written.declaration().visit(Overloaded{
        [&](syntax::Declaration d) {
            context.not_yet(d, syntax_kind_subclause(d.kind()),
                            syntax_kind_name(d.kind()));
        },
        [&](SimpleDeclaration d) {
            templated_simple_declaration(d, parameters, constraints);
        },
        [&](FunctionDefinition d) {
            templated_function_definition(d, parameters, constraints);
        },
        [&](AliasDeclaration d) { alias_template(d, parameters, constraints); },
    });
}

/* [temp.alias]/1: "A template-declaration in which the declaration is an
   alias-declaration declares the identifier to be an alias template"; its
   type-id is the pattern each template-id substitutes into (/2) */
void DeclarationRules::alias_template(
    syntax::AliasDeclaration written,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Restore<bool> none(context.collecting_obligations, false);
    if (!defaults_in_order(parameters))
        return;
    auto aliased = alias_type(written);
    if (!aliased)
        return;
    auto declared =
        template_named(written.identifier(), DeclarationKind::TypeAlias,
                       parameters, constraints, true);
    if (!declared)
        return;
    declared->set_pattern(context,
                          context.declare_type_alias(
                              context.location(written.identifier()),
                              context.name(written.identifier()), *aliased));
}

/* [temp.mem]/1: "A template can be declared within a class or class
   template; such a template is called a member template"; of a member
   function template's definition, its body analysed with the class's
   other member functions' once the class is complete ([class.mem]/7) */
Optional<MemberFunctionBody>
DeclarationRules::member_template(syntax::TemplateDeclaration written)
{
    if (written.concept_definition()) {
        context.not_yet(written.concept_definition(), "temp.concept",
                        "a concept-definition");
        return none_value;
    }
    Restore<bool> collecting(context.collecting_obligations, true);
    context.obligations.clear();
    ScratchFrame<TemplateParameter> parameters(context.scratch);
    if (!template_head(written.template_head(), &parameters))
        return none_value;
    EnteredScope in_parameters(context,
                               context.template_parameter_scope(parameters));
    if (!default_arguments(written.template_head().template_parameter_list(),
                           &parameters))
        return none_value;
    TemplateConstraints constraints;
    if (!head_constraints(written.template_head(), parameters, constraints))
        return none_value;
    /* [temp.mem]/1: a member class template */
    if (MemberSimpleDeclaration d =
            syntax::templated_member_declaration(written)) {
        if (d.attribute_specifier_seq() ||
            (!d.decl_specifier_seq() && !d.member_declarator_list())) {
            context.not_yet(d, "temp.mem",
                            "a member template other than a member function "
                            "template's definition or a member class "
                            "template");
            return none_value;
        }
        if (SyntaxElement one = d.member_declarator_list()) {
            member_function_template_declaration(d, one, parameters,
                                                 constraints);
            return none_value;
        }
        if (syntax::has_friend_specifier(d.decl_specifier_seq())) {
            friend_class_template(d.decl_specifier_seq(), parameters);
            return none_value;
        }
        class_template(d.decl_specifier_seq(), parameters, constraints);
        return none_value;
    }
    Optional<MemberFunctionBody> body;
    written.declaration().visit(Overloaded{
        [&](syntax::Declaration other) {
            context.not_yet(other, "temp.mem",
                            "a member template other than a member function "
                            "template's definition");
        },
        [&](FunctionDefinition d) {
            body = member_function_template(d, parameters, constraints);
        },
        [&](AliasDeclaration d) { alias_template(d, parameters, constraints); },
    });
    return body;
}

Optional<MemberFunctionBody> DeclarationRules::member_function_template(
    FunctionDefinition d, const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    if (d.virt_specifier_seq()) {
        context.not_yet(d, "temp.mem", "this member function template");
        return none_value;
    }
    /* [temp.constr.decl]/3: its trailing requires-clause too */
    TemplateConstraints all = constraints;
    if (d.requires_clause() &&
        !trailing_constraint(d.requires_clause(),
                             syntax::function_declarator(d), all))
        return none_value;
    auto declared = member_function_template_declared(
        d.attribute_specifier_seq(), d.decl_specifier_seq(),
        syntax::function_declarator(d), parameters, all, true);
    if (!declared)
        return none_value;
    if (d.function_body().defaulted()) {
        (void)not_defaulted(d.function_body(), ComparisonRules::is_comparison(
                                                   declared->function.name()));
        return none_value;
    }
    if (d.function_body().deleted()) {
        (void)deleted_definition(d.function_body(), declared->function, false);
        return none_value;
    }
    return MemberFunctionBody{.function = declared->function,
                              .parameters = declared->parameters,
                              .body = d.function_body()};
}

/* [temp.mem]/1: a member function template declared without its body */
void DeclarationRules::member_function_template_declaration(
    MemberSimpleDeclaration d, SyntaxElement one,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    (void)member_function_template_declared(d.attribute_specifier_seq(),
                                            d.decl_specifier_seq(), one,
                                            parameters, constraints, false);
}

Optional<MemberFunctionBody>
DeclarationRules::member_function_template_declared(
    SyntaxElement leading, syntax::DeclSpecifierSeq written_specifiers,
    SyntaxElement declarator_written,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool definition)
{
    /* [dcl.fct.def.general]/1: they appertain to the template's
       specializations, as to a function's */
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    if (written_specifiers)
        return_type = decl_specifier_seq(written_specifiers, true, specifiers);
    if (!return_type)
        return none_value;
    SyntaxElement gnu = syntax::gnu_declarator(declarator_written);
    declarator_written = syntax::declarator_of_gnu(declarator_written);
    Restore<DeclaratorOf> of(declarator_of, declarator_of_member(specifiers));
    /* [dcl.meaning]/1: a friend member of a class or namespace */
    Optional<Scope> region;
    if (QualifiedId id = syntax::qualified_declarator_id(declarator_written);
        id && specifiers.friend_) {
        auto named = declarator_qualifier(id, true);
        if (!named)
            return none_value;
        region = *named;
    }
    auto meaning = [&] {
        Restore<bool> qualified(qualified_declarator,
                                static_cast<bool>(region));
        Optional<Context::FriendDeclarator> names;
        if (region)
            names = Context::FriendDeclarator{
                .granting = *context.scope().enclosing(), .region = *region};
        Restore<Optional<Context::FriendDeclarator>> friend_(
            context.friend_declarator, names);
        return declarator(declarator_written, *return_type);
    }();
    if (!meaning || !return_placeholder(specifiers, *meaning))
        return none_value;
    meaning = entity_attributes(context, leading, specifiers.effects, gnu,
                                *meaning, AttributeSubject::Function);
    if (!meaning)
        return none_value;
    /* [class.ctor]/1: a declarator of the class's name and no
       type-specifier declares a constructor */
    Restore<bool> constructor(constructor_declarator,
                              !written_specifiers || specifiers.typeless);
    if (!names_typeless(*meaning)) {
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
    /* [class.conv.fct] */
    bool conversion =
        meaning->function && context.name(meaning->id).is_conversion();
    if (!written_specifiers)
        specifiers.typeless = true;
    if (conversion && !specifiers.friend_ &&
        !conversion_specifiers(specifiers, meaning->id))
        return none_value;
    /* [class.static.mfct]: static, of its specializations */
    bool static_ = specifiers.storage.kind == StorageClass::Static;
    if (specifiers.friend_ && !specifiers.typedef_ &&
        specifiers.storage.kind == StorageClass::None && meaning->function &&
        function_template_alone(*meaning, constraints))
        return friend_function_template(*meaning, region, parameters,
                                        constraints, specifiers, definition);
    if (specifiers.typedef_ || specifiers.friend_ ||
        (specifiers.storage.kind != StorageClass::None && !static_) ||
        (specifiers.explicit_ && !constructor_declarator && !conversion) ||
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
    if (!function_template_alone(*meaning, constraints))
        return none_value;
    auto declared =
        function_template_named(*meaning, parameters, constraints, definition);
    if (!declared)
        return none_value;
    bool first = !declared->pattern();
    Function pattern = function_pattern(*declared, *meaning,
                                        specifiers.constexpr_.kind, definition);
    if (!noreturn_declared(*meaning, leading, pattern, first))
        return none_value;
    if (definition)
        pattern.mark_inline(context);
    if (static_)
        pattern.mark_static_member(context);
    if (constructor_declarator && !pattern.is_constructor())
        pattern.mark_constructor_template_of(
            context, *context.scope().enclosing()->owner()->as_class());
    declared_explicit(pattern, specifiers);
    return MemberFunctionBody{.function = pattern,
                              .parameters = meaning->parameters,
                              .body = syntax::FunctionBody()};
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
Checked DeclarationRules::explicit_instantiation(ExplicitInstantiation written)
{
    bool definition = !syntax::explicit_instantiation_declaration(written);
    Checked result = done;
    written.declaration().visit(Overloaded{
        [&](syntax::Declaration other) {
            result = context.not_yet(other, "temp.explicit",
                                     "this explicit-instantiation");
        },
        [&](SimpleDeclaration d) {
            if (d.attribute_specifier_seq() || !d.decl_specifier_seq()) {
                result = context.not_yet(d, "temp.explicit",
                                         "this explicit-instantiation");
                return;
            }
            Restore<bool> template_ids(instantiating, true);
            SyntaxElement list = syntax::init_declarator_list(d);
            /* [temp.spec]/6: "The usual access checking rules do not apply
               to names in a declaration of an explicit instantiation or
               explicit specialization" */
            DeferredAccessCheck access(context);
            DeclSpecifiers specifiers{.placeholder_allowed = true};
            auto type = decl_specifier_seq(d.decl_specifier_seq(),
                                           static_cast<bool>(list), specifiers);
            access.waived();
            if (!type) {
                result = type.failure();
                return;
            }
            /* /3: "An explicit instantiation shall not use a
               storage-class-specifier ... An explicit instantiation of a
               function template ... shall not use the inline, constexpr,
               or consteval specifiers" */
            if (specifiers.storage.kind != StorageClass::None ||
                specifiers.typedef_ || specifiers.friend_ ||
                specifiers.virtual_ ||
                specifiers.constexpr_.kind != ConstexprKind::None) {
                result =
                    context.not_yet(d.decl_specifier_seq(), "temp.explicit",
                                    "an explicit instantiation with "
                                    "these specifiers");
                return;
            }
            if (!list) {
                auto c = type->as_class();
                if (!c || !c->specialization()) {
                    result = context.not_yet(d, "temp.explicit",
                                             "this explicit-instantiation");
                    return;
                }
                result = explicitly_instantiated_class(*c, d, definition);
                return;
            }
            result = explicitly_instantiated_function(d, *type, specifiers,
                                                      definition);
        },
    });
    return result;
}

/* [temp.explicit]/12: "An explicit instantiation definition that names a
   class template specialization explicitly instantiates the class
   template specialization and is an explicit instantiation definition of
   only those members that have been defined at the point of
   instantiation" */
Checked DeclarationRules::explicitly_instantiated_class(Class c,
                                                        SyntaxElement at,
                                                        bool definition)
{
    TemplateRules templates(context);
    /* [temp.explicit]/12: the class instantiated first */
    if (definition) {
        uint32_t errors = context.errors();
        Checked made = templates.complete(c);
        if (context.errors() != errors)
            context.note(context.location(at),
                         "in instantiation of template class '{}' requested "
                         "here",
                         Type::of_class(c));
        if (!made)
            return made.failure();
    }
    /* (a class not needed complete yet: its members when it is) */
    if (!definition && c.instantiation() == Instantiation::NotBegun &&
        c.explicitly() == Explicitly::No) {
        Specializations(context).explicitly(c,
                                            Explicitly::InstantiatedElsewhere);
        return done;
    }
    Specializations published(context);
    for (Declaration member : c.members()) {
        if (auto v = member.as_variable())
            if (Checked made = explicitly_instantiated_member(*v, definition);
                !made)
                return made.failure();
        Optional<Declaration> from = member.instantiated_from();
        /* [temp.explicit]/11: "is also an explicit instantiation of the same
           kind (declaration or definition) of each of its members" */
        if (auto nested = member.as_class();
            nested && from && from->as_class() &&
            from->as_class()->is_defined() &&
            nested->explicitly() != Explicitly::Specialized) {
            if (Checked made =
                    explicitly_instantiated_class(*nested, at, definition);
                !made)
                return made.failure();
            continue;
        }
        auto f = member.as_function();
        if (!f || f->explicitly() == Explicitly::Specialized)
            continue;
        if (!from || !from->as_function() || !from->as_function()->body())
            continue;
        if (!definition) {
            published.instantiated_elsewhere(member);
            continue;
        }
        published.explicitly(*f, Explicitly::Instantiated);
        if (Checked defined = templates.define(*f); !defined) {
            context.note(context.location(at),
                         "in instantiation of member function '{}' "
                         "requested here",
                         member);
            return defined.failure();
        }
    }
    Explicitly declared = Explicitly::InstantiatedElsewhere;
    if (definition)
        declared = Explicitly::Instantiated;
    if (c.explicitly() != Explicitly::Specialized &&
        c.explicitly() != Explicitly::Instantiated)
        published.explicitly(c, declared);
    return done;
}

/* the static data member `v` with its class */
Checked DeclarationRules::explicitly_instantiated_member(Variable v,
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
Checked DeclarationRules::explicitly_instantiated_function(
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
        auto nominated = declarator_qualifier(qualified_id);
        if (!nominated)
            return nominated.failure();
        target = *nominated;
    }
    EnteredScope entered(context, target);
    Restore<bool> qualified(qualified_declarator,
                            static_cast<bool>(qualified_id));
    Restore<bool> constructor(constructor_declarator, specifiers.typeless);
    auto meaning = declarator(declarator_written, returns);
    access.waived();
    if (!meaning)
        return meaning.failure();
    if (constructor_declarator && !names_constructor(*meaning))
        return context.not_yet(written, "temp.explicit",
                               "this explicit-instantiation");
    if (Checked checked = return_placeholder(specifiers, *meaning); !checked)
        return checked.failure();
    if (!meaning->function) {
        context.drop_parameters(meaning->parameters);
        /* /4: a static data member of a class template */
        Optional<Variable> member;
        if (qualified_id && meaning->id.is_token())
            if (auto found = target.find(context.name(meaning->id)))
                member = found->as_variable();
        if (member && member->instantiated_from() &&
            member->type() == meaning->type) {
            SymbolAttributes asked;
            asked.visibility = specifiers.effects.symbol.visibility;
            if (!(asked == SymbolAttributes()))
                member->add_symbol_attributes(context, asked);
            return explicitly_instantiated_member(*member, definition);
        }
        return context.not_yet(meaning->id, "temp.explicit",
                               "an explicit instantiation of a variable");
    }
    auto named = named_specialization(*meaning, none_value, none_value);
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
    /* /4: "If the name declared in the explicit instantiation is an
       unqualified name, the explicit instantiation shall appear in the
       namespace where its template is declared or, if that namespace is
       inline ([namespace.def]), any namespace from its enclosing
       namespace set" */
    if (!qualified_id && !in_namespace_of(context.scope(), *chosen))
        return context.ill_formed(id, "temp.explicit",
                                  "explicit instantiation of '{}' must "
                                  "occur in its template's namespace",
                                  Declaration(*chosen));
    /* [temp.expl.spec]/7: one explicitly specialized is as it is */
    if (chosen->explicitly() == Explicitly::Specialized)
        return done;
    /* [ext:gnu_attributes]: its visibility over the template's */
    SymbolAttributes asked;
    asked.visibility = specifiers.effects.symbol.visibility;
    if (!(asked == SymbolAttributes()))
        chosen->add_symbol_attributes(context, asked);
    TemplateRules templates(context);
    Specializations published(context);
    if (!definition) {
        /* /11: of one not instantiated here before */
        if (chosen->explicitly() == Explicitly::No)
            published.explicitly(*chosen, Explicitly::InstantiatedElsewhere);
        return done;
    }
    published.explicitly(*chosen, Explicitly::Instantiated);
    if (Checked defined = templates.define(*chosen); !defined) {
        context.note(context.location(id),
                     "in instantiation of function template "
                     "specialization '{}' requested here",
                     Declaration(*chosen));
        return defined.failure();
    }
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
    uint16_t depth = 0;
    for (Optional<Scope> s = current; s; s = s->enclosing())
        if (s->is_template_parameters())
            depth++;
    return {.depth = depth, .index = static_cast<uint16_t>(parameters.size())};
}

/*
 * [temp.param]/1:
 *
 *     template-parameter-list:
 *         template-parameter
 *         template-parameter-list ',' template-parameter
 */
Checked
DeclarationRules::template_head(syntax::TemplateHead written,
                                ScratchFrame<TemplateParameter> *parameters)
{
    for (syntax::TemplateParameter p :
         written.template_parameter_list().template_parameters())
        if (Checked checked = template_parameter(p, parameters); !checked)
            return checked.failure();
    /* [temp.local]/6: "The name of a template-parameter shall not be
       redeclared within its scope" */
    for (uint32_t i = 0; i < parameters->size(); i++) {
        TemplateParameter parameter = (*parameters)[i];
        for (TemplateParameter earlier : std::views::take(*parameters, i))
            if (parameter.name && earlier.name &&
                *parameter.name == *earlier.name)
                return context.ill_formed(
                    parameter.where, "temp.local",
                    "redeclaration of a template parameter");
    }
    return done;
}

/* [temp.param]/12: "A default template-argument is a template-argument
   ([temp.arg]) specified after = in a template-parameter"; analysed here,
   in the parameters' scope, for each use to substitute the arguments
   before it into ([temp.deduct]/5) */
Checked
DeclarationRules::default_arguments(TemplateParameterList written,
                                    ScratchFrame<TemplateParameter> *parameters)
{
    uint32_t i = 0;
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
                Analysed<Type> type = type_id(given);
                if (given.is_token())
                    type = simple_type_specifier(given);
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
                auto value = ExpressionRules(context).expression(given);
                if (!value)
                    return value.failure();
                parameter.default_value = value->index();
                return done;
            },
        });
        if (!analysed)
            return analysed.failure();
        for (uint32_t k = obliged; k < context.obligations.size(); k++)
            context.obligations[k].default_of = i;
        parameters->set(i, parameter);
        i++;
    }
    return done;
}

/*
 * [temp.param]/1:
 *
 *     template-parameter:
 *         type-parameter
 *         parameter-declaration
 */
Checked DeclarationRules::template_parameter(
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
Checked
DeclarationRules::type_parameter(syntax::TypeParameter written,
                                 ScratchFrame<TemplateParameter> *parameters)
{
    if (written.template_head()) {
        return context.not_yet(written, "temp.param",
                               "a template template-parameter");
    }
    TemplateParameter parameter{
        .kind = TemplateParameterKind::Type,
        .name = none_value,
        .where = context.location(written),
        .position = next_template_position(context.scope(), *parameters),
        .pack = false,
        .default_argument = none_value};
    syntax::TypeParameterParts parts = syntax::type_parameter_parts(written);
    parameter.pack = parts.pack;
    if (parts.identifier) {
        parameter.name = context.name(parts.identifier);
        parameter.where = context.location(parts.identifier);
    }
    if (parts.default_argument)
        parameter.default_argument = context.location(parts.default_argument);
    parameters->append(parameter);
    return done;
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
Checked DeclarationRules::non_type_parameter(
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
    {
        EnteredScope earlier(context, region);
        type = decl_specifier_seq(written.decl_specifier_seq());
    }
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
    SyntaxElement refused = parts.declarator;
    if (parts.ellipsis)
        refused = parts.ellipsis;
    if (refused) {
        return context.not_yet(refused, "dcl.decl",
                               "this declarator of a template-parameter");
    }
    if (parts.identifier) {
        parameter.name = context.name(parts.identifier);
        parameter.where = context.location(parts.identifier);
    }
    if (parts.default_argument)
        parameter.default_argument = context.location(parts.default_argument);
    if (type->is_void()) {
        return context.ill_formed(parameter.where, "temp.param",
                                  "a non-type template parameter of type void");
    }
    parameter.type = type->stored();
    parameters->append(parameter);
    return done;
}

/* [temp.pre]/2: the declaration "shall declare or define a function, a
   class, or a variable"; [temp.pre]/5: "the init-declarator-list in the
   declaration shall contain at most one declarator" */
void DeclarationRules::templated_simple_declaration(
    syntax::SimpleDeclaration written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints)
{
    DeclSpecifiers leading{.attributes = written.attribute_specifier_seq()};
    SyntaxElement list = syntax::init_declarator_list(written);
    if (!list) {
        class_template(written.decl_specifier_seq(), parameters, constraints);
        return;
    }
    /* (the parser keeps one of more declarators as tokens) */
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(list, &declarators);
    syntax::InitDeclaratorParts parts =
        syntax::init_declarator_parts(declarators[0]);
    if (QualifiedId id = syntax::qualified_declarator_id(parts.declarator)) {
        auto named = declarator_region(id);
        if (!named)
            return;
        if (named->dependent) {
            if (constraints.requires_clause || constraints.joined ||
                parts.requires_clause) {
                context.not_yet(written, "temp.static",
                                "a constrained member defined outside its "
                                "class template");
                return;
            }
            (void)static_member_definition(written, id, parts, parameters);
            return;
        }
    }
    DeferredAccessCheck access(context);
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    auto type =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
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
    if (specifiers.storage.kind != StorageClass::None &&
        specifiers.storage.kind != StorageClass::Static &&
        specifiers.storage.kind != StorageClass::Extern) {
        context.not_yet(specifiers.storage.at, "basic.link",
                        "a template with a storage-class-specifier");
        return;
    }
    if (!parts.requires_clause)
        parts.requires_clause =
            syntax::simple_declaration_requires_clause(written);
    if (parts.requires_clause &&
        !trailing_constraint(RequiresClause(parts.requires_clause),
                             parts.declarator, constraints))
        return;
    auto meaning = declarator(parts.declarator, *type);
    access.collected();
    if (!meaning || !return_placeholder(specifiers, *meaning))
        return;
    meaning =
        entity_attributes(context, leading.attributes, specifiers.effects,
                          parts.gnu, *meaning, meaning->declared(false, false));
    if (!meaning)
        return;
    /* [dcl.fct]/12: a typedef-name's function type declares one too */
    meaning = through_function_type(*meaning);
    if (meaning->function) {
        if (parts.initializer) {
            context.not_yet(parts.initializer, "dcl.fct.def",
                            "an initializer of a function declarator");
            return;
        }
        if (!function_template_alone(*meaning, constraints))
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
        if (first && specifiers.storage.kind == StorageClass::Static)
            context.declared_static(pattern);
        if (specifiers.inline_)
            pattern.mark_inline(context);
        (void)noreturn_declared(*meaning, leading.attributes, pattern, first);
        return;
    }
    if (!defaults_in_order(parameters) ||
        (!(meaning->effects.symbol == SymbolAttributes()) &&
         !no_effects(context, meaning->effects)))
        return;
    /* (the declarator's type: an array's bound, a pointer) */
    Type declared_type = meaning->type;
    if (Checked made = TemplateRules(context).complete(declared_type); !made)
        return;
    if (!declared_type.is_complete()) {
        context.ill_formed(meaning->id, "basic.def",
                           "variable has incomplete type '{}'", declared_type);
        return;
    }
    if (!constexpr_variable(meaning->id, declared_type, specifiers.constexpr_,
                            static_cast<bool>(parts.initializer)))
        return;
    /* [temp.pre]/3: a variable template; its initializer analysed as far
       as it depends on no parameter, the pattern's, which each
       specialization's is substituted from ([temp.inst]/7) */
    Optional<Expression> initial;
    Optional<Type> deduced_later;
    if (declared_type.has_placeholder()) {
        /* [dcl.type.auto.deduct]/2.2: deduced here, or by each
           specialization when the initializer is type-dependent */
        auto analysed = placeholder_initializer(
            meaning->id, specifiers.placeholder, parts.initializer);
        if (!analysed)
            return;
        auto deduced = deduced_type(meaning->id, declared_type, *analysed);
        if (!deduced)
            return;
        initial = *analysed;
        if (deduced->completed.is_dependent())
            deduced_later = declared_type;
        declared_type = deduced->completed;
        if (!deduced_later) {
            InitializationRules initialization(
                context, {.kind = InitializedEntity::Kind::Variable,
                          .written = meaning->id});
            auto made =
                initialization.copy_initialize(declared_type, *analysed);
            if (!made)
                return;
            initial = *made;
        }
    } else if (parts.initializer) {
        InitializationRules initialization(
            context, {.kind = InitializedEntity::Kind::Variable,
                      .written = meaning->id});
        auto made = initialization.initialize(declared_type, parts.initializer);
        if (!made)
            return;
        initial = *made;
    }
    /* [basic.def]/2.2: with "the extern specifier ... and neither an
       initializer nor a function-body" it is no definition */
    bool defines = specifiers.storage.kind != StorageClass::Extern ||
                   static_cast<bool>(parts.initializer);
    auto declared = template_named(meaning->id, DeclarationKind::Variable,
                                   parameters, constraints, defines);
    if (!declared || (declared->pattern() && !defines))
        return;
    Variable pattern = context.declare_hidden_variable(
        context.scope(), context.location(meaning->id),
        context.name(meaning->id), declared_type,
        {.duration = StorageDuration::Static,
         .constexpr_ = specifiers.constexpr_.kind != ConstexprKind::None,
         .internal = specifiers.storage.kind == StorageClass::Static,
         .defined = defines,
         .inline_ = specifiers.inline_ ||
                    specifiers.constexpr_.kind != ConstexprKind::None,
         .constinit_ = static_cast<bool>(specifiers.constinit_)});
    if (deduced_later)
        context.deduced_when_instantiated(pattern, *deduced_later);
    if (initial)
        context.initialize_variable(pattern, *initial);
    declared->set_pattern(context, pattern);
}

Scope DeclarationRules::head_scope(Scope target,
                                   CheckedSpan<const TemplateParameter> head)
{
    /* (their names may differ from the class's; [temp.local]/7: a member of
       the class hides one) */
    ScratchFrame<TemplateParameter> visible(context.scratch);
    for (TemplateParameter parameter : head) {
        if (parameter.name && target.find(*parameter.name))
            parameter.name = none_value;
        visible.append(parameter);
    }
    EnteredScope in_class(context, target);
    return context.template_parameter_scope(visible);
}

/* [temp.static]/1: "A definition for a static data member or static data
   member template may be provided in a namespace scope enclosing the
   definition of the static member's class template": the pattern of each
   specialization's member's ([temp.inst]/3) */
Checked DeclarationRules::static_member_definition(
    syntax::SimpleDeclaration written, QualifiedId id,
    syntax::InitDeclaratorParts parts,
    const ScratchFrame<TemplateParameter> &parameters)
{
    for (TemplateParameter parameter : parameters)
        if (parameter.default_argument)
            return context.ill_formed(parameter.where, "temp.param",
                                      "cannot add a default template argument "
                                      "to the definition of a member of a "
                                      "class template");
    DeferredAccessCheck access(context);
    /* [temp.dep.type]/1: the current instantiation in the type too */
    auto named = qualifier(context, id.nested_name_specifier());
    if (!named)
        return named.failure();
    Restore<Optional<Declaration>> member(context.nesting.member_defined,
                                          context.nesting.member_defined);
    if (auto of = named->dependent->dependent_specialization())
        context.nesting.member_defined = of->of().pattern();
    DeclSpecifiers specifiers{.attributes = written.attribute_specifier_seq(),
                              .placeholder_allowed = true};
    auto type =
        decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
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
    if (Checked checked = static_outside_class(specifiers); !checked)
        return checked.failure();
    auto nominated = declarator_qualifier(id);
    if (!nominated)
        return nominated.failure();
    context.access_from = *nominated;
    EnteredScope entered(context, *nominated);
    Restore<bool> qualified(qualified_declarator, true);
    Scope head = head_scope(*nominated, parameters.span());
    Analysed<DeclaratorMeaning> meaning = [&] {
        EnteredScope in_head(context, head);
        return declarator(parts.declarator, *type);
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
        return no_previous_declaration(meaning->id, false, true);
    if (!previous->as_variable())
        return context.ill_formed(meaning->id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    Restore<Optional<Scope>> in_head(member_head, head);
    auto defined = variable_definition(meaning->id, meaning->type, specifiers,
                                       parts.initializer);
    if (!defined)
        return defined.failure();
    context.define_outside(*defined, static_cast<bool>(parts.initializer));
    return variable_effects(*defined, meaning->effects);
}

/* [class.static.data]/1: static is the member-declaration's, not of the
   definition outside the class ([impl.clang]'s message) */
Checked DeclarationRules::static_outside_class(const DeclSpecifiers &specifiers)
{
    if (specifiers.storage.kind != StorageClass::Static)
        return done;
    return context.ill_formed(specifiers.storage.at, "dcl.stc",
                              "'static' can only be specified inside the "
                              "class definition");
}

/* [temp.param]/14: "If a template-parameter of a class template, variable
   template, or alias template has a default template-argument, each
   subsequent template-parameter shall either have a default
   template-argument supplied or be a template parameter pack." */
Checked DeclarationRules::defaults_in_order(
    const ScratchFrame<TemplateParameter> &parameters)
{
    bool defaulted = false;
    for (TemplateParameter parameter : parameters) {
        if (defaulted && !parameter.default_argument && !parameter.pack) {
            return context.ill_formed(parameter.where, "temp.param",
                                      "a template parameter missing a default "
                                      "argument after one that has one");
        }
        defaulted = defaulted || parameter.default_argument;
    }
    return done;
}

/*
 * [temp.class]/1: "A class template defines the layout and operations for
 * an unbounded set of related types": a class-specifier or
 * elaborated-type-specifier, the whole declaration.  Its definition is
 * analysed as a class of the parameters' region (as far as it depends on no
 * parameter), whose name inside it is the class, as the
 * injected-class-name would be ([temp.local]/1).
 */
void DeclarationRules::class_template(
    syntax::DeclSpecifierSeq specifiers,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Restore<bool> none(context.collecting_obligations, false);
    /* [dcl.attr.grammar]: GNU attributes may follow the class-specifier,
       appertaining to the class */
    SyntaxElement only;
    uint32_t others = 0;
    for (SyntaxElement specifier : syntax::decl_specifiers(specifiers)) {
        if (!specifier.is_token() &&
            specifier.is(SyntaxKind::GnuAttributeSpecifier)) {
            /* (its alignment: class_attributes) */
            AttributeEffects effects;
            if (!attributes(context, specifier, AttributeSubject::Declared,
                            effects))
                return;
            if (!(effects.symbol.without_alignment() == SymbolAttributes()) ||
                effects.vector.at) {
                (void)no_effects(context, effects);
                return;
            }
            continue;
        }
        only = specifier;
        others++;
    }
    if (others != 1 || only.is_token()) {
        context.not_yet(specifiers, "dcl.pre",
                        "a template-declaration without declarators");
        return;
    }
    if (!defaults_in_order(parameters))
        return;
    DeclSpecifier(only).visit(Overloaded{
        [&](DeclSpecifier s) {
            context.not_yet(s, syntax_kind_subclause(s.kind()),
                            syntax_kind_name(s.kind()));
        },
        [&](ClassSpecifier s) {
            if (!s.class_head().identifier()) {
                /* [temp.class.spec]/1: a simple-template-id there */
                Optional<SimpleTemplateId> id;
                s.class_head().class_head_name().visit(Overloaded{
                    [&](ClassHeadName) {},
                    [&](SimpleTemplateId t) { id = t; },
                });
                if (!id) {
                    context.not_yet(s, "temp.class",
                                    "this class template's head");
                    return;
                }
                (void)partial_class_specialization(s, *id, parameters,
                                                   constraints);
                return;
            }
            auto declared = template_named(s.class_head().identifier(),
                                           DeclarationKind::Class, parameters,
                                           constraints, true);
            if (!declared)
                return;
            /* [temp.class]: the class specializations are made from */
            Restore<SyntaxElement> among(class_among, specifiers);
            (void)class_specifier(s, *declared);
        },
        [&](ElaboratedClassSpecifier s) {
            if (!s.identifier()) {
                context.not_yet(s, "dcl.type.elab",
                                "this elaborated-type-specifier");
                return;
            }
            (void)template_named(s.identifier(), DeclarationKind::Class,
                                 parameters, constraints, false);
        },
    });
}

/* [temp.pre]/2: a function template's definition */
void DeclarationRules::templated_function_definition(
    syntax::FunctionDefinition written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints)
{
    /* [temp.mem.func]/1: a member of a class template, defined outside
       it */
    QualifiedId qualified_id =
        syntax::qualified_declarator_id(syntax::function_declarator(written));
    if (qualified_id) {
        auto named = declarator_region(qualified_id);
        if (!named)
            return;
        /* [temp.mem]/1, [temp.pre]/2: a template of a namespace or of a
           class that is no template's, the head its own */
        if (!named->dependent) {
            DeferredAccessCheck access(context);
            auto nominated = declarator_qualifier(qualified_id);
            if (!nominated)
                return;
            context.access_from = *nominated;
            access.collected();
            EnteredScope entered(context, *nominated);
            Restore<bool> qualified(qualified_declarator, true);
            EnteredScope in_head(context,
                                 context.template_parameter_scope(parameters));
            function_template_definition(written, parameters, constraints);
            return;
        }
        if (constraints.requires_clause || constraints.joined ||
            written.requires_clause()) {
            context.not_yet(written, "temp.mem.func",
                            "a constrained member defined outside its class "
                            "template");
            return;
        }
        /* [temp.param]/12: no default template-argument here */
        for (TemplateParameter parameter : parameters)
            if (parameter.default_argument) {
                context.ill_formed(parameter.where, "temp.param",
                                   "cannot add a default template argument "
                                   "to the definition of a member of a class "
                                   "template");
                return;
            }
        (void)function_definition(written, parameters);
        return;
    }
    DeferredAccessCheck access(context);
    access.collected();
    function_template_definition(written, parameters, constraints);
}

/* the class or namespace a declarator-id's nested-name-specifier names (its
   names' access is checked where the member is declared) */
Analysed<Qualifier> DeclarationRules::declarator_region(QualifiedId id)
{
    uint32_t kept = context.deferred_access.size();
    Restore<bool> deferring(context.defer_access, true);
    auto named = qualifier(context, id.nested_name_specifier());
    context.deferred_access.resize(kept);
    return named;
}

void DeclarationRules::function_template_definition(
    syntax::FunctionDefinition written,
    const ScratchFrame<TemplateParameter> &parameters,
    TemplateConstraints constraints)
{
    if (written.virt_specifier_seq() ||
        (!written.decl_specifier_seq() && !qualified_declarator)) {
        context.not_yet(written, "temp.pre",
                        "this function template definition");
        return;
    }
    if (written.requires_clause() &&
        !trailing_constraint(written.requires_clause(),
                             syntax::function_declarator(written), constraints))
        return;
    /* [dcl.fct.def.general]/1: "The optional attribute-specifier-seq in a
       function-definition appertains to the function": to each
       specialization */
    Restore<bool> deferring(context.defer_access, true);
    DeclSpecifiers specifiers{.placeholder_allowed = true};
    Analysed<Type> return_type = Type::fundamental(FundamentalType::Void);
    if (written.decl_specifier_seq())
        return_type =
            decl_specifier_seq(written.decl_specifier_seq(), true, specifiers);
    if (!return_type)
        return;
    Restore<bool> constructor(constructor_declarator,
                              !written.decl_specifier_seq() ||
                                  specifiers.typeless);
    auto meaning =
        declarator(syntax::function_declarator(written), *return_type);
    context.defer_access = false;
    if (!meaning || !return_placeholder(specifiers, *meaning))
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
    if (!names_typeless(*meaning)) {
        context.not_yet(written, "temp.mem", "a constructor template");
        return;
    }
    if (specifiers.typedef_) {
        context.ill_formed(written.decl_specifier_seq(), "dcl.typedef",
                           "typedef in a function definition");
        return;
    }
    if (specifiers.storage.kind != StorageClass::None &&
        specifiers.storage.kind != StorageClass::Static &&
        specifiers.storage.kind != StorageClass::Extern) {
        context.not_yet(specifiers.storage.at, "basic.link",
                        "a template with a storage-class-specifier");
        return;
    }
    if (!meaning->function) {
        context.not_yet(written.declarator(), "dcl.fct.def.general",
                        "a function definition whose declarator declares "
                        "no function");
        return;
    }
    if (!function_template_alone(*meaning, constraints))
        return;
    auto declared =
        function_template_named(*meaning, parameters, constraints, true);
    if (!declared)
        return;
    bool first = !declared->pattern();
    Function pattern =
        function_pattern(*declared, *meaning, specifiers.constexpr_.kind, true);
    if (first && specifiers.storage.kind == StorageClass::Static)
        context.declared_static(pattern);
    /* [dcl.inline]/2: and so each specialization */
    if (specifiers.inline_)
        pattern.mark_inline(context);
    if (!noreturn_declared(*meaning, written.attribute_specifier_seq(), pattern,
                           first))
        return;
    if (written.function_body().deleted()) {
        (void)deleted_definition(written.function_body(), pattern, !first);
        return;
    }
    if (written.function_body().defaulted()) {
        (void)not_defaulted(written.function_body(),
                            ComparisonRules::is_comparison(pattern.name()));
        return;
    }
    /* [temp.res]/8: the definition is analysed once, into the pattern's
       body of dependent nodes ([temp.dep]) that each specialization's
       definition is instantiated from ([temp.inst]) */
    (void)function_body(written.function_body(), meaning->type,
                        meaning->parameters, pattern);
}

/* [temp.pre]: the function a function template's specializations are
   made from, declared once (a later declaration's parameters are the
   first's: [temp.over.link]) in the parameters' region, where no lookup
   finds it; a definition's parameters are kept for its body, whose names
   they are ([temp.over.link]/5: names do not matter), as a function's
   definition after its declaration */
Function DeclarationRules::function_pattern(Template declared,
                                            const DeclaratorMeaning &meaning,
                                            ConstexprKind constexpr_kind,
                                            bool definition)
{
    if (auto earlier = declared.pattern()) {
        if (!definition)
            context.drop_parameters(meaning.parameters);
        return *earlier->as_function();
    }
    Function pattern = context.declare_hidden_function(
        context.scope(), context.location(meaning.id),
        declared_name(meaning.id), meaning.type, meaning.parameters,
        constexpr_kind);
    declared.set_pattern(context, pattern);
    return pattern;
}

/* [temp.over.link]/1: "It is possible to overload function templates so
   that two different function template specializations have the same
   type": until their signatures are compared, a function template with
   parameters is analysed only as the first declaration of its name */
/* [abi:expressions]: a dependent template argument of `type`
   (through its compound types) that the mangler has no production for is
   refused here, where the function template is declared, not met while
   lowering (context/encodable.h) */
Checked DeclarationRules::signature_encodable(Type type, SyntaxElement at)
{
    if (auto pointer = type.as_pointer())
        return signature_encodable(pointer->pointee(), at);
    if (auto member = type.as_member_pointer()) {
        if (Checked c = signature_encodable(member->class_type(), at); !c)
            return c;
        return signature_encodable(member->member_type(), at);
    }
    if (auto reference = type.as_reference())
        return signature_encodable(reference->referred(), at);
    if (auto array = type.as_array()) {
        /* (a value-dependent bound is written as its expression) */
        if (array->has_dependent_bound() &&
            !encodable_expression(context.expression(array->dependent_bound())))
            return context.not_yet(at, "abi:expressions",
                                   "a function template whose signature has "
                                   "this dependent array bound");
        return signature_encodable(array->element(), at);
    }
    if (auto vector = type.as_vector()) {
        /* ([impl.clang] mangles no vector_size of a dependent type) */
        if (vector->has_dependent_size() &&
            (!vector->is_extended() || !encodable_expression(context.expression(
                                           vector->dependent_size()))))
            return context.not_yet(at, "abi:expressions",
                                   "a function template whose signature has "
                                   "this dependent vector type");
        return signature_encodable(vector->element(), at);
    }
    if (auto function = type.as_function_type()) {
        if (Checked c = signature_encodable(function->return_type(), at); !c)
            return c;
        for (Type parameter : function->parameter_types())
            if (Checked c = signature_encodable(parameter, at); !c)
                return c;
        return done;
    }
    auto written = type.as_dependent_specialization();
    if (!written)
        return done;
    for (TemplateArgument argument :
         context.specialization(*written).arguments()) {
        if (argument.kind == TemplateArgumentKind::Type) {
            if (Checked c =
                    signature_encodable(context.bound_type(argument.type), at);
                !c)
                return c;
            continue;
        }
        if (argument.kind == TemplateArgumentKind::Expression &&
            !encodable_expression(context.expression(*argument.dependent)))
            return context.not_yet(at, "abi:expressions",
                                   "a function template whose signature has "
                                   "this dependent template argument");
    }
    return done;
}

Checked DeclarationRules::function_template_alone(
    const DeclaratorMeaning &meaning, const TemplateConstraints &constraints)
{
    if (Checked encodable = signature_encodable(meaning.type, meaning.id);
        !encodable)
        return encodable;
    for (Parameter parameter : context.parameter_list(meaning.parameters))
        if (Checked encodable = signature_encodable(parameter.type, meaning.id);
            !encodable)
            return encodable;
    /* [abi:mangle.template-arg]: its constraints are part of its
       specializations' names (Mangler::constraint) */
    for (Optional<Expression> written :
         {constraints.requires_clause, constraints.trailing})
        if (written && !encodable_constraint(context, *written))
            return context.not_yet(meaning.id, "abi:mangle.template-arg",
                                   "a function template whose constraint has "
                                   "this expression");
    return done;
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

Analysed<Template> DeclarationRules::template_named(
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
    auto previous = context.scope().enclosing()->find(name);
    if (!previous) {
        Template declared = context.declare_template(context.location(id), name,
                                                     templated, parameters);
        declared.constrain(context, constraints);
        context.redeclare_template(declared, parameters, definition);
        return declared;
    }
    auto earlier = previous->as_template();
    /* [basic.scope.declarative]/4 */
    if (!earlier || earlier->templated() != templated)
        return context.ill_formed(id, "basic.scope.declarative",
                                  "redefinition as a different kind of "
                                  "entity");
    if (same_template_head(*earlier, parameters) != Equivalence::Same)
        return context.not_yet(id, "temp.over.link",
                               "a redeclaration with another template-head");
    /* [temp.over.link]/6: its constraints too (the first declaration's
       having none is part of it) */
    Equivalence same =
        TemplateRules(context).equivalent(earlier->constraints(), constraints);
    if (same == Equivalence::Unknown)
        return context.not_yet(id, "temp.over.link",
                               "a redeclaration whose requires-clause has "
                               "this dependent expression");
    if (same == Equivalence::Different)
        return context.ill_formed(id, "temp.over.link",
                                  "requires clause differs in template "
                                  "redeclaration");
    /* [basic.def.odr]/1 */
    if (definition && earlier->is_defined())
        return context.ill_formed(id, "basic.def.odr",
                                  "redefinition of a template");
    if (Checked checked = one_default_each(context, parameters, *earlier);
        !checked)
        return checked.failure();
    context.redeclare_template(*earlier, parameters, definition);
    return *earlier;
}

Analysed<Template> DeclarationRules::function_template_named(
    const DeclaratorMeaning &meaning,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints, bool definition)
{
    /* (the signature is analysed: the body has none) */
    context.collecting_obligations = false;
    SyntaxElement id = meaning.id;
    Name name = declared_name(id);
    for (TemplateParameter parameter : parameters)
        if (parameter.name && *parameter.name == name)
            return context.ill_formed(id, "temp.local",
                                      "a template parameter with the name "
                                      "of its template");
    /* (analysis is in the parameters' region: the template is a member of
       the scope around it) */
    Scope around = *context.scope().enclosing();
    Optional<Template> earlier;
    LookupResult found = context.lookup_in(around, name);
    for (auto it = found.begin(); it != found.end(); ++it) {
        Declaration d = *it;
        /* [basic.scope.declarative]/4: "they shall all refer to the same
           entity, or all refer to functions and function templates" (a
           class of the name is hidden by them: not analysed yet) */
        if (d.as_class() || d.as_enumeration())
            return context.not_yet(id, "basic.scope.hiding",
                                   "a function template of a class's or "
                                   "enumeration's name");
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
        Equivalence equivalence =
            equivalent_function_template(*t, meaning, parameters, constraints);
        if (equivalence == Equivalence::Unknown)
            return context.not_yet(id, "temp.over.link",
                                   "a function template whose signature has "
                                   "this dependent expression, redeclared or "
                                   "overloaded");
        if (equivalence == Equivalence::Different)
            continue;
        /* [namespace.udecl]/14: equivalent to one a using-declaration
           introduced */
        if (it.entry().is_using() && around.kind() == ScopeKind::Class) {
            context.hide_using(it.entry().introduction());
            continue;
        }
        if (it.entry().is_using())
            return context.not_yet(id, "namespace.udecl",
                                   "a function template equivalent to one "
                                   "from a using-declaration");
        earlier = t;
    }
    /* [dcl.meaning]/1 */
    if (!earlier && qualified_declarator) {
        EnteredScope named(context, around);
        return no_previous_declaration(id, true, definition);
    }
    if (!earlier && context.hidden_template(around, name))
        return context.not_yet(id, "temp.friend",
                               "a function template of the name of a friend "
                               "template defined in a class");
    if (!earlier) {
        Template declared = context.declare_template(
            context.location(id), name, DeclarationKind::Function, parameters);
        declared.constrain(context, constraints);
        context.redeclare_template(declared, parameters, definition);
        context.set_obligations(declared);
        return declared;
    }
    if (auto pattern = earlier->pattern())
        if (Checked same = same_exception_specification(
                id, *pattern->as_function(),
                context.parameter_list(meaning.parameters));
            !same)
            return same.failure();
    /* [basic.def.odr]/1: "No translation unit shall contain more than one
       definition of any ... template" (clang's words) */
    if (definition && earlier->is_defined()) {
        Failed failed = context.ill_formed(id, "basic.def.odr",
                                           "redefinition of '{}'", name);
        context.note(earlier->pattern()->where(),
                     "previous definition is here");
        return failed;
    }
    if (Checked checked = one_default_each(context, parameters, *earlier);
        !checked)
        return checked.failure();
    context.redeclare_template(*earlier, parameters, definition);
    return *earlier;
}

/* [temp.over.link]/7: "Two function templates are equivalent if they are
   declared in the same scope, have the same name, have equivalent
   template-heads, and have return types, parameter lists, and trailing
   requires-clauses (if any) that are equivalent" (TemplateRules::
   equivalent) */
Equivalence DeclarationRules::equivalent_function_template(
    Template earlier, const DeclaratorMeaning &meaning,
    const ScratchFrame<TemplateParameter> &parameters,
    const TemplateConstraints &constraints)
{
    Equivalence heads = same_template_head(earlier, parameters);
    if (heads == Equivalence::Different)
        return heads;
    Optional<Declaration> pattern = earlier.pattern();
    if (!pattern || !pattern->as_function())
        return Equivalence::Different;
    Function f = *pattern->as_function();
    Equivalence signatures = TemplateRules(context).equivalent(
        FunctionSignature{.returns = f.declared_return_type(),
                          .parameters = f.parameters(),
                          .constraints = earlier.constraints()},
        FunctionSignature{.returns = meaning.type,
                          .parameters =
                              context.parameter_list(meaning.parameters),
                          .constraints = constraints});
    if (signatures == Equivalence::Same)
        return heads;
    return signatures;
}

/* [temp.over.link]/6: "Two template-heads are equivalent if their
   template-parameter-lists have the same length, corresponding
   template-parameters are equivalent" (of one kind, both packs or none,
   a non-type one's types equivalent) */
Equivalence DeclarationRules::same_template_head(
    Template earlier, const ScratchFrame<TemplateParameter> &parameters)
{
    if (earlier.parameter_count() != parameters.size())
        return Equivalence::Different;
    Equivalence result = Equivalence::Same;
    uint32_t i = 0;
    for (TemplateParameter b : parameters) {
        TemplateParameter a = earlier.parameter(i++);
        if (a.kind != b.kind || a.pack != b.pack)
            return Equivalence::Different;
        if (a.kind != TemplateParameterKind::NonType)
            continue;
        Equivalence types = TemplateRules(context).equivalent(
            context.bound_type(a.type), context.bound_type(b.type));
        if (types == Equivalence::Different)
            return types;
        if (types == Equivalence::Unknown)
            result = types;
    }
    return result;
}

} // namespace cplusplus::sema2
