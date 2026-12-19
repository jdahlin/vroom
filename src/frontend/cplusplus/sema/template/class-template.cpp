/*
 * class-template.cpp: [temp.class] Class templates: a class template's
 * definition and declaration.
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/*
 * [temp.class]/1: "A class template defines the layout and operations for
 * an unbounded set of related types."  One defined at namespace scope
 * (template<class T> struct S { ... };): its class-specifier is analysed
 * per specialization (instantiate_class), the template's name bound to a
 * held entity that a simple-template-id finds (template_type).
 */
namespace
{
/* the first token of a dynamic-exception-specification in n, UINT32_MAX if
   none */
TokenIndex first_dynamic_specification(SyntaxElement n)
{
    if (n.is_token())
        return TokenIndex{UINT32_MAX};
    if (n.dynamic_exception_specification())
        return n.first_token();
    for (auto c : n.elements()) {
        TokenIndex found = first_dynamic_specification(c);
        if (found != TokenIndex{UINT32_MAX})
            return found;
    }
    return TokenIndex{UINT32_MAX};
}

} // namespace

AnalysisResult SemanticAnalysis::class_template_definition(SyntaxRef n,
                                                           SyntaxRef specifier)
{
    sema::Scope outer = current_scope;
    OwnedArray<SyntaxRef> parameters;
    /* class-head: class-key identifier base-clause_opt */
    if (!specifier.size() ||
        !first_element(specifier.elements()).is(SyntaxKind::ClassHead))
        return not_supported_because(n, "temp.class",
                                     "a class template with no class-head");
    auto head = first_element(specifier.elements());
    SyntaxElement head_name = class_head_name(head);
    bool specialization =
        head_name && head_name.is(SyntaxKind::SimpleTemplateId);
    /* class-head-name: nested-name-specifier_opt class-name, the class-name
       a simple-template-id: a partial specialization of a member of a
       namespace or class ([temp.class.spec]/1) */
    if (head_name && head_name.qualified_class_head_name() &&
        head_name.size() == 2 &&
        last_element(head_name.elements()).is(SyntaxKind::SimpleTemplateId))
        specialization = true;
    uint32_t called = 0;
    if (!specialization && head_name && head_name.is_token() &&
        tokens[head_name.token()].kind == TokenKind::Identifier)
        called = tokens.identifier(head_name.token());
    /* [class.friend]/2: while its template-head and parameters are
       analysed, a friend class template of its name is the befriended
       entity (restored after: a head may hold another) */
    ScopedValue<ClassHeadContext> head_context(
        friend_head, {.scope = outer, .name = called});
    VTRY(r, template_head_parameters(n, parameters, true, true, specialization,
                                     true));
    /* a partial specialization's requires-clause is checked where it is
       matched (matching_specialization); the primary's where a
       specialization is named (template_type) */
    if (specialization) {
        return class_specialization_definition(n, specifier, parameters);
    }
    if (auto qualified = head_name.qualified_class_head_name()) {
        if (!qualified.nested_name_specifier() || !qualified.identifier())
            return not_supported_because(n, "temp.class",
                                         "a qualified class template head with "
                                         "no qualifier or identifier");
        VTRY_VALUE(ns,
                   nested_name_specifier(qualified.nested_name_specifier()));
        if (!is_class_entity(ns.entity) &&
            !is_namespace(declared_or_none(ns.entity)))
            return not_supported_because(n, "temp.class",
                                         "a qualified class template in a "
                                         "scope not a class or namespace");
        outer = ns.entity;
        head_name = qualified.identifier();
    }
    if (!head_name.is_token() ||
        tokens[head_name.token()].kind != TokenKind::Identifier)
        return not_supported_because(
            n, "temp.class",
            "a class template head whose name is not an identifier");
    uint32_t name = tokens.identifier(head_name.token());
    /* [temp.pre]/7: "A class template shall not have the same name as any
       other template, class, function, variable, enumeration, enumerator,
       namespace, or type in the same scope" */
    if (const Optional<sema::Declared> same = outer.bound(name);
        same && same->enclosing() == outer &&
        same->entity().kind == Entity::Kind::Enumerator)
        return ill_formed_at_token(head_name.token(),
                                   "a class template shall not have the same "
                                   "name as an enumerator in the same scope",
                                   "temp.pre");
    /* [temp.mem]/3: "A member function template shall not be virtual.":
       diagnosed in the definition, which is analysed only per
       specialization (member_function_template's check) */
    if (specifier.is(SyntaxKind::ClassSpecifier))
        for (auto member :
             specifier.class_specifier().member_specification().elements()) {
            if (!member.is(SyntaxKind::TemplateDeclaration) ||
                member.size() != 2 ||
                !last_element(member.elements())
                     .is(SyntaxKind::MemberDeclaration,
                         SyntaxKind::FunctionDefinition))
                continue;
            SyntaxRef inner = last_element(member.elements());
            uint32_t lead = leading_gnu_attributes(inner);
            if (lead >= inner.size() || !first_element(inner.elements(lead))
                                             .is(SyntaxKind::DeclSpecifierSeq))
                continue;
            for (auto x : first_element(inner.elements(lead)).elements())
                if (x.is(StandardKeyword::Virtual))
                    return ill_formed_at_token(
                        x.token(),
                        "a member function template shall not be virtual",
                        "temp.mem");
        }
    /* [namespace.udecl]/3: a member using-declaration's
       nested-name-specifier names a base class, never a namespace: an
       error of the definition, the namespace being found whatever the
       arguments (the leading name no template parameter, member of the
       class or of a base whose members are known) */
    if (specifier.is(SyntaxKind::ClassSpecifier)) {
        SyntaxRef parameter_list = first_element(n.elements());
        SyntaxRef base_clause;
        for (SyntaxElement c : first_element(specifier.elements()).elements())
            if (c.is(SyntaxKind::BaseClause))
                base_clause = c;
        auto mentioned = [&](SyntaxRef where, uint32_t identifier) {
            for (TokenIndex t = where.first_token(); t < where.end_token(); t++)
                if (tokens[t].kind == TokenKind::Identifier &&
                    tokens.identifier(t) == identifier)
                    return true;
            return false;
        };
        /* every base a class whose members are known: none declares the
           name */
        auto bases_lack = [&](uint32_t identifier) {
            if (!base_clause)
                return true;
            for (TokenIndex t = base_clause.first_token();
                 t < base_clause.end_token(); t++) {
                if (tokens[t].kind != TokenKind::Identifier)
                    continue;
                if (mentioned(parameter_list, tokens.identifier(t)))
                    return false;
                LookupResult b = lookup_unqualified(tokens.identifier(t),
                                                    LookupFilter::Types);
                if (b.unknown || b.ambiguous || !b.entity ||
                    entity_table[b.entity].kind != Entity::Kind::ClassType ||
                    !entity_table[b.entity].defined)
                    return false;
                LookupResult in =
                    lookup_qualified(scope_at(index_of(b.entity)), identifier,
                                     LookupFilter::Any);
                if (in.entity || in.unknown || in.ambiguous)
                    return false;
            }
            return true;
        };
        for (auto member :
             specifier.class_specifier().member_specification().elements()) {
            if (!member.is(SyntaxKind::UsingDeclaration))
                continue;
            SyntaxRef u = member;
            TokenIndex t = u.first_token();
            if (tokens[t].kind == TokenKind::Keyword)
                t = t + 1;
            if (tokens[t].kind != TokenKind::Identifier ||
                !SyntaxElement::from_token(t + 1).is(
                    PreprocessingOpOrPunc::ColonColon))
                continue;
            uint32_t leading = tokens.identifier(t);
            if (mentioned(parameter_list, leading))
                continue;
            bool member_named = false;
            for (TokenIndex k = specifier.first_token();
                 k < specifier.end_token(); k++)
                if (tokens[k].kind == TokenKind::Identifier &&
                    tokens.identifier(k) == leading &&
                    !SyntaxElement::from_token(k + 1).is(
                        PreprocessingOpOrPunc::ColonColon))
                    member_named = true;
            if (member_named || !bases_lack(leading))
                continue;
            LookupResult found =
                lookup_unqualified(leading, LookupFilter::Scopes);
            if (found.entity && !found.unknown && !found.ambiguous &&
                is_namespace(found.entity))
                return ill_formed_at_token(
                    t,
                    "in a using-declaration used as a member-declaration, "
                    "each using-declarator shall have a nested-name-specifier "
                    "naming a base class of the class being defined",
                    "namespace.udecl");
        }
    }
    /* [diff.cpp14.except]/1: a dynamic-exception-specification of a member
       is an error of the template's definition (clang diagnoses it
       there), whatever the arguments; the members are analysed per
       specialization */
    if (!tokens.files.behavior.has(
            LanguageFeature::DynamicExceptionSpecifications)) {
        TokenIndex dynamic = first_dynamic_specification(specifier);
        if (dynamic != TokenIndex{UINT32_MAX}) {
            VTRY(dr,
                 recoverable_extension_used(
                     DiagnosticId::SemaDynamicExceptionSpecification, dynamic));
        }
    }
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, name, index,
                                         scope, first));
    /* [temp.res]/6: the members' constructs that depend on no template
       parameter, checked here */
    class_template_definition_checks(n, specifier, name, outer, first,
                                     parameters.size());
    if (specifier.is(SyntaxKind::ClassSpecifier))
        template_member_elaborated_classes(specifier, outer, first,
                                           parameters.size());
    /* the definition of a class template declared before
       (class_template_declaration): its record, defined now */
    /* [enum.udecl]/1: "The elaborated-enum-specifier shall not name a
       dependent type": an error of the template's definition, whatever
       its arguments ([temp.res]/8), so diagnosed here; the members are
       analysed per specialization.  A nested-name-specifier that begins
       with one of the template's parameters names a dependent type
       ([temp.dep.type]/9). */
    if (specifier.is(SyntaxKind::ClassSpecifier))
        for (auto member :
             specifier.class_specifier().member_specification().elements()) {
            if (!member.is(SyntaxKind::UsingEnumDeclaration) ||
                member.size() != 3 ||
                !first_element(member.elements(1))
                     .is(SyntaxKind::ElaboratedEnumSpecifier))
                continue;
            SyntaxElement elaborated_enum_specifier =
                first_element(member.elements(1));
            SyntaxElement nested_name_specifier =
                first_element(elaborated_enum_specifier.elements(1));
            if (!nested_name_specifier.is(SyntaxKind::NestedNameSpecifier))
                continue;
            TokenIndex leading = nested_name_specifier.first_token();
            if (tokens[leading].kind != TokenKind::Identifier)
                continue;
            uint32_t leading_name = tokens.identifier(leading);
            for (auto &parameter :
                 template_parameter_entities.run(first, parameters.size()))
                if (entity_table[parameter].name == leading_name)
                    return ill_formed_at_token(
                        leading,
                        "the elaborated-enum-specifier of a "
                        "using-enum-declaration shall not name a dependent "
                        "type",
                        "enum.udecl");
        }
    Optional<sema::Declared> prior = outer.bound(name);
    TemplateRef declared = class_template_of(prior);
    if (prior && declared &&
        function_templates[declared].name == index_of(prior) &&
        !function_templates[declared].definition &&
        !function_templates[declared].primary) {
        const FunctionTemplate d = function_templates[declared];
        /* [temp.over.link]/6: the same template-head, its requires-clause
           equivalent (/7) */
        if (entity_table[d.entity].enclosing != outer ||
            d.parameter_count != parameters.size() ||
            !same_template_parameters(first, d.first_parameter,
                                      d.parameter_count) ||
            !same_constraints(d.declaration, n))
            return not_supported_because(n, "temp.class",
                                         "a class template definition that "
                                         "differs from its declaration");
        /* [dcl.align]/5: the alignment of the declaration applies to the
           class; a definition that names none is not analysed */
        if (d.alignas_declared) {
            bool named = false;
            for (TokenIndex t = head.first_token(); t < head.end_token(); t++)
                if (SyntaxElement::from_token(t).is(StandardKeyword::Alignas))
                    named = true;
            if (!named)
                return not_supported_because(
                    n, "temp.class",
                    "a class template definition without its declaration's "
                    "alignas");
        }
        VTRY(merged, merge_template_defaults(n, d.first_parameter, first,
                                             d.parameter_count, true));
        for (auto &parameter :
             template_parameter_entities.run(first, d.parameter_count))
            if (entity_table[parameter].kind != Entity::Kind::TemplateEntity)
                entity_table[parameter].template_record = declared;
        FunctionTemplate &record = function_templates[declared];
        record.declaration = n;
        record.definition = specifier;
        record.first_parameter = first;
        VTRY(tagged, class_head_abi_tag(specifier, record.abi_tag));
        entity_table[d.entity].defined = true;
        entity_table.add_declaration(d.entity, n);
        return AnalysisResult::WellFormed;
    }
    /* [temp.param]/14: "If a template-parameter of a class template ...
       has a default template-argument, each subsequent template-parameter
       shall either have a default template-argument supplied or be a
       template parameter pack" */
    for (size_t i = 1; i < parameters.size(); i++)
        if (template_parameter_has_default(parameters[i - 1]) &&
            !template_parameter_has_default(parameters[i]) &&
            !template_parameter_is_pack(first + static_cast<uint32_t>(i)))
            return ill_formed(parameters[i],
                              "each template-parameter after one with a "
                              "default template-argument shall have one",
                              "temp.param");
    /* [temp.inst]/15's specifications are instantiated by nothing yet: a
       definition whose own needs itself without end is refused rather
       than accepted (its body is not analysed here) */
    if (noexcept_needs_itself(n.first_token(), n.end_token(), name))
        return not_supported_because(
            n, "temp.inst",
            "an exception specification that needs itself through its own "
            "template");
    FunctionTemplate record =
        new_template(name, outer, n, index, first, parameters.size());
    entity_table[record.entity].defined = true;
    record.definition = specifier;
    record.is_class = true;
    VTRY(tagged, class_head_abi_tag(specifier, record.abi_tag));
    /* the name, held: one bound already declares something else too (a
       class, another template's forward declaration) */
    Optional<sema::Declared> held = outer.bound(name);
    if (held) {
        record.unusable = true;
        entity_table[held].kind = Entity::Kind::None;
        note_held(*held);
        entity_table[held].held_by_template = true;
        for (FunctionTemplate &other : function_templates)
            if (other.name == index_of(held))
                other.unusable = true;
        record.name = index_of(held);
    } else {
        record.name = make_held_name(name, outer);
        entity_table.bind(outer, name, record.name);
    }
    new_template(record);
    return AnalysisResult::WellFormed;
}

