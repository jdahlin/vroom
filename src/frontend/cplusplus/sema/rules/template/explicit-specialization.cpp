/*
 * sema: [temp.expl.spec] explicit specializations of class and function
 * templates.
 */
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_basic;
import :rules_class;
import :rules_declaration;
import :rules_template;
import :context;

extern "C++" {

namespace cplusplus::sema
{

static Failed constrained_specialization(Context &context,
                                         SyntaxElement clause);
static Analysed<LookupResult> class_specialized(Context &context,
                                                NestedNameSpecifier qualifier,
                                                Name name, SyntaxElement at);

/* /16: `earlier`, a member template the class's instantiation declared,
   still has the class template's definition, which the explicit
   specialization being analysed replaces */
bool SpecializationRules::respecializes(Template earlier) const
{
    if (!place.specializes_member_template || !earlier.instantiated_from())
        return false;
    auto pattern = earlier.pattern();
    /* (a class template declared in the class and not defined) */
    if (!pattern)
        return true;
    if (auto f = pattern->as_function())
        return !f->body();
    return pattern == earlier.origin().pattern();
}

/*
 * [temp.expl.spec]/1:
 *
 *     explicit-specialization:
 *         'template' '<' '>' declaration
 */
Checked
SpecializationRules::explicit_specialization(ExplicitSpecialization written,
                                             Optional<MemberFunctionBody> &body)
{
    DeclarationPlace inside = place;
    inside.specialization_heads++;
    if (!place.specialization_head)
        inside.specialization_head = written;
    return SpecializationRules(rules, inside)
        .specialized_declaration(written, body);
}

/* ... the declaration after its `template <>` */
Checked
SpecializationRules::specialized_declaration(ExplicitSpecialization written,
                                             Optional<MemberFunctionBody> &body)
{
    Checked result = done;
    SyntaxElement declared = syntax::specialized_declaration(written);
    /* [temp.pre]/6 (a head within this one: that one is judged) */
    Optional<Declaration> owner = context.scope().owner();
    if (context.c_linkage() && !(owner && owner->as_class()) &&
        !syntax::TemplateDeclaration::accepts(declared.kind()) &&
        !ExplicitSpecialization::accepts(declared.kind()))
        return context.ill_formed(written, "temp.pre",
                                  "templates must have C++ linkage");
    /* (in a class) */
    if (MemberSimpleDeclaration::accepts(declared.kind())) {
        MemberSimpleDeclaration d(declared);
        ScratchFrame<SyntaxElement> declarators(context.scratch);
        syntax::member_declarators(d, &declarators);
        if (!declarators.empty())
            return explicit_member_specialization_declaration(d, declarators);
        if (d.attribute_specifier_seq())
            return context.not_yet(d, "temp.expl.spec",
                                   "this explicit-specialization");
        return explicit_type_specialization(d.decl_specifier_seq(), declared);
    }
    /* [dcl.fct]/18: an abbreviated function template has the template-head
       of its placeholders */
    auto clause =
        TemplateDeclarationRules(rules, place).abbreviated_clause(declared);
    if (!clause)
        return clause.failure();
    if (*clause)
        return abbreviated_specialization(written, declared);
    syntax::Declaration(declared).visit(Overloaded{
        /* [temp.expl.spec]/17: a "template <>" for each enclosing class
           template, and one for a member template */
        [&](ExplicitSpecialization inner) {
            result = explicit_specialization(inner, body);
        },
        /* /16: a member template of a class template's specialization,
           specialized: its definition outside the specialization, the
           head's parameters as deep as the template's own */
        [&](syntax::TemplateDeclaration inner) {
            ScratchFrame<TemplateParameter> none(context.scratch);
            EnteredScope specialized(
                context,
                context.template_parameter_scope(
                    none, static_cast<uint16_t>(place.specialization_heads)));
            DeclarationPlace inside = place;
            inside.specializes_member_template = true;
            TemplateDeclarationRules member(rules, inside);
            uint32_t errors = context.errors();
            if (context.scope().enclosing()->kind() == ScopeKind::Class)
                body = member.member_template(inner);
            else
                member.template_declaration(inner);
            if (context.errors() != errors)
                result = Failed{Failure::Diagnosed};
        },
        [&](syntax::Declaration other) {
            result = context.not_yet(other, "temp.expl.spec",
                                     "this explicit-specialization");
        },
        [&](OpaqueEnumDeclaration opaque) {
            result = explicit_enumeration_specialization(
                syntax::enum_head_parts(opaque), none_value);
        },
        [&](SimpleDeclaration d) {
            if (syntax::init_declarator_list(d)) {
                result = explicit_specialization_declaration(d);
                return;
            }
            if (d.attribute_specifier_seq()) {
                result = context.not_yet(d, "temp.expl.spec",
                                         "this explicit-specialization");
                return;
            }
            result = explicit_type_specialization(d.decl_specifier_seq(), d);
        },
        [&](FunctionDefinition d) {
            result = explicit_function_specialization(d, body);
        },
    });
    return result;
}

/* [temp.expl.spec]/15, /16: a member of `member_of` is declared with a
   'template<>' for each enclosing class that is an implicit instantiation,
   and one more if it is itself the specialization of a template */
Checked SpecializationRules::template_headers(Scope member_of, bool templated,
                                              SyntaxElement at)
{
    uint32_t needed = 0;
    if (templated)
        needed = 1;
    Optional<Class> implicit;
    for (Optional<Scope> around = member_of;
         around && around->kind() == ScopeKind::Class;) {
        Class c = *around->owner()->as_class();
        if (c.explicitly() == Explicitly::Specialized)
            break;
        if (c.specialization()) {
            needed++;
            implicit = c;
        }
        around = c.scope().outside_template_parameters();
    }
    if (place.specialization_heads < needed && place.heads && implicit)
        return context.ill_formed(at, "temp.expl.spec",
                                  "template parameter list matching the "
                                  "non-templated nested type '{}' should be "
                                  "empty ('template<>')",
                                  Type::of_class(*implicit));
    if (place.specialization_heads < needed)
        return context.ill_formed(at, "temp.expl.spec",
                                  "template specialization requires "
                                  "'template<>'");
    if (place.specialization_heads > needed)
        return context.ill_formed(place.specialization_head, "temp.expl.spec",
                                  "extraneous template parameter list in "
                                  "template specialization");
    return done;
}

bool SpecializationRules::dependent(Specialization made)
{
    bool found = false;
    for (TemplateArgument argument : made.arguments())
        found = found || context.is_dependent(argument);
    return found;
}

/* [temp.expl.spec]/3: whether an explicit specialization of `of`, written
   where the class template `of` is a member of is, is of each specialization
   of that class template: one like a partial specialization without template
   parameters, whose arguments the class's are substituted into */
bool SpecializationRules::kept_by_class_template(Template of)
{
    auto owner = of.scope().owner();
    return owner && owner->as_class() && owner->as_class()->is_pattern() &&
           context.scope() == of.scope();
}

/* [temp.expl.spec]/1: a class's or an enumeration's, of which
   `specifiers` is all the declaration has */
Checked SpecializationRules::explicit_type_specialization(
    syntax::DeclSpecifierSeq specifiers, SyntaxElement at)
{
    auto found =
        TemplateDeclarationRules(rules, place).sole_class_specifier(specifiers);
    if (!found)
        return Failed{Failure::Diagnosed};
    SyntaxElement only = *found;
    Optional<SimpleTemplateId> id;
    Optional<syntax::ClassSpecifier> specifier;
    Optional<SyntaxElement> class_keyword;
    /* (a class named qualified: a specialization of a namespace's
       template, or a member class of one) */
    NestedNameSpecifier qualifier{SyntaxElement()};
    SyntaxElement member;
    Optional<EnumSpecifier> enumeration;
    if (only && !only.is_token())
        DeclSpecifier(only).visit(Overloaded{
            [&](DeclSpecifier) {},
            [&](EnumSpecifier s) {
                member = s;
                enumeration = s;
            },
            [&](syntax::ClassSpecifier s) {
                s.class_head().class_head_name().visit(Overloaded{
                    [&](ClassHeadName h) {
                        auto parts = syntax::qualified_class_head_name(h);
                        if (!parts.nested_name_specifier)
                            return;
                        qualifier = parts.nested_name_specifier;
                        specifier = s;
                        class_keyword = syntax::class_key(s.class_head());
                        if (syntax::is_template_id(parts.class_name))
                            id = SimpleTemplateId(parts.class_name);
                        else
                            member = parts.class_name;
                    },
                    [&](SimpleTemplateId t) {
                        id = t;
                        specifier = s;
                        class_keyword = syntax::class_key(s.class_head());
                    },
                });
            },
            /* (declared, not defined) */
            [&](syntax::ElaboratedClassSpecifier s) {
                if (s.attribute_specifier_seq())
                    return;
                qualifier = s.nested_name_specifier();
                if (SimpleTemplateId named = s.simple_template_id())
                    id = named;
                else if (qualifier)
                    member = s.identifier();
                class_keyword = syntax::class_key(s);
            },
        });
    if (enumeration)
        return explicit_enumeration_specialization(
            syntax::enum_head_parts(*enumeration), enumeration);
    if (member && member.is_identifier())
        return explicit_member_class_specialization(
            *class_keyword, specifier, qualifier, member, specifiers);
    if (!id)
        return context.not_yet(at, "temp.expl.spec",
                               "this explicit-specialization");
    return explicit_class_specialization(*class_keyword, specifier, qualifier,
                                         *id, specifiers);
}

/* [temp.expl.spec]/7: "If a template, a member template or a member of a
   class template is explicitly specialized then that specialization shall
   be declared before the first use of that specialization that would
   cause an implicit instantiation to take place"; the class the
   specialization is, defined by the class-specifier (none: declared) */
Checked SpecializationRules::explicit_class_specialization(
    SyntaxElement class_keyword, Optional<syntax::ClassSpecifier> written,
    NestedNameSpecifier qualifier, SimpleTemplateId id, SyntaxElement among)
{
    SyntaxElement name_written = id.template_id().name();
    Name name = context.name(name_written);
    if (qualifier && context.scope().kind() == ScopeKind::Class)
        return context.ill_formed(name_written, "dcl.meaning",
                                  "non-friend class member '{}' cannot have a "
                                  "qualified name",
                                  name);
    auto found = class_specialized(context, qualifier, name, name_written);
    if (!found)
        return found.failure();
    Optional<Template> of;
    for (Declaration d : *found)
        if (!of)
            of = d.as_template();
    if (qualifier && of)
        rules.qualified_in_own_namespace(name_written,
                                         Declaration(*of).scope());
    if (!of || of->templated() != DeclarationKind::Class)
        return context.ill_formed(name_written, "temp.names",
                                  "'{}' is not a class template", name);
    if (Checked checked = may_specialize(id, *of); !checked)
        return checked;
    if (Checked counted = template_headers(of->scope(), true, id); !counted)
        return counted;
    /* /3: "in any scope in which the corresponding primary template may
       be defined": a namespace enclosing its template's ([namespace.memdef]
       /2), checked before anything is published */
    if (Checked checked = specialized_in_scope(*of, name_written); !checked)
        return checked;
    auto key = class_key(class_keyword);
    if (!key)
        return context.not_yet(id, "class.pre", "this class-head");
    /* /3: kept by the class template the primary template is a member of */
    if (kept_by_class_template(*of)) {
        ScratchFrame<TemplateParameter> none(context.scratch);
        EnteredScope head(context, context.template_parameter_scope(none));
        if (written)
            return partial_class_specialization(*written, id, none, {}, among);
        auto declared = partial_specialization(*of, id, none, {}, false);
        if (!declared)
            return declared.failure();
        return done;
    }
    ScratchFrame<SyntaxElement> items(context.scratch);
    template_argument_items(id.template_id().arguments(), &items);
    ScratchFrame<TemplateArgument> arguments(context.scratch);
    DeferredAccessCheck access(context);
    if (Checked checked = specialized_arguments(*of, items, id, &arguments);
        !checked)
        return checked.failure();
    access.collected();
    for (TemplateArgument argument : arguments)
        if (context.is_dependent(argument))
            return context.not_yet(id, "temp.spec.partial",
                                   "a partial specialization");
    AttributeEffects effects;
    if (written)
        if (Checked checked =
                ClassRules(rules, place)
                    .class_attributes(*written, effects, none_value, among);
            !checked)
            return checked;
    Specializations published(context);
    if (auto earlier = published.find(*of, arguments.span())) {
        Class made = *earlier->declaration().as_class();
        context.used_by.region = made.members();
        /* (declared again, or first declared after its definition) */
        if (!written && made.explicitly() == Explicitly::Specialized)
            return done;
        /* [basic.def.odr]/1 (clang: "redefinition of 'B<int>'") */
        if (made.explicitly() == Explicitly::Specialized && made.is_defined())
            return context.ill_formed(
                id, "basic.def.odr", "redefinition of '{}'", Declaration(made));
        /* /7 (clang: "explicit specialization of 'B<int>' after
           instantiation") */
        if (made.is_defined() ||
            made.instantiation() != Instantiation::NotBegun)
            return context.ill_formed(id, "temp.expl.spec",
                                      "explicit specialization of '{}' "
                                      "after instantiation",
                                      Declaration(made));
        /* [temp.inst]/2: only declared (named where a complete type was
           not needed): this definition is its */
        published.explicitly(made, Explicitly::Specialized);
        ClassRules(rules, place).note_displacement(id, made);
        if (!written)
            return done;
        effects.symbol.displacement = made.symbol_attributes().displacement;
        made.defined_with(context, *key);
        made.add_symbol_attributes(context, effects.symbol);
        EnteredScope in(context, made.scope());
        auto defined = ClassRules(rules, place).class_body(*written, made);
        if (!defined)
            return defined.failure();
        return done;
    }
    Class made = context.declare_hidden_class(of->scope(), context.location(id),
                                              name, *key);
    context.used_by.region = made.members();
    published.add(*of, arguments.span(), made);
    published.explicitly(made, Explicitly::Specialized);
    if (!written) {
        ClassRules(rules, place).note_displacement(id, made);
        return done;
    }
    made.add_symbol_attributes(context, effects.symbol);
    /* [basic.lookup.unqual]/7: the base-clause's names are looked up in the
       class or namespace the template is a member of */
    EnteredScope in(context, made.scope());
    auto defined = ClassRules(rules, place).class_body(*written, made);
    if (!defined)
        return defined.failure();
    return done;
}

/* the declarations of `name`, looked up where the nested-name-specifier
   nominates, if there is one ([basic.lookup.qual]) */
static Analysed<LookupResult> class_specialized(Context &context,
                                                NestedNameSpecifier qualifier,
                                                Name name, SyntaxElement at)
{
    if (!qualifier)
        return NameLookup(context).unqualified(name, at);
    DeferredAccessCheck access(context);
    auto region = nested_name_specifier(context, qualifier);
    if (!region)
        return region.failure();
    if (region->kind() == QualifiedRegion::Kind::Enumeration)
        return context.not_yet(at, "temp.expl.spec",
                               "this explicit-specialization");
    auto found = QualifiedNameRules(context).lookup(*region, name, at);
    access.waived();
    return found;
}

/* [temp.expl.spec]/1: a member class of a class template, specialized for
   one implicitly instantiated specialization: its definition is its own
   ([temp.expl.spec]/7) */
Checked SpecializationRules::explicit_member_class_specialization(
    SyntaxElement class_keyword, Optional<syntax::ClassSpecifier> written,
    NestedNameSpecifier qualifier, SyntaxElement id, SyntaxElement among)
{
    Name name = context.name(id);
    auto found = class_specialized(context, qualifier, name, id);
    if (!found)
        return found.failure();
    Optional<Class> declared;
    if (auto first = found->first())
        declared = first->as_class();
    if (!declared || !declared->instantiated_from())
        return context.ill_formed(id, "temp.expl.spec",
                                  "'{}' is not a member class of a class "
                                  "template specialization",
                                  name);
    if (Checked counted = template_headers(declared->scope(), false, id);
        !counted)
        return counted;
    if (!context.scope().encloses(declared->scope()))
        return context.ill_formed(id, "temp.expl.spec",
                                  "specialization of '{}' not in a namespace "
                                  "enclosing its class",
                                  name);
    auto key = class_key(class_keyword);
    if (!key)
        return context.not_yet(id, "class.pre", "this class-head");
    Specializations published(context);
    if (declared->explicitly() == Explicitly::Specialized) {
        if (written && declared->is_defined())
            return context.ill_formed(id, "basic.def.odr",
                                      "redefinition of '{}'", name);
    } else if (declared->is_defined()) {
        /* /7: before the first use that would instantiate it */
        return context.ill_formed(id, "temp.expl.spec",
                                  "explicit specialization of '{}' after "
                                  "instantiation",
                                  Declaration(*declared));
    }
    published.explicitly(*declared, Explicitly::Specialized);
    if (!written)
        return done;
    AttributeEffects effects;
    if (Checked checked =
            ClassRules(rules, place)
                .class_attributes(*written, effects, none_value, among);
        !checked)
        return checked;
    Class made = *declared;
    context.used_by.region = made.members();
    made.defined_with(context, *key);
    made.add_symbol_attributes(context, effects.symbol);
    EnteredScope in(context, made.scope());
    auto defined = ClassRules(rules, place).class_body(*written, made);
    if (!defined)
        return defined.failure();
    return done;
}

/* [temp.expl.spec]/1, /5, /7: a member enumeration of a class template's
   specialization, its enumerators the specialization's own; an
   opaque-enum-declaration declares that they will be */
Checked SpecializationRules::explicit_enumeration_specialization(
    const syntax::EnumHeadParts &head, Optional<EnumSpecifier> written)
{
    if (!head.qualified || head.attributes)
        return context.not_yet(head.key, "temp.expl.spec",
                               "this explicit-specialization");
    EnumHeadName qualified(head.name);
    Name name = context.name(qualified.identifier());
    DeferredAccessCheck access(context);
    auto region =
        nested_name_specifier(context, qualified.nested_name_specifier());
    if (!region)
        return region.failure();
    access.waived();
    if (region->kind() != QualifiedRegion::Kind::Class)
        return context.ill_formed(head.name, "temp.expl.spec",
                                  "'{}' is not a member enumeration of a "
                                  "class template specialization",
                                  name);
    Class of = *region->members().owner()->as_class();
    if (Checked made = TemplateRules(context).complete(of); !made)
        return made.failure();
    Optional<Enumeration> found;
    if (auto entry = region->members().find(name))
        found = entry->as_enumeration();
    if (Checked counted = template_headers(region->members(), false, head.name);
        !counted)
        return counted;
    if (!found || !found->instantiated_from())
        return context.ill_formed(head.name, "temp.expl.spec",
                                  "'{}' is not a member enumeration of a "
                                  "class template specialization",
                                  name);
    Enumeration e = *found;
    if (!context.scope().encloses(of.scope()))
        return context.ill_formed(head.name, "temp.expl.spec",
                                  "specialization of '{}' not in a namespace "
                                  "enclosing its class",
                                  name);
    /* (Defined without enumerators: an explicit specialization already
       declared it) */
    if (Declaration(e).is_defined() ||
        (e.instantiation() != Instantiation::NotBegun &&
         e.instantiation() != Instantiation::Defined))
        return context.ill_formed(head.name, "temp.expl.spec",
                                  "explicit specialization of '{}' after "
                                  "instantiation",
                                  Declaration(e));
    /* [dcl.enum]/3: the same enum-key and underlying type */
    Optional<Type> dependent;
    auto fixed = EnumerationRules(rules, place)
                     .enum_base(head.base, head.scoped, dependent);
    if (!fixed)
        return fixed.failure();
    if (e.is_scoped() != head.scoped || *fixed != e.underlying_type())
        return context.ill_formed(head.name, "dcl.enum",
                                  "'{}' redeclared with another enum-key or "
                                  "underlying type",
                                  name);
    if (!written) {
        Specializations(context).instantiation(e, Instantiation::Defined);
        return done;
    }
    EnteredScope in_class(context, region->members());
    return EnumeratorRules(context).enumerator_list(*written, e);
}

/* [temp.expl.spec]/1: an explicit specialization of a function template,
   the specialization deduced from its declaration's type
   ([temp.deduct.decl]) or named by a template-id; /14: "Whether an
   explicit specialization of a function or variable template is inline,
   constexpr, or an immediate function is determined by the explicit
   specialization and is independent of those properties of the
   template" */
Checked SpecializationRules::explicit_function_specialization(
    FunctionDefinition written, Optional<MemberFunctionBody> &deferred)
{
    if (written.virt_specifier_seq())
        return context.not_yet(written, "temp.expl.spec",
                               "this explicit specialization");
    SyntaxElement declarator_written = syntax::function_declarator(written);
    bool in_class = context.scope().kind() == ScopeKind::Class;

    DeferredAccessCheck access(context);
    DeclSpecifiers specifiers{.placeholder_allowed = true,
                              .thread_allowed = true};
    Analysed<Type> returns = Type::fundamental(FundamentalType::Void);
    if (written.decl_specifier_seq())
        returns =
            rules.decl_specifier_seq(written.decl_specifier_seq(), true,
                                     specifiers, {.deferred = place.deferred});
    else
        specifiers.typeless = true;
    if (!returns)
        return returns.failure();
    if (Checked checked = rules.not_thread_local(specifiers); !checked)
        return checked.failure();
    auto target = specialized_in(declarator_written);
    if (!target)
        return target.failure();
    EnteredScope entered(context, *target);
    auto meaning = rules.declarator(
        declarator_written, *returns,
        {.qualified = static_cast<bool>(
             syntax::qualified_declarator_id(declarator_written)),
         .specifiers = specifiers.written,
         .template_id = true,
         .deferred = place.deferred});
    access.waived();
    if (!meaning)
        return meaning.failure();
    if (Checked checked = ConstraintRules(rules).constrained(
            written.requires_clause(), meaning.in_place());
        !checked)
        return checked.failure();
    if (Checked named = specialized_typeless(specifiers, *meaning, *target);
        !named)
        return named.failure();
    if (Checked checked = rules.return_placeholder(specifiers, *meaning);
        !checked)
        return checked.failure();
    if (Checked taken = entity_attributes(
            context, written.attribute_specifier_seq(), specifiers.effects, {},
            meaning.in_place(), AttributeSubject::Function);
        !taken)
        return taken.failure();
    auto chosen = specialized_function(*meaning, specifiers);
    if (!chosen)
        return chosen.failure();
    if (in_class)
        Function(*chosen).mark_defined_in_class(
            context, static_cast<bool>(specifiers.inline_));
    context.used_by.entity = *chosen;
    /* (in a member template's specialization the template's own head
       follows) */
    if (!place.specializes_member_template)
        if (Checked counted = template_headers(
                chosen->scope(), chosen->specialization().has_value(),
                meaning->id);
            !counted)
            return counted;
    if (Checked checked = FunctionRules(rules).noreturn_declared(
            *meaning, written.attribute_specifier_seq(), *chosen, true);
        !checked)
        return checked.failure();
    /* [basic.def.odr]/1: two explicit specializations defined (clang:
       "redefinition of 'f<int>'") */
    if (chosen->body())
        return context.ill_formed(meaning->id, "basic.def.odr",
                                  "redefinition of '{}'", Declaration(*chosen));
    if (written.function_body().deleted()) {
        auto deleted = FunctionDefinitionRules(rules).deleted_definition(
            written.function_body(), *chosen, false);
        if (!deleted)
            return deleted.failure();
        return done;
    }
    /* (its own declarator, not one more of its template's) */
    if (!context.kept_declaration(chosen->where()))
        keep_function_declarator(context, *chosen, written);
    /* [class.mem]/7: a complete-class context */
    if (in_class) {
        deferred = MemberFunctionBody{.function = *chosen,
                                      .parameters = meaning->parameters,
                                      .body = written.function_body()};
        return done;
    }
    /* [dcl.fct.def.default]/5: a member's of a class template, defaulted for
       one specialization */
    if (written.function_body().defaulted() && chosen->object_class() &&
        !ComparisonRules::is_comparison(chosen->name())) {
        auto defaulted =
            FunctionDefinitionRules(rules).defaulted_after_declaration(
                written.function_body(), *chosen, meaning->parameters,
                context.location(meaning->id));
        if (!defaulted)
            return defaulted.failure();
        return done;
    }

    auto body = FunctionDefinitionRules(rules).function_body(
        written.function_body(), meaning->type, meaning->parameters, *chosen,
        context.location(meaning->id));
    if (!body)
        return body.failure();
    return done;
}

/* the region an explicit specialization's declarator-id is looked up in,
   its nested-name-specifier's when it has one */
Analysed<Scope> SpecializationRules::specialized_in(SyntaxElement declarator)
{
    QualifiedId id = syntax::qualified_declarator_id(declarator);
    if (!id)
        return context.scope();
    if (context.scope().kind() == ScopeKind::Class)
        return rules.qualified_member(id);
    auto nominated = rules.declarator_qualifier(
        id, DeclarationRules::QualifiedOf::Specialization);
    if (!nominated)
        return nominated;
    context.used_by.region = *nominated;
    return nominated;
}

/* [impl.clang] no_specializations (-Winvalid-specialization, an error by
   default): of a class template or, on its pattern, a function template */
Checked SpecializationRules::may_specialize(SyntaxElement at, Template of)
{
    SymbolAttributes asked = of.symbol_attributes();
    if (auto pattern = of.pattern())
        asked.merge(pattern->symbol_attributes());
    if (!asked.no_specializations)
        return done;
    Location where = context.location(at);
    const char *group = "invalid-specialization";
    if (asked.no_specializations_message)
        return context.extension_error(
            where, group, "'{}' cannot be specialized: {}", of.name(),
            *asked.no_specializations_message);
    return context.extension_error(where, group, "'{}' cannot be specialized",
                                   of.name());
}

/* the specialization of a function template, or of a member function of a
   class template ([temp.expl.spec]/1), `meaning` declares, now explicit */
Analysed<Function>
SpecializationRules::specialized_function(const DeclaratorMeaning &meaning,
                                          const DeclSpecifiers &specifiers)
{
    if (specifiers.typedef_ || specifiers.friend_ || specifiers.virtual_ ||
        specifiers.explicit_)
        return context.not_yet(meaning.id, "temp.expl.spec",
                               "an explicit specialization with these "
                               "specifiers");
    TemplateDeclarationRules(rules, place)
        .storage_of_specialization(specifiers);
    if (auto owner = context.scope().owner();
        owner && owner->as_class() && meaning.place.qualified)
        TemplateDeclarationRules(rules, place)
            .storage_outside_class(specifiers, *owner->as_class(),
                                   DeclarationKind::Function);
    if (!meaning.function)
        return context.not_yet(meaning.id, "temp.expl.spec",
                               "an explicit specialization of a variable "
                               "template");
    /* [dcl.constexpr]/1: "A function or static data member declared with
       the constexpr or consteval specifier is implicitly an inline function
       or variable" */
    SpecializationDeclared own{.constexpr_kind = specifiers.constexpr_.kind,
                               .inline_ = specifiers.inline_ ||
                                          specifiers.constexpr_.kind !=
                                              ConstexprKind::None};
    /* /3, [namespace.memdef]/2: declared by an unqualified name, of a
       template of the namespace it is declared in or of one of its inline
       namespace set (clang matches no other); by a qualified one, of the
       region it names */
    auto named = named_specialization(meaning, own, context.scope());
    if (!named)
        return named.failure();
    SyntaxElement id = named->id;
    Optional<Function> chosen = named->chosen;
    uint32_t matches = named->matches;
    Name name = named->name;
    /* (clang: "no function template matches function template
       specialization 'f'") */
    if (auto owner = context.scope().owner();
        !matches && owner && Declaration(*owner).is_pattern())
        return context.ill_formed(id, "temp.expl.spec",
                                  "no candidate function template was found "
                                  "for dependent member function template "
                                  "specialization");
    if (matches != 1)
        return context.ill_formed(id, "temp.expl.spec",
                                  "no function template matches function "
                                  "template specialization '{}'",
                                  name);
    if (auto specialization = chosen->specialization())
        if (Checked checked = may_specialize(id, specialization->of());
            !checked)
            return checked.failure();
    /* /7: declared before its first use that would instantiate it, and
       before an explicit instantiation of it (clang: "explicit
       specialization of 'f<int>' after instantiation") */
    if (chosen->explicitly() != Explicitly::Specialized &&
        (chosen->body() || chosen->instantiation() != Instantiation::NotBegun ||
         chosen->explicitly() != Explicitly::No))
        return context.ill_formed(id, "temp.expl.spec",
                                  "explicit specialization of '{}' after "
                                  "instantiation",
                                  Declaration(*chosen));
    if (auto made = chosen->specialization();
        made && kept_by_class_template(made->of()) && dependent(*made))
        context.kept_specializations.append(
            {.function = chosen->index(), .of = chosen->index()});
    if (chosen->explicitly() == Explicitly::Specialized) {
        if (Checked same = same_constexpr(context, id, *chosen,
                                          specifiers.constexpr_.kind);
            !same)
            return same.failure();
        if (Checked same =
                FunctionRules(rules, place.deferred)
                    .same_exception_specification(
                        id, *chosen, context.parameter_list(meaning.parameters),
                        meaning.effects.symbol.nothrow);
            !same)
            return same.failure();
        if (specifiers.inline_)
            Function(*chosen).mark_inline(context);
        return *chosen;
    }
    /* [except.spec]/4: a member's is the one its class was instantiated with
       (a function template's: deduction compared them) */
    if (!chosen->specialization())
        if (Checked same =
                FunctionRules(rules, place.deferred)
                    .same_exception_specification(
                        id, *chosen, context.parameter_list(meaning.parameters),
                        meaning.effects.symbol.nothrow);
            !same)
            return same.failure();
    /* one declared before (a member with its class, a template's by a
       call's overload resolution) has its template's properties, made
       before this declaration's (/14) */
    Function(*chosen).declare_constexpr(context, own.constexpr_kind);
    Function(*chosen).declare_inline(
        context, own.inline_ || own.constexpr_kind != ConstexprKind::None);
    Specializations(context).explicitly(*chosen, Explicitly::Specialized);
    return *chosen;
}

/* [temp.expl.spec]/1: one declared, not defined, or a static data member's */
Checked SpecializationRules::explicit_specialization_declaration(
    SimpleDeclaration written)
{
    ScratchFrame<SyntaxElement> declarators(context.scratch);
    syntax::init_declarators(syntax::init_declarator_list(written),
                             &declarators);
    syntax::InitDeclaratorParts parts =
        syntax::init_declarator_parts(declarators[0]);
    SyntaxElement clause = parts.requires_clause;
    if (!clause)
        clause = syntax::simple_declaration_requires_clause(written);
    if (clause)
        return constrained_specialization(context, clause);
    if (declarators.size() != 1)
        return context.not_yet(written, "temp.expl.spec",
                               "this explicit-specialization");
    return specialization_declarator(written.decl_specifier_seq(),
                                     written.attribute_specifier_seq(),
                                     {.declarator = parts.declarator,
                                      .initializer = parts.initializer,
                                      .gnu = parts.gnu},
                                     written);
}

/* [temp.expl.spec]/3 (CWG727): the same in the member-specification, its
   member-declarator ([class.mem]) */
Checked SpecializationRules::explicit_member_specialization_declaration(
    syntax::MemberSimpleDeclaration written,
    const ScratchFrame<SyntaxElement> &declarators)
{
    if (SyntaxElement clause = syntax::member_requires_clause(written))
        return constrained_specialization(context, clause);
    SyntaxElement member = declarators[0];
    SpecializationDeclarator parts{.declarator = member};
    if (!member.is_token() &&
        MemberDeclaratorWithParts::accepts(member.kind())) {
        MemberDeclaratorWithParts with(member);
        syntax::MemberDeclaratorParts p = syntax::member_declarator_parts(with);
        if (with.pure_specifier() || p.bit_field || p.virt_specifiers ||
            with.attribute_specifier_seq())
            return context.not_yet(written, "temp.expl.spec",
                                   "this explicit-specialization");
        parts.declarator = p.declarator;
        parts.initializer = p.initializer;
    }
    if (declarators.size() != 1)
        return context.not_yet(written, "temp.expl.spec",
                               "this explicit-specialization");
    return specialization_declarator(written.decl_specifier_seq(),
                                     written.attribute_specifier_seq(), parts,
                                     written);
}

/* [dcl.type]/3: an explicit specialization in `target` without a
   type-specifier declares a constructor, a destructor or a conversion
   function */
Checked
SpecializationRules::specialized_typeless(const DeclSpecifiers &specifiers,
                                          const DeclaratorMeaning &meaning,
                                          Scope target)
{
    bool constructor_name =
        specifiers.typeless && target.kind() == ScopeKind::Class &&
        !syntax::destructor_declarator_id(meaning.id) &&
        context.name(syntax::unqualified_name(meaning.id).name) ==
            target.owner()->name();
    /* [class.ctor]/1 (CWG1435): "out-of-line constructor ... cannot have
       template arguments" (clang) */
    if (constructor_name && meaning.function &&
        syntax::is_template_id(meaning.id))
        return context.ill_formed(meaning.id, "class.ctor",
                                  "a constructor's declarator-id shall not be "
                                  "a template-id");
    if (rules.names_typeless(specifiers.typeless, meaning))
        return done;
    /* [class.qual]/2 (CWG147): "the name is instead considered to name the
       constructor of class C", which A<int>::A<int>(A<int>::a) then takes
       for the type of a variable */
    if (constructor_name)
        return context.ill_formed(
            syntax::unqualified_name(meaning.id).name, "class.qual",
            "qualified reference to '{}' is a constructor name rather than a "
            "type in this context",
            target.owner()->name());
    return rules.no_constructor(meaning);
}

Checked SpecializationRules::specialization_declarator(
    syntax::DeclSpecifierSeq written_specifiers,
    AttributeSpecifierSeq attributes, const SpecializationDeclarator &parts,
    SyntaxElement written)
{

    DeferredAccessCheck access(context);
    DeclSpecifiers specifiers{.attributes = attributes,
                              .placeholder_allowed = true,
                              .class_template_allowed = true,
                              .thread_allowed = true};
    /* [class.ctor]/1, [class.dtor]/1: a constructor's, a destructor's or a
       conversion function's has no decl-specifier-seq */
    Analysed<Type> type = Type::fundamental(FundamentalType::Void);
    if (written_specifiers)
        type = rules.decl_specifier_seq(written_specifiers, true, specifiers,
                                        {.deferred = place.deferred});
    else
        specifiers.typeless = true;
    if (!type)
        return type.failure();
    auto target = specialized_in(parts.declarator);
    if (!target)
        return target.failure();
    EnteredScope entered(context, *target);
    auto meaning = rules.declarator(
        parts.declarator, *type,
        {.qualified = static_cast<bool>(
             syntax::qualified_declarator_id(parts.declarator)),
         .specifiers = specifiers.written,
         .template_id = true,
         .deferred = place.deferred});
    access.waived();
    if (!meaning)
        return meaning.failure();
    if (Checked named = specialized_typeless(specifiers, *meaning, *target);
        !named)
        return named;
    if (Checked taken = entity_attributes(
            context, specifiers.attributes, specifiers.effects, parts.gnu,
            meaning.in_place(), meaning->declared(false, false));
        !taken)
        return taken.failure();
    if (!meaning->function)
        return specialized_static_member(*meaning, specifiers,
                                         parts.initializer);
    if (Checked checked = rules.not_thread_local(specifiers); !checked)
        return checked.failure();
    if (Checked checked = rules.return_placeholder(specifiers, *meaning);
        !checked)
        return checked.failure();
    if (parts.initializer)
        return context.not_yet(parts.initializer, "dcl.fct.def",
                               "an initializer of a function declarator");
    auto declared = specialized_function(*meaning, specifiers);
    context.drop_parameters(meaning->parameters);
    if (!declared)
        return declared.failure();
    context.used_by.entity = *declared;
    if (!place.specializes_member_template)
        if (Checked counted = template_headers(
                declared->scope(), declared->specialization().has_value(),
                meaning->id);
            !counted)
            return counted;
    return FunctionRules(rules).noreturn_declared(
        *meaning, specifiers.attributes, *declared, true);
}

/* [temp.expl.spec]/15: "An explicit specialization of a static data member
   of a template or an explicit specialization of a static data member
   template is a definition if the declaration includes an initializer;
   otherwise, it is a declaration." */
Checked
SpecializationRules::specialized_static_member(const DeclaratorMeaning &meaning,
                                               const DeclSpecifiers &specifiers,
                                               SyntaxElement initializer)
{
    /* /1: a variable template's */
    if (!meaning.id.is_token()) {
        if (specifiers.typedef_ || specifiers.friend_ || specifiers.typeless)
            return context.not_yet(meaning.id, "temp.expl.spec",
                                   "this explicit-specialization");
        return VariableTemplateRules(rules, place)
            .explicit_variable_specialization(meaning, specifiers, initializer);
    }
    Name name = context.name(meaning.id);
    Optional<Variable> member;
    if (auto found = context.scope().find(name))
        member = found->as_variable();
    if (member && !member->instantiated_from())
        if (Checked counted =
                template_headers(context.scope(), false, meaning.id);
            !counted)
            return counted;
    if (meaning.place.qualified && !context.scope().find(name))
        return rules.no_previous_declaration(meaning, false, true);
    if (!member || !member->instantiated_from())
        return context.not_yet(meaning.id, "temp.expl.spec",
                               "this explicit-specialization");
    if (Checked checked = VariableRules(rules).thread_redeclared(
            specifiers, meaning.id, *member);
        !checked)
        return checked.failure();
    TemplateDeclarationRules(rules, place)
        .storage_of_specialization(specifiers);
    if (!initializer)
        TemplateDeclarationRules(rules, place)
            .storage_outside_class(specifiers,
                                   *member->scope().owner()->as_class(),
                                   DeclarationKind::Variable);
    if (Checked counted = template_headers(context.scope(), false, meaning.id);
        !counted)
        return counted;
    /* /7 (clang's message) */
    if (member->explicitly() != Explicitly::Specialized &&
        (member->instantiation() != Instantiation::NotBegun ||
         member->explicitly() != Explicitly::No))
        return context.ill_formed(meaning.id, "temp.expl.spec",
                                  "explicit specialization of '{}' after "
                                  "instantiation",
                                  Declaration(*member));
    /* (an initializer in the class, not of an inline member, is still the
       specialization's: [class.static.data]/4) */
    Variable declared = *member->instantiated_from()->as_variable();
    bool in_class = declared.initializer() && !declared.is_inline() &&
                    !declared.is_initialized_outside();
    if (member->explicitly() != Explicitly::Specialized && !in_class)
        context.forget_definition(*member);
    context.declare_inline(*member, static_cast<bool>(specifiers.inline_));
    /* (its array bound is its own, not what the template's definition
       gave the member) */
    auto own = meaning.type.as_array();
    auto given = member->type().as_array();
    if (own && given && member->explicitly() != Explicitly::Specialized &&
        own->element() == given->element())
        context.complete_variable_type(*member, meaning.type);
    Specializations(context).explicitly(*member, Explicitly::Specialized);
    if (!initializer) {
        auto same = VariableRules(rules).variable_redeclaration(
            meaning.id, *member, meaning.type, false, false, false);
        if (!same)
            return same.failure();
        return VariableRules(rules).variable_effects(*same, meaning.effects);
    }
    auto defined = VariableRules(rules).variable_definition(
        meaning.id, meaning.type, specifiers, initializer);
    if (!defined)
        return defined.failure();
    return VariableRules(rules).variable_effects(*defined, meaning.effects);
}

/* [dcl.decl]/4: "The optional requires-clause in an init-declarator or
   member-declarator shall be present only if the declarator declares a
   templated function" */
static Failed constrained_specialization(Context &context, SyntaxElement clause)
{
    return context.ill_formed(clause, "dcl.decl",
                              "explicit specialization cannot have a trailing "
                              "requires clause unless it declares a function "
                              "template");
}

/* whether `f`, declared by an unqualified name in `here`, is a member of
   `here`: of its namespace or of an inline namespace of it
   ([namespace.def]/7) */
bool SpecializationRules::in_namespace_of(Scope here, Declaration d)
{
    for (Optional<Scope> region = d.scope(); region;
         region = region->enclosing()) {
        if (*region == here)
            return true;
        Optional<Declaration> owner = region->owner();
        if (!owner || !owner->as_namespace() ||
            !owner->as_namespace()->is_inline())
            return false;
    }
    return false;
}

Checked SpecializationRules::specialized_arguments(
    Template of, const ScratchFrame<SyntaxElement> &written, SyntaxElement at,
    ScratchFrame<TemplateArgument> *out, bool leading)
{
    DeferredAccessCheck access(context);
    Checked checked = TemplateArgumentRules(rules).template_arguments(
        of, written, at, out, leading);
    access.waived();
    return checked;
}

Analysed<SpecializationRules::NamedSpecialization>
SpecializationRules::named_specialization(
    const DeclaratorMeaning &meaning, Optional<SpecializationDeclared> own,
    Optional<Scope> here,
    Optional<CheckedSpan<const TemplateArgument>> made_arguments,
    Optional<Class> granting)
{
    Optional<SyntaxElement> specified;
    SyntaxElement id = meaning.id;
    if (syntax::is_template_id(id)) {
        specified = id;
        id = syntax::unqualified_name(id).name;
    }
    NamedSpecialization named{.id = id,
                              .name = rules.declared_name(meaning, id)};
    ParameterList declared = context.parameter_list(meaning.parameters);
    /* [temp.expl.spec]/21: "Default function arguments shall not be
       specified" for an explicit specialization, and [temp.friend]/8: nor
       where a friend declaration names one.  [temp.explicit] has no such rule:
       an explicit instantiation's is accepted and means nothing, as in clang
       and GCC */
    bool instantiated = !own && !granting;
    for (Parameter parameter : declared)
        if (parameter.has_default && !instantiated)
            return context.ill_formed(parameter.where, "temp.expl.spec",
                                      "a default argument where a "
                                      "specialization of '{}' is named",
                                      named.name);
    ScratchFrame<Declaration> found(context.scratch);
    if (named.name.is_constructor() || named.name.is_destructor()) {
        for (Declaration d : context.declared_in(context.scope(), named.name))
            found.append(d);
    } else {
        NameLookup lookup(context);
        /* (one that takes the declared parameters is found alone) */
        Context::SearchedWith searched = {.count = declared.size(),
                                          .is_call = true};
        uint32_t given = 0;
        for (Parameter parameter : declared)
            if (given < searched.operands.size())
                searched.operands[given++] = parameter.type.stored();
        auto looked_up = context.watch()
                             ? ArgumentDependentLookup::found_for(
                                   context, lookup, none_value, named.name,
                                   context.location(named.id), searched)
                             : lookup.unqualified(named.name, named.id);
        if (!looked_up)
            return looked_up.failure();
        for (Declaration d : *looked_up)
            found.append(d);
    }
    /* [temp.mem]/2: the member that is no template, unless a template-id
       (or a "template <>" of its own) says otherwise */
    if (!specified && meaning.place.template_id &&
        !specializes_member_template())
        if (Checked checked = specialized_member(meaning, found.span(), named);
            !checked)
            return checked.failure();
    if (named.matches)
        return named;
    ScratchFrame<SyntaxElement> items(context.scratch);
    if (specified)
        if (SyntaxElement list = syntax::unqualified_name(*specified).arguments)
            template_argument_items(list, &items);
    TemplateRules templates(context);
    OwnedArray<Template> left;
    for (Declaration d : found) {
        auto t = d.as_template();
        if (!t || t->templated() != DeclarationKind::Function ||
            (here && !in_namespace_of(*here, *t)))
            continue;
        /* OPTIMIZATION: one the declared type does not fit is not ordered
           among the others: that is two deductions for each of them, and
           <ostream> names a specialization of some thirty operator<< */
        ScratchFrame<Deduced> deduced(context.scratch);
        if (!specified && !made_arguments &&
            !templates.deduced_from_declaration(*t, meaning.type, declared, {},
                                                deduced))
            continue;
        left.append(*t);
    }
    /* [temp.deduct.decl]/2: of several that match, the one partial ordering
       selects: the most specialized are tried first, and after a match only
       those it is not more specialized than (a specialization is made with
       `own` of the one chosen alone) */
    constexpr uint32_t whole = TemplateRules::whole_type;
    Optional<Template> best;
    /* (the class's arguments decide whether the constraints of the ones
       that matched so far hold) */
    bool undecided = false;
    while (!left.empty()) {
        uint32_t next = 0;
        for (uint32_t i = 1; i < left.size(); i++)
            if (templates.more_specialized(left[i], left[next], whole))
                next = i;
        Template t = left[next];
        left[next] = left[left.size() - 1];
        left.resize(left.size() - 1);
        if (best && !undecided && templates.more_specialized(*best, t, whole))
            continue;
        /* [temp.deduct]/2: a template the explicit arguments do not fit is
           not the one */
        ScratchFrame<TemplateArgument> given(context.scratch);
        /* (a friend's, its arguments made for a specialization already) */
        if (made_arguments) {
            for (const TemplateArgument &argument : *made_arguments)
                given.append(argument);
        } else if (specified) {
            /* [basic.lookup.unqual]/10: "if the name is part of a
               template-argument in the declarator-id, the look up is as
               described for unqualified names in the definition of the class
               granting friendship" */
            Scope around = context.scope();
            if (granting)
                around = granting->members();
            EnteredScope in(context,
                            meaning.place.arguments_in.value_or(around));
            Diagnostics::Trap trap(context);
            Checked checked = done;
            if (meaning.place.template_id)
                checked =
                    specialized_arguments(t, items, *specified, &given, true);
            else
                checked = TemplateArgumentRules(rules).template_arguments(
                    t, items, *specified, &given, true);
            if (!checked && checked.failure().why == Failure::Unsupported)
                return checked.failure();
            if (!checked)
                continue;
        }
        Optional<SpecializationDeclared> with;
        if (!best)
            with = own;
        /* [temp.expl.spec]/12: a member's cv-qualifiers and ref-qualifier are
           of its type */
        auto pattern = t.pattern();
        if (pattern && pattern->as_function() &&
            !(pattern->as_function()->parameters().object_qualifiers() ==
              declared.object_qualifiers()))
            continue;
        Restore<bool> later(templates.constraints_later,
                            kept_by_class_template(t));
        templates.constraints_undecided = false;
        auto made = templates.declared_specialization(t, meaning.type, declared,
                                                      given.span(), with);
        if (!made)
            return made.failure();
        if (!*made)
            continue;
        if (undecided && templates.more_specialized(*best, t, whole)) {
            context.kept_specializations.append(
                {.function = named.chosen->index(), .of = (*made)->index()});
            undecided = templates.constraints_undecided;
            continue;
        }
        if (!best && templates.constraints_undecided) {
            undecided = true;
            context.kept_specializations.append(
                {.function = (*made)->index(), .of = (*made)->index()});
        }
        if (!best) {
            named.chosen = *made;
            best = t;
        }
        named.matches++;
    }
    return named;
}

/* [temp.expl.spec]/17: whether the explicit specialization has a
   "template <>" more than the class template specializations its member is
   in: then the member is a template */
bool SpecializationRules::specializes_member_template() const
{
    uint32_t enclosing = 0;
    for (Optional<Scope> s = context.scope(); s; s = s->enclosing()) {
        auto owner = s->owner();
        if (!owner || !owner->as_class())
            continue;
        Class c = *owner->as_class();
        if (c.specialization() && c.explicitly() != Explicitly::Specialized)
            enclosing++;
    }
    return place.specialization_heads > enclosing;
}

/* [temp.explicit]/4: the member function of a class template specialization
   of the declared type */
Checked
SpecializationRules::specialized_member(const DeclaratorMeaning &meaning,
                                        CheckedSpan<const Declaration> found,
                                        NamedSpecialization &named)
{
    ParameterList declared = context.parameter_list(meaning.parameters);
    OwnedArray<Function> left;
    for (Declaration d : found) {
        auto f = d.as_function();
        if (!f || !d.instantiated_from() ||
            !(f->declared_return_type() == meaning.type))
            continue;
        ParameterList of = f->parameters();
        if (!(of.object_qualifiers() == declared.object_qualifiers()) ||
            of.variadic() != declared.variadic())
            continue;
        auto theirs = of.begin();
        auto mine = declared.begin();
        while (theirs != of.end() && mine != declared.end() &&
               (*theirs).type == (*mine).type) {
            ++theirs;
            ++mine;
        }
        if (theirs != of.end() || mine != declared.end())
            continue;
        /* [temp.expl.spec]/14 (CWG 2406) and [temp.explicit]/10: of the
           members whose constraints hold, the most constrained */
        auto satisfied = TemplateRules(context).satisfies(*f, f->where());
        if (!satisfied)
            return satisfied.failure();
        if (!*satisfied)
            continue;
        left.append(*f);
    }
    named.matches = left.size();
    named.chosen =
        ConstraintOrder(context).most_constrained({left.data(), left.size()});
    if (named.chosen)
        named.matches = 1;
    return done;
}

} // namespace cplusplus::sema

} // extern "C++"