/*
 * [temp.param]/10: "The set of default template-arguments available for use
 * with a template ... is obtained by merging the default arguments from all
 * prior declarations of the template", those of a redeclaration (its
 * parameters from first) joining the record d's.  /12: "A template-parameter
 * shall not be given default template-arguments by two different
 * declarations."  /14 on the merged set.
 */
AnalysisResult SemanticAnalysis::redeclared_template_defaults(
    SyntaxRef n, const FunctionTemplate &d, uint32_t first, bool defined,
    bool trailing)
{
    bool any = false;
    for (uint32_t i = 0; i < d.parameter_count; i++) {
        if (!template_parameter_has_default(
                template_parameter_nodes[first + i]))
            continue;
        if (template_parameter_has_default(
                template_parameter_nodes[d.first_parameter + i]))
            return ill_formed(
                n,
                "a template-parameter shall not be given default "
                "template-arguments by two different declarations",
                "temp.param");
        any = true;
    }
    if (!any)
        return AnalysisResult::WellFormed;
    /* [temp.param]/10: the defaults of a redeclaration after the definition
       count for the uses after it (no earlier use could have used one) */
    for (uint32_t i = 0; i < d.parameter_count; i++) {
        if (!template_parameter_has_default(
                template_parameter_nodes[first + i]))
            continue;
        template_parameter_nodes[d.first_parameter + i] =
            template_parameter_nodes[first + i];
        template_parameter_default_names[d.first_parameter + i] = first;
    }
    /* [temp.param]/14: of a class, variable or alias template */
    for (uint32_t i = 1; trailing && i < d.parameter_count; i++)
        if (template_parameter_has_default(
                template_parameter_nodes[d.first_parameter + i - 1]) &&
            !template_parameter_has_default(
                template_parameter_nodes[d.first_parameter + i]) &&
            !template_parameter_is_pack(d.first_parameter + i))
            return not_supported_because(n, "temp.param",
                                         "merged defaults with a parameter "
                                         "lacking one after a defaulted one");
    return AnalysisResult::WellFormed;
}

TokenIndex SemanticAnalysis::template_abi_tag(sema::Declared e) const
{
    const Entity &x = entity_table[e];
    if (x.kind != Entity::Kind::ClassType || !x.instantiation)
        return TokenIndex{};
    auto t = instantiations[x.instantiation].template_entity;
    if (!t || !entity_table[t].template_record)
        return TokenIndex{};
    return function_templates[entity_table[t].template_record].abi_tag;
}

/* [abi:mangle.abi-tag] the abi_tag of a class template's definition, which
   names its specializations, those never completed too */
AnalysisResult SemanticAnalysis::class_head_abi_tag(SyntaxRef specifier,
                                                    TokenIndex &tag)
{
    if (!specifier.is(SyntaxKind::ClassSpecifier))
        return AnalysisResult::WellFormed;
    auto head = specifier.class_specifier().class_head();
    if (!head)
        return AnalysisResult::WellFormed;
    /* (only an attribute that names it is read: the others are the
       specializations' definitions') */
    OwnedArray<SyntaxRef> written;
    for (auto c : head.elements()) {
        if (c.is(SyntaxKind::GnuAttributeSpecifier)) {
            written.append(c);
        } else if (c.is(SyntaxKind::AttributeSpecifierSeq)) {
            for (auto each : c.elements())
                if (each.is(SyntaxKind::GnuAttributeSpecifier))
                    written.append(each);
        }
    }
    ScopedValue<bool> only_tag(reading_abi_tag_only, true);
    for (SyntaxRef a : written) {
        GnuAttributeSet gnu;
        VTRY(r, gnu_attribute_specifier(a, gnu));
        if (gnu.abi_tag)
            tag = gnu.abi_tag;
    }
    return AnalysisResult::WellFormed;
}

/*
 * [temp.class]/1 with [dcl.type.elab]/2: template<class T> struct S; (a
 * class-key and an identifier).  The first declares the template, whose
 * definition comes later (class_template_definition completes its
 * record); a specialization named before then is an incomplete class
 * (instantiate_class).  Another declaration of the same template-head
 * declares it again ([temp.over.link]/6's equivalent heads), its default
 * template-arguments merged with the earlier ones ([temp.param]/10).
 */
AnalysisResult
SemanticAnalysis::class_template_declaration(SyntaxRef n, SyntaxRef elaborated)
{
    sema::Scope outer = current_scope;
    /* [impl.clang] preferred_name in the attributes after the class-key of
       a redeclaration (libc++'s basic_string): its tokens */
    bool preferred_names_valid = false;
    if (elaborated.size() >= 2 &&
        first_element(elaborated.elements()).is_token() &&
        last_element(elaborated.elements()).is_identifier()) {
        TokenIndex name_at = last_element(elaborated.elements()).token();
        if (name_at > first_element(elaborated.elements()).token() + 1)
            if (Optional<sema::Declared> held =
                    outer.bound(tokens.identifier(name_at)))
                if (TemplateRef ct = class_template_of(held))
                    preferred_names_valid = note_preferred_names(
                        template_name_of(function_templates[ct].entity),
                        first_element(elaborated.elements()).token() + 1,
                        name_at);
    }
    /* (or qualified: class-key nested-name-specifier simple-template-id ;,
       class_specialization_definition) */
    bool qualified_partial =
        elaborated.size() == 3 &&
        first_element(elaborated.elements()).is_token() &&
        first_element(elaborated.elements(1))
            .is(SyntaxKind::NestedNameSpecifier) &&
        first_element(elaborated.elements(2)).is(SyntaxKind::SimpleTemplateId);
    if ((elaborated.size() == 2 &&
         first_element(elaborated.elements()).is_token() &&
         first_element(elaborated.elements(1))
             .is(SyntaxKind::SimpleTemplateId)) ||
        qualified_partial) {
        /* [temp.class.spec]/6: declared where the primary template may be
           defined, which a class's member-declaration by a qualified name
           is not (clang: "non-friend class member cannot have a qualified
           name") */
        if (qualified_partial &&
            entity_table[outer].kind == Entity::Kind::ClassType)
            return ill_formed(first_element(elaborated.elements(1)),
                              "a partial specialization declared in a class "
                              "by a qualified name",
                              "temp.class.spec");
        /* [temp.class.spec]/1: template<class A> class S<bool, A>; a
           partial specialization declared, its definition later */
        StandardKeyword k = first_element(elaborated.elements()).keyword();
        if (k != StandardKeyword::Class && k != StandardKeyword::Struct)
            return not_supported_because(
                n, "temp.class.spec",
                "a partial specialization declaration of a union or enum");
        OwnedArray<SyntaxRef> list;
        VTRY(r, template_head_parameters(n, list, true, true, true, true));
        return class_specialization_definition(n, elaborated, list);
    }
    /* the attribute-specifier-seq after the class-key, left out when none
       changes what vcc generates ([dcl.type.elab]/1), its arguments
       messages (clang checks preferred_name's against the template) */
    uint32_t at = 1;
    bool alignment_declared = false;
    if (elaborated.is(SyntaxKind::ElaboratedTypeSpecifier)) {
        SyntaxElement seq =
            ElaboratedClassSpecifier(elaborated).attribute_specifier_seq();
        bool only_alignment = seq && seq.is(SyntaxKind::AttributeSpecifierSeq,
                                            SyntaxKind::AlignmentSpecifier);
        if (seq && seq.is(SyntaxKind::AttributeSpecifierSeq))
            for (auto k : seq.elements())
                only_alignment =
                    only_alignment && k.is(SyntaxKind::AlignmentSpecifier);
        if (only_alignment) {
            /* [dcl.align]/1: alignas on a class template's declaration;
               the definition names it again (declared_alignment) */
            alignment_declared = true;
            at = 2;
        } else if (seq && class_head_attributes_without_effect(seq) &&
                   (attribute_arguments_are_messages(seq) ||
                    preferred_names_valid)) {
            /* (preferred_name's argument is a typedef-name, recorded by
               note_preferred_names above) */
            at = 2;
        } else if (seq && !seq.is_token()) {
            /* [ext:gnu_attributes] visibility("hidden") (libc++'s
               _LIBCPP_HIDDEN; _LIBCPP_HIDE_FROM_ABI also has
               exclude_from_explicit_instantiation and abi_tag) on the declaration of a class template: it
               names no member yet, and the partial specializations and the
               definition carry their own attributes ([temp.class.spec]/1),
               which class_specifier reads; nothing is generated here */
            GnuAttributeSet gnu;
            bool only_gnu = true;
            if (seq.is(SyntaxKind::GnuAttributeSpecifier)) {
                VTRY(g, gnu_attribute_specifier(seq, gnu));
            } else if (seq.is(SyntaxKind::AttributeSpecifierSeq)) {
                for (auto each : seq.elements())
                    only_gnu =
                        only_gnu && each.is(SyntaxKind::GnuAttributeSpecifier);
                for (auto each : seq.elements()) {
                    if (only_gnu) {
                        VTRY(g, gnu_attribute_specifier(each, gnu));
                    }
                }
            } else {
                only_gnu = false;
            }
            if (only_gnu && !gnu.aligned && !gnu.section && !gnu.gnu_priority &&
                !gnu.gnu_cleanup && gnu.gnu_flags &&
                !gnu.gnu_flags.without(gnu_class_template_declaration_flags))
                at = 2;
        }
    }
    if (elaborated.size() != at + 1 ||
        !first_element(elaborated.elements()).is_token() ||
        !first_element(elaborated.elements(at)).is_identifier())
        return not_supported_because(
            n, "temp.class",
            "a class template declaration of an unhandled form");
    StandardKeyword key = first_element(elaborated.elements()).keyword();
    if (key != StandardKeyword::Class && key != StandardKeyword::Struct &&
        key != StandardKeyword::Union)
        return not_supported_because(
            n, "temp.class",
            "a class template declaration with an unhandled class-key");
    OwnedArray<SyntaxRef> parameters;
    /* [temp.pre]/9: a requires-clause in its template-head */
    uint32_t name =
        tokens.identifier(first_element(elaborated.elements(at)).token());
    ScopedValue<ClassHeadContext> head_context(friend_head,
                                               {.scope = outer, .name = name});
    VTRY(r, template_head_parameters(n, parameters, true, true, false, true));
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, name, index,
                                         scope, first));
    Optional<sema::Declared> held = outer.bound(name);
    if (held) {
        /* a redeclaration of the template */
        TemplateRef ct = class_template_of(held);
        /* a name a declaration not analysed holds (a class template whose
           definition was refused): nothing is known to differ */
        if (!ct && entity_table[held].kind == Entity::Kind::None) {
            AnalysisResult refused = not_supported_because(
                n, "temp.class",
                "a class template declaration of a name a declaration not "
                "analysed holds");
            last_unsupported_held_by(held);
            return refused;
        }
        if (!ct || function_templates[ct].name != index_of(held) ||
            function_templates[ct].primary)
            return ill_formed(n,
                              "a class template declaration of a "
                              "name declared as something else",
                              "temp.class");
        const FunctionTemplate d = function_templates[ct];
        if (entity_table[d.entity].enclosing != outer ||
            d.parameter_count != parameters.size() ||
            !same_template_parameters(first, d.first_parameter,
                                      d.parameter_count) ||
            !same_constraints(d.declaration, n))
            return ill_formed(
                n, "a class template redeclaration that differs from the first",
                "temp.class");
        VTRY(added, redeclared_template_defaults(
                        n, d, first, static_cast<bool>(d.definition)));
        if (alignment_declared)
            function_templates[ct].alignas_declared = true;
        entity_table.add_declaration(d.entity, n);
        return AnalysisResult::WellFormed;
    }
    /* [temp.param]/14 (a later declaration may not supply the defaults
       before) */
    if (default_missing_after_one(parameters))
        return ill_formed(
            n,
            "if a template-parameter of a class template has a default "
            "argument, each subsequent template-parameter shall have one",
            "temp.param");
    FunctionTemplate record =
        new_template(name, outer, n, index, first, parameters.size());
    record.is_class = true;
    record.alignas_declared = alignment_declared;
    hold_template_name(record, name, outer);
    return AnalysisResult::WellFormed;
}

/*
 * [basic.scope.pdecl]/7.2: an elaborated-type-specifier class-key
 * identifier in a member's declaration (not a friend's) declares the
 * identifier as a class-name "in the smallest namespace or block scope
 * that contains the declaration", where lookup finds no type of the name
 * ([basic.lookup.elab]/2).  The members of a class template are analysed
 * per specialization, but the class is declared by the template's
 * definition [impl.clang]: the members' parameter-declaration-clauses
 * and decl-specifier-seqs are read for it here.
 */
void SemanticAnalysis::template_member_elaborated_classes(
    SyntaxRef specifier, sema::Scope outer, uint32_t first,
    size_t parameter_count)
{
    sema::Scope around = outer.innermost_namespace();
    auto members = specifier.class_specifier().member_specification();
    /* the class-head: the template's own name (its injected-class-name,
       [temp.local]/1, is not registered yet), and no base clause, whose
       non-dependent bases' member classes lookup would find
       ([class.member.lookup]) */
    uint32_t template_name = 0;
    for (TokenIndex t = specifier.first_token(); t < members.first_token();
         t++) {
        if (is_operator(tokens[t], PreprocessingOpOrPunc::Colon))
            return;
        if (!template_name && tokens[t].kind == TokenKind::Identifier)
            template_name = tokens.identifier(t);
    }
    /* the names the template itself declares as member classes, which
       [basic.lookup.elab] finds first */
    OwnedArray<uint32_t> own;
    for (auto member : members.elements()) {
        /* class-key identifier followed by ;, {, : or an identifier
           (final: a member class declared or defined; a member of that
           type is taken as one too) */
        TokenIndex t = member.first_token();
        StandardKeyword key = syntax_parser.keyword_of(tokens[t]);
        if ((key != StandardKeyword::Class && key != StandardKeyword::Struct &&
             key != StandardKeyword::Union) ||
            t + 2 >= member.end_token() ||
            tokens[t + 1].kind != TokenKind::Identifier)
            continue;
        const Token &after = tokens[t + 2];
        if (after.kind == TokenKind::Identifier ||
            is_operator(tokens[t + 2], PreprocessingOpOrPunc::Semicolon) ||
            is_operator(tokens[t + 2], PreprocessingOpOrPunc::LeftBrace) ||
            is_operator(tokens[t + 2], PreprocessingOpOrPunc::Colon))
            own.append(tokens.identifier(t + 1));
    }
    OwnedArray<SyntaxElement> work;
    for (auto member : members.elements()) {
        if (member.is_token())
            continue;
        bool friend_ = false;
        for (TokenIndex t = member.first_token(); t < member.end_token(); t++)
            if (syntax_parser.keyword_of(tokens[t]) == StandardKeyword::Friend)
                friend_ = true;
        if (!friend_)
            work.append(member);
    }
    /* the elaborated-type-specifiers outside bodies, initializers and
       nested classes */
    while (!work.empty()) {
        SyntaxElement x = work.back();
        work.resize(work.size() - 1);
        if (x.is(SyntaxKind::FunctionBody, SyntaxKind::FunctionTryBlock,
                 SyntaxKind::ClassSpecifier, SyntaxKind::Initializer,
                 SyntaxKind::BraceOrEqualInitializer,
                 SyntaxKind::TemplateArgumentList))
            continue;
        if (x.is(SyntaxKind::ElaboratedTypeSpecifier)) {
            if (x.size() != 2 || !last_element(x.elements()).is_identifier())
                continue;
            StandardKeyword key =
                syntax_parser.keyword_of(tokens[x.first_token()]);
            if (key != StandardKeyword::Class &&
                key != StandardKeyword::Struct && key != StandardKeyword::Union)
                continue;
            uint32_t name =
                tokens.identifier(last_element(x.elements()).token());
            bool skip = name == template_name;
            for (uint32_t o : own)
                if (o == name)
                    skip = true;
            for (auto &parameter :
                 template_parameter_entities.run(first, parameter_count))
                if (entity_table[parameter].name == name)
                    skip = true;
            if (skip)
                continue;
            ScopedValue<sema::Scope> at(current_scope, outer);
            LookupResult found = lookup_unqualified(name, LookupFilter::Types);
            if (found.entity || found.unknown || found.ambiguous)
                continue;
            declare_class(around, name, key == StandardKeyword::Union);
            continue;
        }
        for (SyntaxElement c : x.elements())
            if (!c.is_token())
                work.append(c);
    }
}

} // namespace cplusplus
