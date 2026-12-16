/*
 * specializations.cpp: explicit specializations ([temp.expl.spec]) and
 * explicit instantiations ([temp.explicit]) of function, class and member
 * templates, and the records of the specializations instantiated
 * (find_instantiation, record_instantiation).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"
#include "common/span.h"

#include <algorithm>

namespace cplusplus
{

/* whether the elaborated-type-specifier of a declaration without a
   declarator names a class a template<> may specialize: class-key
   simple-template-id, or one behind a nested-name-specifier */
static bool declared_class_name(SyntaxRef specifier)
{
    ElaboratedParts parts(specifier);
    if (parts.others)
        return false;
    if (parts.count == 1)
        return static_cast<bool>(parts.template_id);
    return parts.count == 2 && parts.qualifier &&
           (parts.template_id || parts.identifier);
}

/*
 * [temp.expl.spec]/16: each template<> specializes an enclosing template or
 * the member template itself, so a member class's declaration
 * (template<> ... class-key A<T>::B ;) has no more of them than its name has
 * simple-template-ids
 */
bool SemanticAnalysis::extraneous_template_headers(SyntaxElement n) const
{
    unsigned headers = 1;
    SyntaxElement declared = last_element(n.elements());
    while (n.size() == 4 && declared.is(SyntaxKind::ExplicitSpecialization)) {
        headers++;
        n = declared;
        declared = last_element(n.elements());
    }
    if (headers < 2 || n.size() != 4 ||
        !declared.is(SyntaxKind::SimpleDeclaration) || !declared.size())
        return false;
    SyntaxElement specifier = first_element(declared.elements());
    if (specifier.is(SyntaxKind::DeclSpecifierSeq))
        specifier = first_element(specifier.elements());
    if (!specifier.is(SyntaxKind::ElaboratedTypeSpecifier) ||
        specifier.size() != 3)
        return false;
    ElaboratedParts parts(specifier);
    if (!parts.qualifier)
        return false;
    unsigned ids = 0;
    if (parts.template_id)
        ids++;
    for (SyntaxElement part : parts.qualifier.elements())
        if (part.is(SyntaxKind::SimpleTemplateId))
            ids++;
    return headers > ids;
}

/* [temp.expl.spec]/17: "a member or a member template ... may be
   explicitly specialized for a given implicit instantiation of the class
   template" with template<> for each enclosing class template specialized:
   a member function of A<int>::B<char> (both implicit instantiations) with
   one template<> has too few (clang's "template specialization requires
   'template<>'"); whether n has, where that is sure */
bool SemanticAnalysis::missing_template_headers(SyntaxElement n)
{
    unsigned headers = 1;
    SyntaxElement declared = last_element(n.elements());
    while (n.size() == 4 && declared.is(SyntaxKind::ExplicitSpecialization)) {
        headers++;
        n = declared;
        declared = last_element(n.elements());
    }
    if (n.size() != 4 || !declared.is(SyntaxKind::FunctionDefinition))
        return false;
    SyntaxRef def = declared;
    DeclarationTail tail(def, leading_gnu_attributes(def));
    if (tail.count < 2 || tail.second.is_token())
        return false;
    DeclaratorParts d(tail.second);
    if (!d.noptr || !d.qualifier() || !d.id.is(SyntaxKind::QualifiedId))
        return false;
    SyntaxElement name = d.id.back();
    if (!name.is_identifier())
        return false;
    QualifierSegments path{SyntaxRef(d.qualifier())};
    for (SyntaxElement part : path.names)
        if (!part.is_identifier() && !part.is(SyntaxKind::SimpleTemplateId))
            return false;
    /* (specialization_namespace has resolved it once already) */
    NominatedScope q;
    if (nested_name_specifier(d.qualifier()).into(q) !=
        AnalysisResult::WellFormed)
        return false;
    EntityIndex c = q.entity;
    if (!is_class_entity(c))
        return false;
    /* a member function, no member template of the name */
    EntityIndex f = entity_table.find(c, tokens.identifier(name.token()));
    if (!f || entity_table[f].kind != Entity::Kind::Function ||
        member_templates_of(f) || entity_table[f].held_by_template)
        return false;
    unsigned needed = 0;
    for (EntityIndex k = c; is_class_entity(k); k = entity_table[k].enclosing) {
        if (!entity_table[k].instantiation || explicitly_specialized_class(k))
            continue;
        if (entity_table[k].details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::Specialization)
            continue;
        needed++;
    }
    return headers < needed;
}

/* [temp.expl.spec]/2: "An explicit specialization may be declared in any
   scope in which the corresponding primary template may be defined": a
   member of a class template's specialization named by a qualified name
   (template<> double N0::X0<double>::member, template<> struct
   N0::X0<int>::Inner {}) in a namespace that encloses the class's */
AnalysisResult
SemanticAnalysis::specialization_namespace(ExplicitSpecialization n)
{
    if (entity_table[current_scope].kind != Entity::Kind::NamespaceEntity)
        return AnalysisResult::WellFormed;
    SyntaxRef d = n;
    /* (behind a nested template-head, the qualifier's later names may use
       its parameters: A<int>::B<U>::) */
    bool templated = false;
    while (d.is(SyntaxKind::TemplateDeclaration,
                SyntaxKind::ExplicitSpecialization) &&
           d.back().is_node()) {
        if (d.is(SyntaxKind::TemplateDeclaration))
            templated = true;
        d = d.back();
    }
    SyntaxElement qualifier = {};
    if (d.is(SyntaxKind::SimpleDeclaration)) {
        SyntaxRef only = sole_decl_specifier(d);
        if (only && only.is(SyntaxKind::ClassSpecifier)) {
            for (SyntaxElement c :
                 only.class_specifier().class_head().elements())
                if (c.is_node() && c.size() &&
                    first_element(c.elements())
                        .is(SyntaxKind::NestedNameSpecifier))
                    qualifier = first_element(c.elements());
        } else if (only && only.is(SyntaxKind::ElaboratedTypeSpecifier) &&
                   only.size() == 3 &&
                   first_element(only.elements(1))
                       .is(SyntaxKind::NestedNameSpecifier))
            qualifier = first_element(only.elements(1));
    }
    if (!qualifier &&
        d.is(SyntaxKind::SimpleDeclaration, SyntaxKind::FunctionDefinition))
        qualifier = DeclaratorParts::of_declaration(d).qualifier();
    /* a variable template named by its template-id alone, found by a
       using-directive (template<> double pi<double> = 5.2;) */
    SyntaxElement id = {};
    if (!qualifier && d.is(SyntaxKind::SimpleDeclaration))
        id = DeclaratorParts::of_declaration(d).id;
    if (id && id.is(SyntaxKind::SimpleTemplateId)) {
        LookupResult x;
        EntityIndex named{};
        template_id_name(id, x, named);
        EntityIndex space{};
        if (named && variable_template_of(named))
            space = entity_table[named].enclosing;
        if (space &&
            entity_table[space].kind == Entity::Kind::NamespaceEntity &&
            !namespace_encloses(current_scope, space))
            return ill_formed(n,
                              "an explicit specialization of a variable "
                              "template shall be declared in a namespace "
                              "that encloses the template's",
                              "temp.expl.spec");
    }
    if (!qualifier)
        return AnalysisResult::WellFormed;
    EntityIndex named_class = {};
    QualifierSegments path{SyntaxRef(qualifier)};
    if (templated && path.names.size() > 1) {
        /* the class its first name nominates: C<A...> */
        if (path.global || !path.names[0].is(SyntaxKind::SimpleTemplateId))
            return AnalysisResult::WellFormed;
        TypeIndex owner{};
        VTRY(tr, template_type(path.names[0], {}, false, owner));
        if (type_table[owner].kind == Type::Kind::ClassType)
            named_class = type_table[owner].entity;
    } else {
        VTRY_VALUE(ns, nested_name_specifier(qualifier));
        named_class = ns.entity;
    }
    if (!is_class_entity(named_class))
        return AnalysisResult::WellFormed;
    EntityIndex space = entity_table[named_class].enclosing;
    while (space && entity_table[space].kind != Entity::Kind::NamespaceEntity)
        space = entity_table[space].enclosing;
    if (space && !namespace_encloses(current_scope, space))
        return ill_formed(n,
                          "an explicit specialization of a member shall be "
                          "declared in a namespace that encloses the class",
                          "temp.expl.spec");
    return AnalysisResult::WellFormed;
}

/* [temp.expl.spec]/16: the implicit instantiation C<A...> of a function
   definition's declarator-id C<A...>::B<U>::f (B a member class template
   of C), else 0 */
EntityIndex SemanticAnalysis::specialized_member_class_owner(SyntaxRef def)
{
    DeclarationTail tail(def, leading_gnu_attributes(def));
    if (tail.count < 2 || tail.second.is_token())
        return {};
    DeclaratorParts d(tail.second);
    if (!d.noptr || !d.qualifier())
        return {};
    QualifierSegments path{SyntaxRef(d.qualifier())};
    if (path.global || path.names.size() != 2 ||
        !path.names[0].is(SyntaxKind::SimpleTemplateId) ||
        !path.names[1].is(SyntaxKind::SimpleTemplateId))
        return {};
    TypeIndex owner{};
    if (template_type(path.names[0], {}, false, owner) !=
        AnalysisResult::WellFormed)
        return {};
    const struct Type &ot = type_table[owner];
    if (ot.kind != Type::Kind::ClassType ||
        !entity_table[ot.entity].instantiation ||
        explicitly_specialized_class(ot.entity))
        return {};
    return ot.entity;
}

/* [temp.expl.spec]/1: "An explicit specialization of any of the following
   ... can be declared by a declaration introduced by template<>" */
AnalysisResult
SemanticAnalysis::explicit_specialization(ExplicitSpecialization n)
{
    FlagSet exempt(explicit_declaration_names, true);
    if (!nested_explicit_specialization && extraneous_template_headers(n))
        return ill_formed(n,
                          "extraneous 'template<>' in the declaration of a "
                          "member class",
                          "temp.expl.spec");
    if (!nested_explicit_specialization) {
        VTRY(scope, specialization_namespace(n));
    }
    if (!nested_explicit_specialization && missing_template_headers(n))
        return ill_formed(n, "template specialization requires 'template<>'",
                          "temp.expl.spec");
    /* template < > declaration: a class's definition, its class-head
       a simple-template-id */
    SyntaxElement inner;
    if (n.size() == 4)
        inner = last_element(n.elements());
    /* ([temp.expl.spec]/2, CWG727: in a class, of its member class
       template, as a member partial specialization is) */
    EntityIndex member_of = {};
    if (defining_class && inner &&
        inner.is(SyntaxKind::MemberDeclaration,
                 SyntaxKind::TemplateDeclaration))
        member_of = defining_class;
    bool in_class = member_of != EntityIndex{};
    ScopedValue<EntityIndex> member_specialization(defining_class,
                                                   defining_class);
    ScopedValue<EntityIndex> member_scope(current_scope, current_scope);

    if (inner && (inner.is(SyntaxKind::SimpleDeclaration) || in_class)) {
        SyntaxRef only = sole_decl_specifier(inner);
        if (only && only.is(SyntaxKind::ClassSpecifier)) {
            OwnedArray<SyntaxRef> none;
            /* (in the class's scope, not its definition's) */
            if (in_class) {
                defining_class = {};
                current_scope = member_of;
            }
            return class_specialization_definition(n, only, none);
        }
        /* [temp.expl.spec]/1.7: a member enumeration of a class template,
           template<> enum A<int>::E : int {...}; */
        if (only && only.is(SyntaxKind::EnumSpecifier)) {
            AnalysisResult er = AnalysisResult::WellFormed;
            if (member_enumeration_specialization(n, only, er))
                return er;
        }
        /* template<> class-key simple-template-id ; declared only */
        SyntaxRef d = inner;
        if (only && only.is(SyntaxKind::ElaboratedTypeSpecifier) &&
            d.size() == 2 &&
            DeclarationTail(d, 0).second.is(PreprocessingOpOrPunc::Semicolon) &&
            declared_class_name(only) && !leading_gnu_attributes(d)) {
            StandardKeyword key = leading_keyword(only);
            if (key == StandardKeyword::Struct ||
                key == StandardKeyword::Class) {
                OwnedArray<SyntaxRef> none;
                if (in_class) {
                    defining_class = {};
                    current_scope = member_of;
                }
                return class_specialization_definition(n, only, none);
            }
        }
    }
    /* [temp.expl.spec]/1.7: a member enumeration declared, template<> enum
       class A<int>::E; */
    if (inner && inner.is(SyntaxKind::OpaqueEnumDeclaration)) {
        AnalysisResult er = AnalysisResult::WellFormed;
        if (member_enumeration_specialization(n, inner, er))
            return er;
    }
    /* ... or a function template's specialization, declared or defined */
    if (!inner || inner.is_token())
        return not_supported_because(
            n, "temp.expl.spec",
            "an explicit specialization with no declaration of a handled form");
    /* [temp.expl.spec]/16: template <> template <> ... (explicit
       specialization of a member function template of an explicitly or
       implicitly specialized class template) */
    if (inner.is(SyntaxKind::ExplicitSpecialization)) {
        FlagSet nested(nested_explicit_specialization, true);
        return explicit_specialization(inner.explicit_specialization());
    }
    /* [temp.expl.spec]/16: template <> template <class T> R H<char>::h(T) */
    SyntaxElement templated;
    if (inner.is(SyntaxKind::TemplateDeclaration) && inner.size() == 2)
        templated = last_element(inner.elements());
    /* template<> template<class U> template<class V> R A<int>::B<U>::h()
       {...}: a member template of the member class template B explicitly
       specialized for the implicit instantiation A<int> */
    if (templated && templated.is(SyntaxKind::TemplateDeclaration) &&
        templated.size() == 2 && !nested_explicit_specialization &&
        last_element(templated.elements()).is(SyntaxKind::FunctionDefinition)) {
        SyntaxRef member_head = templated;
        SyntaxRef def = last_element(templated.elements());
        if (EntityIndex owner = specialized_member_class_owner(def)) {
            specialized_member_owner = owner;
            return member_definition_of_template(inner, def, member_head);
        }
    }
    if (templated &&
        (templated.is(SyntaxKind::FunctionDefinition,
                      SyntaxKind::SimpleDeclaration) ||
         (in_class && templated.is(SyntaxKind::MemberDeclaration)))) {
        SyntaxRef def = templated;
        /* [temp.expl.spec]/16: template<> template<class X> class
           A<int>::B { ... }; a member class template of an implicit
           instantiation, defined for it alone (in a class too, of its
           member template's: CWG727) */
        if (def.is(SyntaxKind::SimpleDeclaration,
                   SyntaxKind::MemberDeclaration)) {
            SyntaxRef only = sole_decl_specifier(def);
            TokenIndex class_name = 0;
            SyntaxRef id = 0;
            if (only && only.is(SyntaxKind::ClassSpecifier))
                id = out_of_class_class_member(only, class_name, true);
            if (id) {
                SyntaxRef head = only.class_specifier()
                                     .class_head()
                                     .class_head_name()
                                     .qualified_class_head_name()
                                     .nested_name_specifier();
                VTRY_VALUE(ns, nested_name_specifier(head));
                /* [temp.expl.spec]/5, as for a member's definition below */
                if (is_class_entity(ns.entity) &&
                    !nested_explicit_specialization &&
                    explicitly_specialized_class(ns.entity))
                    return ill_formed(n,
                                      "extraneous 'template<>' in the "
                                      "definition of a member class of an "
                                      "explicitly specialized class",
                                      "temp.expl.spec");
                if (is_class_entity(ns.entity) &&
                    entity_table[ns.entity].instantiation &&
                    !explicitly_specialized_class(ns.entity)) {
                    if (in_class) {
                        defining_class = {};
                        current_scope = member_of;
                    }
                    return define_member_class_template_of(ns.entity, n, inner,
                                                           def, false, true);
                }
            }
            if (only && only.is(SyntaxKind::ClassSpecifier))
                return not_supported_because(
                    n, "temp.expl.spec",
                    "a member class specialization of this class or form");
            /* [temp.expl.spec]/16: a member variable template of an
               implicit instantiation (template<> template<int> constexpr
               int A<int>::u = 3;) */
            if (out_of_class_variable_member(def)) {
                AnalysisResult vr = variable_template_definition(inner, def);
                if (vr == AnalysisResult::WellFormed)
                    return vr;
                return not_supported_because(
                    n, "temp.expl.spec",
                    "a member variable template specialization that fails to "
                    "analyse");
            }
        }
        /* [temp.class.spec.mfunc]/2, [temp.expl.spec]/16: a partial
           specialization of a member variable template of a class
           template's specialization, for that specialization alone
           (template<> template<class U> constexpr int A<long>::x<U*> = 2;) */
        EntityIndex member_owner = {};
        if (def.is(SyntaxKind::SimpleDeclaration))
            if (SyntaxRef id =
                    qualified_variable_specialization_id(def, member_owner))
                if (is_class_entity(member_owner) &&
                    entity_table[member_owner].instantiation &&
                    (nested_explicit_specialization ||
                     !explicitly_specialized_class(member_owner)))
                    return variable_partial_specialization(inner, def, id,
                                                           member_owner);
        uint32_t lead_attr = leading_gnu_attributes(def);
        DeclarationTail tail(def, lead_attr);
        if (tail.count >= 2 && !tail.second.is_token()) {
            DeclaratorParts d(tail.second);
            /* [temp.expl.spec]/16: template<> template<class U> R
               A<int>::B<U>::f() {...}: a member of the member class
               template B of the implicit instantiation A<int>, whose
               template-head is the inner one */
            if (d.noptr && d.qualifier() && !nested_explicit_specialization &&
                def.is(SyntaxKind::FunctionDefinition))
                if (EntityIndex owner = specialized_member_class_owner(def)) {
                    specialized_member_owner = owner;
                    return member_definition_of_template(inner, def);
                }
            if (d.noptr && d.qualifier()) {
                VTRY_VALUE(ns, nested_name_specifier(d.qualifier()));
                /* [temp.expl.spec]/5: "Members of an explicitly
                   specialized class template are defined in the same manner
                   as members of normal classes, and not using the template<>
                   syntax" */
                if (is_class_entity(ns.entity) &&
                    !nested_explicit_specialization &&
                    explicitly_specialized_class(ns.entity))
                    return ill_formed(n,
                                      "extraneous 'template<>' in the "
                                      "definition of a member template of an "
                                      "explicitly specialized class",
                                      "temp.expl.spec");
                if (is_class_entity(ns.entity))
                    return define_member_template_of(ns.entity, n, inner, def,
                                                     false, true);
            }
        }
        return not_supported_because(
            n, "temp.expl.spec",
            "a nested template specialization of an unhandled member");
    }
    EntityIndex qualifier = 0;
    if (SyntaxRef id = variable_specialization_id(inner)) {
        /* (a specialization declared without an initializer: clang gives
           an internal template's none of its own, and a nested template<>
           is an error: not yet) [impl.clang] */
        if (DeclarationTail(inner, 0).second.is(SyntaxKind::SimpleTemplateId)) {
            LookupResult x;
            EntityIndex named = 0;
            template_id_name(id, x, named);
            const FunctionTemplate &primary =
                function_templates[variable_template_of(named)];
            /* (static on a member is no linkage: [class.static]/1) */
            bool internal = false;
            if (primary.declarator &&
                !is_class_entity(entity_table[primary.entity].enclosing) &&
                first_element(primary.declarator.elements())
                    .is(SyntaxKind::DeclSpecifierSeq))
                for (auto sp :
                     first_element(primary.declarator.elements()).elements())
                    if (sp.is(StandardKeyword::Static))
                        internal = true;
            if (nested_explicit_specialization || internal)
                return not_supported_because(
                    n, "temp.expl.spec",
                    "a nested or internal-linkage variable specialization "
                    "declared only");
        }
        return variable_specialization(n, inner, id, qualifier);
    }
    if (SyntaxRef id = qualified_variable_specialization_id(inner, qualifier))
        return variable_specialization(n, inner, id, qualifier);
    if (!inner.is(SyntaxKind::FunctionDefinition, SyntaxKind::SimpleDeclaration,
                  SyntaxKind::MemberDeclaration))
        return not_supported_because(n, "temp.expl.spec",
                                     syntax_kind_name(inner.kind()));
    /* [ext:gnu_attributes] before the declaration (e.g. SK_API /
       visibility("default")) */
    uint32_t lead = leading_gnu_attributes(inner);
    uint32_t unread = lead;
    for (SyntaxElement attribute : inner.elements()) {
        if (!unread--)
            break;
        bool without = false;
        if (attribute.is(SyntaxKind::GnuAttributeSpecifier)) {
            without = gnu_attributes_without_effect(attribute);
            if (!without) {
                /* [ext:gnu_attributes] inlining hints (partition_alloc's
                   PA_ALWAYS_INLINE): a member's below, otherwise unused */
                GnuAttributeSet hints;
                VTRY(a, gnu_attribute_specifier(attribute, hints));
                without =
                    hints.flags && !(hints.flags.without(GnuFlag::Noinline |
                                                         GnuFlag::AlwaysInline |
                                                         GnuFlag::Dllimport));
            }
        } else
            without = attributes_without_effect(attribute);
        if (!without)
            return not_supported_because(n, "temp.expl.spec",
                                         "an explicit specialization with an "
                                         "attribute that has an effect");
    }
    GnuAttributeSet lead_written;
    unread = lead;
    for (SyntaxElement attribute : inner.elements()) {
        if (!unread--)
            break;
        if (attribute.is(SyntaxKind::GnuAttributeSpecifier)) {
            VTRY(a, gnu_attribute_specifier(attribute, lead_written));
        }
    }
    bool defines = inner.is(SyntaxKind::FunctionDefinition);
    bool deleted_body =
        defines && inner.function_definition().function_body().deleted();
    bool ctor_body =
        defines && !deleted_body &&
        !inner.function_definition().function_body().defaulted() &&
        inner.function_definition().function_body().ctor_initializer();
    /* [dcl.fct.def.delete]: = delete on an explicit specialization of a member
       function of a class template specialization (handled below); = default
       not yet */
    if (defines && !inner.function_definition().function_body().plain() &&
        !ctor_body && !deleted_body)
        return not_supported_because(
            n, "temp.expl.spec",
            "a deleted, defaulted or non-plain explicit specialization body");
    /* [temp.expl.spec]/1.3: explicit specialization of a non-template member
       function of a class template specialization (template<> R C<T>::f(...)) */
    {
        SyntaxTail tail(inner, lead);
        /* (a constructor or destructor has no decl-specifier-seq) */
        uint32_t has_spec =
            tail.size() > 0 && tail[0].is(SyntaxKind::DeclSpecifierSeq);
        if (tail.size() == 2 + has_spec && !tail[has_spec].is_token() &&
            tail[has_spec].is(SyntaxKind::NoptrDeclarator,
                              SyntaxKind::PtrDeclarator,
                              SyntaxKind::Declarator) &&
            ((defines && (inner.function_definition().function_body().plain() ||
                          ctor_body || deleted_body)) ||
             (!defines &&
              tail[1 + has_spec].is(PreprocessingOpOrPunc::Semicolon))) &&
            is_namespace(current_scope) && !defining_class &&
            !function_state.active) {
            size_t expressions_before = expressions.size();
            size_t uses_before = name_uses.size();
            EntityIndex outer = current_scope;
            Qualifiers saved_cv = function_cv;
            RefQualifier saved_ref = function_ref;
            OwnedArray<ParameterMeaning> saved_parameters =
                static_cast<OwnedArray<ParameterMeaning> &&>(
                    function_parameters);
            Specified ms;
            DeclaratorMeaning m;
            QualifiedType type;
            AnalysisResult mr = AnalysisResult::WellFormed;
            SyntaxRef conv_id = conversion_function_id_of(inner);
            if (has_spec) {
                /* [dcl.fct]/2: auto before a trailing-return-type */
                placeholder_allowed = true;
                mr = decl_specifier_seq(tail[0], ms, false);
            }
            Qualifiers cv = cv_none;
            RefQualifier ref = RefQualifier::None;
            if (mr == AnalysisResult::WellFormed) {
                if (conv_id) {
                    if (ms.has_type)
                        mr = AnalysisResult::IllFormed;
                    else
                        mr = qualified_conversion_type(inner, conv_id, type);
                } else {
                    type = ms.type;
                    /* [class.ctor]/1: a constructor beside `inline` or
                       `constexpr` has no type specifier */
                    if (has_spec && !ms.has_type)
                        type = QualifiedType::make(
                            type_table.fundamental(FundamentalType::Void),
                            cv_none);
                }
            }
            if (mr == AnalysisResult::WellFormed) {
                function_cv = cv_none;
                function_ref = RefQualifier::None;
                function_parameters.clear();
                declarator_template_id = true;
                ScopedValue<bool> of_specialization(specialization_declarator,
                                                    true);
                mr = declarator(inner, tail[has_spec], type, m);
                declarator_template_id = false;
                cv = function_cv;
                ref = function_ref;
            }
            bool defaults = false;
            for (const ParameterMeaning &p : function_parameters)
                if (p.default_argument)
                    defaults = true;
            current_scope = outer;
            function_cv = saved_cv;
            function_ref = saved_ref;
            function_parameters =
                static_cast<OwnedArray<ParameterMeaning> &&>(saved_parameters);
            expressions.resize(expressions_before);
            name_uses.resize(uses_before);
            /* [temp.expl.spec]/5: the members of an explicitly specialized
               class are defined as a normal class's, without template<>;
               so are those of a member class explicitly specialized for an
               implicit instantiation (template<> struct A<short>::B {...}) */
            bool specialized_member_class =
                m.qualifier &&
                entity_table[m.qualifier].kind == Entity::Kind::ClassType &&
                !entity_table[m.qualifier].instantiation &&
                entity_table[m.qualifier].details().explicitly_instantiated ==
                    EntityDetails::InstantiationKind::Specialization;
            if (mr == AnalysisResult::WellFormed && m.has_id && m.qualifier &&
                entity_table[m.qualifier].kind == Entity::Kind::ClassType &&
                (explicitly_specialized_class(m.qualifier) ||
                 specialized_member_class) &&
                !m.template_id)
                return ill_formed(n,
                                  "extraneous 'template<>' in the "
                                  "declaration of a member of an explicitly "
                                  "specialized class",
                                  "temp.expl.spec");
            if (mr == AnalysisResult::WellFormed &&
                (m.has_id || m.conversion_function) && m.qualifier &&
                !m.template_id && m.allocation == AllocationFunction::None &&
                !m.literal_operator && !defaults &&
                entity_table[m.qualifier].kind == Entity::Kind::ClassType &&
                !explicitly_specialized_class(m.qualifier) &&
                type_table[type.unqualified()].kind == Type::Kind::Function &&
                !ms.typedef_ && !ms.static_ && !ms.extern_ && !ms.aligned &&
                !m.aligned && !ms.section && !m.section && !m.asm_label) {
                EntityIndex match = 0;
                if (m.conversion_function) {
                    QualifiedType ret = type_table[type.unqualified()].operand;
                    for (EntityIndex o = own_conversion_functions(m.qualifier);
                         o && !match;
                         o = entity_table[o].details().next_overload)
                        if (entity_table[o].conversion_function &&
                            entity_table[o].has_qualifiers(cv, ref) &&
                            type_table[entity_table[o].type.unqualified()]
                                    .operand == ret)
                            match = o;
                } else {
                    /* [over.oper]/1: an operator function is entered under
                       its operator's name, the definition's tokens give it */
                    uint32_t operator_id = 0;
                    uint32_t lookup_id = tokens.identifier(m.id);
                    if (m.operator_function) {
                        operator_id = operator_name(m.implemented);
                        lookup_id = operator_id;
                    }
                    EntityIndex e = entity_table.find(m.qualifier, lookup_id);
                    if (e && entity_table[e].kind == Entity::Kind::Function &&
                        !entity_table[e].details().next_overload)
                        define_waiting_members(m.qualifier, m.id, false,
                                               operator_id);
                    match = overload_of_type(e, type, cv, ref);
                    match = most_constrained_of_type(e, match, type, cv, ref);
                }
                /* a constructor or destructor: the class's own, found by
                   its parameters ([temp.expl.spec]/1 has no return type
                   to compare) */
                if (!ms.has_type && !m.conversion_function && !match) {
                    /* the template's definitions of the constructors,
                       waiting with the class: made now, so the one
                       specialized here is replaced */
                    define_waiting_members(m.qualifier, m.id, true);
                    EntityIndex o =
                        entity_table[m.qualifier].details().first_constructor;
                    if (m.destructor)
                        o = destructor_of(m.qualifier);
                    for (; o && !match;
                         o = entity_table[o].details().next_constructor)
                        if (entity_table[o].kind == Entity::Kind::Function &&
                            same_parameters(type_table,
                                            entity_table[o].type.unqualified(),
                                            type.unqualified()))
                            match = o;
                }
                if (match) {
                    entity_table[match].member_body_deferred = false;
                    entity_table.set(
                        entity_table[match],
                        &EntityDetails::explicitly_instantiated,
                        EntityDetails::InstantiationKind::Specialization);
                    /* the template's body, analysed with the class (a
                       virtual one) and ill-formed for these arguments, is
                       not this function's: its failure goes too
                       (ASTMatchers' ValueEqualsMatcher<FloatingLiteral,
                       double>::matchesNode) */
                    entity_table.set(entity_table[match],
                                     &EntityDetails::unsupported_body, 0u);
                    /* [ext:gnu_attributes] [impl.clang]: its visibility
                       attribute (libc++'s _LIBCPP_EXPORTED_FROM_ABI on
                       template<> R C<T>::f()) is the symbol's */
                    apply_instantiation_visibility(
                        match,
                        (ms.gnu_flags | m.gnu_flags | lead_written.flags) &
                            gnu_visibility_flags);
                    entity_table[match].gnu_flags |=
                        (ms.gnu_flags | m.gnu_flags | lead_written.flags) &
                        (GnuFlag::Noinline | GnuFlag::AlwaysInline);
                    /* the template's body, queued with the class, is no
                       longer this function's */
                    for (auto &postponed_bodie : postponed_bodies)
                        if (postponed_bodie.function == match)
                            postponed_bodie.c = 0;
                    if (deleted_body) {
                        entity_table[match].deleted = true;
                        entity_table[match].defined = true;
                        entity_table[match].definition = {};
                        return AnalysisResult::WellFormed;
                    }
                    if (!defines) {
                        VTRY(cr, constexpr_redeclaration(m.id, match,
                                                         ms.constexpr_));
                        if (ms.inline_ || ms.constexpr_)
                            entity_table[match].inline_ = true;
                        entity_table.add_declaration(match, inner);
                        return AnalysisResult::WellFormed;
                    }
                    entity_table[match].defined = false;
                    entity_table[match].definition = {};
                    /* [temp.expl.spec]/12, [dcl.constexpr]/1 */
                    entity_table[match].inline_ = ms.inline_ || ms.constexpr_;
                    ScopedValue<EntityIndex> specialized(specialized_member,
                                                         match);
                    return function_definition(inner);
                }
            }
        }
    }
    /* [temp.expl.spec]/1.5: the static data member of a class template's
       specialization, template<> T C<A>::m = v; its definition is the
       specialization's, which the template's is not instantiated for
       ([temp.expl.spec]/7: declared before an instantiation of the member;
       here the class's instantiation has made the template's, replaced) */
    {
        TokenIndex member_name = 0;
        if (SyntaxRef sid =
                out_of_class_variable_member(inner, member_name, true)) {
            NominatedScope ns;
            SyntaxRef item = DeclarationTail(inner, 0).second;
            /* [temp.expl.spec]/14: without an initializer it is a
               declaration, not a definition */
            bool declares_only = !item.is(SyntaxKind::InitDeclarator);
            if (!declares_only)
                item = first_element(item.elements());
            /* (the qualified-id behind ptr-operators and before an array's
               bound: T *C<A>::m, T C<A>::m[N], as out_of_class_variable_member
               reads it) */
            SyntaxElement q = item;
            while (
                q.is(SyntaxKind::PtrDeclarator, SyntaxKind::NoptrDeclarator) &&
                q.size()) {
                if (q.is(SyntaxKind::PtrDeclarator))
                    q = last_element(q.elements());
                else
                    q = first_element(q.elements());
            }
            VTRY(nr,
                 nested_name_specifier(q.qualified_id().nested_name_specifier())
                     .into(ns));
            EntityIndex v = 0;
            if (is_class_entity(ns.entity)) {
                define_waiting_members(ns.entity, member_name, false);
                v = entity_table.find(ns.entity,
                                      tokens.identifier(member_name));
            }
            uint32_t record = 0;
            if (v)
                record = entity_table[ns.entity].instantiation.number();
            /* [temp.expl.spec]/5: the members of an explicitly specialized
               class are defined without template<> (clang: "extraneous
               'template<>'") */
            if (v && is_explicit_specialization(ns.entity) &&
                entity_table[v].kind == Entity::Kind::Variable)
                return ill_formed(
                    n,
                    "extraneous 'template<>' in the definition of a member "
                    "of an explicitly specialized class",
                    "temp.expl.spec");
            if (v && !declares_only &&
                entity_table[v].kind == Entity::Kind::Variable)
                specialization_names.append({.entity = v, .id = member_name});
            /* [class.static.data]/3: a const member initialized in the
               class takes no other initializer */
            if (record && !declares_only && !lead &&
                instantiations[InstantiationRef::from_number(record)]
                        .specialization == ns.entity &&
                entity_table[v].kind == Entity::Kind::Variable &&
                entity_table[v].type.cv() &&
                entity_table[v].initializer_declared)
                return ill_formed(n,
                                  "the static data member already has an "
                                  "initializer",
                                  "class.static.data");
            if (record &&
                instantiations[InstantiationRef::from_number(record)]
                        .specialization == ns.entity &&
                entity_table[v].kind == Entity::Kind::Variable && !lead &&
                /* [dcl.init.general]: a const or constexpr member may
                   have its initializer in the class ([class.static.data]
                   /3: "static data member 'a' already has an initializer");
                   a const one the class only declares is defined by the
                   specialization (V8's ParseResultHolder<T>::id) */
                !entity_table[v].constexpr_ &&
                !(entity_table[v].type.cv() &&
                  entity_table[v].initializer_declared)) {
                /* [temp.expl.spec]/7: an explicit specialization is never
                   instantiated from the template; keep a prior explicit
                   specialization's own definition so a second one is
                   caught as a redefinition ([basic.def.odr]/1) */
                if (entity_table[v].details().explicitly_instantiated !=
                    EntityDetails::InstantiationKind::Specialization) {
                    entity_table[v].defined = false;
                    entity_table[v].definition = {};
                    /* [temp.static]/2: a member the class declares an array of
                       unknown bound has the specialization's bound, not the
                       one the template's definition gave it */
                    const struct Type &now =
                        type_table[entity_table[v].type.unqualified()];
                    if (now.kind == Type::Kind::Array &&
                        declared_unknown_bound(v, member_name))
                        entity_table[v].type = QualifiedType::make(
                            type_table.array_of_unknown_bound_of(now.operand),
                            entity_table[v].type.cv());
                    /* (not the template's weak, inline copy) */
                    entity_table[v].inline_ = false;
                    entity_table.set(
                        entity_table[v],
                        &EntityDetails::explicitly_instantiated,
                        EntityDetails::InstantiationKind::Specialization);
                }
                if (declares_only) {
                    /* a declaration: no definition, so no initialization
                       of the object here either */
                    specialization_declares_member = true;
                    AnalysisResult dr = simple_declaration(inner);
                    specialization_declares_member = false;
                    return dr;
                }
                return simple_declaration(inner);
            }
            return not_supported_because(
                n, "temp.expl.spec",
                "not a static data member of a class template specialization");
        }
    }
    Specified s;
    uint32_t index = 0;
    VTRY(r, named_specialization(n, inner, lead, true, false, s, index));
    /* [temp.expl.spec]/14 (Note): the template's exception specification
       is instantiated for the comparison: not here */
    EntityIndex e = instantiations.at_index(index).specialization;
    if (!defines)
        return AnalysisResult::WellFormed;
    /* (one of a deduced return type is not followed here) */
    if (entity_table[e].defined && !contains_placeholder(entity_table[e].type))
        /* [basic.def.odr]/1: a second definition */
        return ill_formed(n,
                          "an explicit specialization shall not be defined "
                          "twice",
                          "basic.def.odr");
    if (entity_table[e].defined)
        return not_supported_because(
            n, "basic.def.odr",
            "a second definition of an explicit specialization");
    /* [dcl.fct.def.delete]/4: = delete on the specialization's first
       declaration; no body to analyse */
    if (deleted_body) {
        uint32_t first = entity_table[e].first_declaration;
        if (first && entity_table.declaration(first).node != inner)
            return ill_formed(n,
                              "deleted definition shall be the first "
                              "declaration of the function",
                              "dcl.fct.def.delete");
        entity_table[e].deleted = true;
        entity_table[e].defined = true;
        return AnalysisResult::WellFormed;
    }
    /* the definition: the function-definition's declarator declares the
       specialization again (declare_specialization), its body analysed
       as any function's */
    ScopedValue<bool> of_specialization(specialization_declarator, true);
    {
        ScopedValue in_scope(current_scope);
        ScopedValue cv(function_cv);
        ScopedValue ref(function_ref);
        instantiating = index + 1;
        declarator_template_id = true;
        r = function_definition(inner);
        declarator_template_id = false;
        instantiating = 0;
    }
    if (r == AnalysisResult::WellFormed &&
        last_declared != instantiations.at_index(index).specialization)
        return not_supported_because(
            n, "temp.expl.spec",
            "a specialization definition that declares a different entity");
    for (size_t k = declared_names.size(); k-- > 0;)
        if (declared_names[k].entity == e && declared_names[k].id) {
            specialization_names.append(
                {.entity = e, .id = declared_names[k].id});
            break;
        }
    entity_table[e].defined = true;
    return r;
}

/* [temp.explicit]/1: "A class, function, variable, or member template
   specialization can be explicitly instantiated from its template." */
AnalysisResult SemanticAnalysis::explicit_instantiation(ExplicitInstantiation n)
{
    FlagSet exempt(explicit_declaration_names, true);
    FlagSet instantiating2(explicit_instantiating, true);
    /* [extern] template declaration */
    bool extern_ = n.size() == 3;
    SyntaxElement d = last_element(n.elements());
    if ((n.size() != 2 && n.size() != 3) || d.is_token())
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation of an unhandled form");
    /* [temp.explicit]/3: "An explicit instantiation shall appear in an
       enclosing namespace of its template": here, its own */
    if (!is_namespace(current_scope) || defining_class || function_state.active)
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation outside plain namespace scope");
    if (!d.is(SyntaxKind::SimpleDeclaration)) {
        AnalysisResult bad = ill_formed(
            n, "an explicit instantiation that is not a simple-declaration",
            "temp.explicit");
        /* ([impl.clang] a function defined here is declared all the same) */
        if (d.is(SyntaxKind::FunctionDefinition))
            (void)declaration(SyntaxRef(d));
        return bad;
    }
    /* [ext:gnu_attributes] before the declaration, as libc++'s
       extern template _LIBCPP_EXPORTED_FROM_ABI void f<T>(T): only those
       that change nothing vcc generates (visibility("default")) */
    uint32_t lead = leading_gnu_attributes(d);
    uint32_t unread = lead;
    for (SyntaxElement attribute : d.elements()) {
        if (!unread--)
            break;
        if (!attribute.is(SyntaxKind::GnuAttributeSpecifier) ||
            !gnu_attributes_without_effect(attribute))
            return not_supported_because(n, "temp.explicit",
                                         "an explicit instantiation with an "
                                         "attribute that has an effect");
    }
    DeclarationTail tail(d, lead);
    SyntaxElement sole;
    if (tail.count == 2 && tail.first.is(SyntaxKind::DeclSpecifierSeq) &&
        tail.first.size() == 1)
        sole = first_element(tail.first.elements());
    if (sole && sole.is(SyntaxKind::ElaboratedTypeSpecifier)) {
        /* [temp.explicit]/3: "If the explicit instantiation is for a
           class or member class, the elaborated-type-specifier in the
           declaration shall include a simple-template-id": class-key
           simple-template-id, with the attributes clang allows after the
           class-key (template class __attribute__((...)) C<int>) */
        SyntaxElement e = sole;
        SyntaxElement attribute;
        /* two or more of them make an attribute-specifier-seq (libc++
           writes deprecated and visibility) */
        if (e.size() >= 3) {
            SyntaxElement second = first_element(e.elements(1));
            if (second.is(SyntaxKind::GnuAttributeSpecifier,
                          SyntaxKind::AttributeSpecifierSeq) &&
                gnu_attributes_without_effect(second))
                attribute = second;
        }
        /* [ext:gnu_attributes] [impl.clang]: a visibility attribute after
           the class-key (libc++'s extern template class
           _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS C<char>) is the specialization's:
           its members, virtual table and type_info take it */
        GnuFlags class_visibility;
        if (attribute) {
            GnuAttributeSet written;
            if (attribute.is(SyntaxKind::GnuAttributeSpecifier)) {
                VTRY(g, gnu_attribute_specifier(attribute, written));
            } else {
                for (auto each : attribute.elements()) {
                    VTRY(g, gnu_attribute_specifier(each, written));
                }
            }
            class_visibility = written.flags & gnu_visibility_flags;
        }
        ElaboratedParts parts(e, attribute);
        bool pair = !parts.others && parts.count == 2 && parts.qualifier;
        if (pair && parts.identifier) {
            /* class-key nested-name-specifier identifier: a member class
               ([temp.explicit]/3), the class ordinary lookup of the
               elaborated-type-specifier finds ([basic.lookup.elab]/3) */
            TypeIndex type = 0;
            VTRY(q, elaborated_type_specifier(
                        ElaboratedTypeSpecifier(SyntaxRef(e)), type));
            return explicitly_instantiate_class(n, type_table[type].entity,
                                                extern_, 0);
        }
        EntityIndex qualifier = 0;
        uint32_t expected = 1;
        if (pair && parts.template_id) {
            /* [temp.explicit]/3: class-key nested-name-specifier
               simple-template-id; the template is looked up in the
               scope the qualifier nominates ([basic.lookup.qual]) */
            VTRY_VALUE(scope, nested_name_specifier(parts.qualifier));
            if (!scope.entity ||
                (!is_namespace(scope.entity) &&
                 entity_table[scope.entity].kind != Entity::Kind::ClassType))
                return not_supported_because(n, "temp.explicit",
                                             "an instantiation qualified by no "
                                             "known namespace or class");
            qualifier = scope.entity;
            expected = 2;
        }
        if (parts.count != expected)
            return not_supported_because(
                n, "temp.explicit",
                "an elaborated-type-specifier of another shape");
        if (!parts.template_id) {
            if (parts.qualifier)
                return not_supported_because(
                    n, "temp.explicit",
                    "a class explicitly instantiated by a qualified name");
            return not_supported_because(
                n, "temp.explicit",
                "an explicit instantiation of a class that is not a "
                "simple-template-id");
        }
        return class_explicit_instantiation(n, parts.template_id, extern_,
                                            qualifier, class_visibility);
    }
    /* a constructor or destructor: no decl-specifier-seq,
       extern template S<A>::S(); S<A>::~S(); */
    if (tail.count == 2 && tail.first.is(SyntaxKind::NoptrDeclarator) &&
        tail.first.size() &&
        first_element(tail.first.elements()).is(SyntaxKind::QualifiedId) &&
        tail.second.is(PreprocessingOpOrPunc::Semicolon)) {
        bool of_template = false;
        AnalysisResult r =
            member_explicit_instantiation(n, d, lead, extern_, of_template);
        if (of_template)
            return function_explicit_instantiation(n, d, lead, extern_);
        return r;
    }
    if (tail.count != 3 || !tail.first.is(SyntaxKind::DeclSpecifierSeq) ||
        tail.second.is_token() ||
        !tail.third.is(PreprocessingOpOrPunc::Semicolon))
        return ill_formed(n, "an ill-formed explicit instantiation declaration",
                          "temp.explicit");
    /* a member function of a class template's specialization:
       S<A>::f(...) */
    /* (a pointer or reference return type puts the name under ptr-declarator:
       B<char>& B<char>::assign(...)) */
    SyntaxElement named_declarator = tail.second;
    while (named_declarator.is(SyntaxKind::PtrDeclarator) &&
           named_declarator.size() &&
           !last_element(named_declarator.elements()).is_token())
        named_declarator = last_element(named_declarator.elements());
    SyntaxElement qid;
    if (named_declarator.is(SyntaxKind::QualifiedId))
        qid = named_declarator;
    else if (named_declarator.is(SyntaxKind::NoptrDeclarator) &&
             named_declarator.size() &&
             first_element(named_declarator.elements())
                 .is(SyntaxKind::QualifiedId))
        qid = first_element(named_declarator.elements());
    /* [temp.explicit]/3: a variable template's specialization named
       through its class or namespace (template int C::v<int>;) */
    EntityIndex variable_qualifier = {};
    if (SyntaxRef id = qualified_variable_specialization_id(
            d, variable_qualifier, true, true))
        return variable_explicit_instantiation(n, d, lead, id, extern_,
                                               variable_qualifier);
    if (qid &&
        !(qid.size() == 2 &&
          last_element(qid.elements()).is(SyntaxKind::SimpleTemplateId))) {
        bool of_template = false;
        AnalysisResult r =
            member_explicit_instantiation(n, d, lead, extern_, of_template);
        if (of_template)
            return function_explicit_instantiation(n, d, lead, extern_);
        return r;
    }
    if (SyntaxRef id = variable_specialization_id(d, true))
        return variable_explicit_instantiation(n, d, lead, id, extern_);
    return function_explicit_instantiation(n, d, lead, extern_);
}

/* [temp.explicit]/3: a function template's or member function template's
   specialization, by the declaration's template */
AnalysisResult SemanticAnalysis::function_explicit_instantiation(SyntaxRef n,
                                                                 SyntaxRef d,
                                                                 uint32_t lead,
                                                                 bool extern_)
{
    /* [temp.explicit]/1: "an explicit instantiation ... shall match the
       instantiated one" in its exception specification (clang: "does not
       match instantiated one"): not compared yet */
    for (TokenIndex t = d.first_token(); t < d.end_token(); t++)
        if (SyntaxElement::from_token(t).is(StandardKeyword::Throw))
            return not_supported_because(
                n, "temp.explicit",
                "a dynamic exception specification in an explicit "
                "instantiation of a function");
    Specified s;
    uint32_t index = 0;
    VTRY(r, named_specialization(n, d, lead, false, extern_, s, index));
    /* [temp.spec]/5: after an explicit specialization it has no effect: the
       specialization's linkage and emission stay */
    if (instantiations.at_index(index).explicit_specialization)
        return AnalysisResult::WellFormed;
    EntityIndex e = instantiations.at_index(index).specialization;
    mark_explicit_instantiation(e, extern_);
    /* [ext:gnu_attributes] [impl.clang]: a visibility attribute on the
       explicit instantiation (libc++'s _LIBCPP_EXPORTED_FROM_ABI on an extern
       template of a hidden function template) decides the specialization's
       symbol, over the template's own */
    GnuAttributeSet written;
    uint32_t unread = lead;
    for (SyntaxElement attribute : d.elements()) {
        if (!unread--)
            break;
        VTRY(a, gnu_attribute_specifier(attribute, written));
    }
    GnuFlags visibility = (s.gnu_flags | written.flags) & gnu_visibility_flags;
    if (visibility) {
        entity_table[e].gnu_flags -= gnu_visibility_flags;
        entity_table[e].gnu_flags |= visibility;
    }
    return AnalysisResult::WellFormed;
}

size_t SemanticAnalysis::instantiation_bucket(EntityIndex t,
                                              const TemplateArgument *a,
                                              uint32_t count)
{
    uint64_t h = t.index();
    auto mix = [&](uint64_t v) {
        h = (h ^ v) * 0x9E3779B97F4A7C15u;
        h ^= h >> 29;
    };
    for (const auto &argument : common::vspan(a, count)) {
        mix(static_cast<uint64_t>(argument.type.bits) << 8 |
            static_cast<uint64_t>(argument.kind));
        mix(argument.value);
        mix(static_cast<uint64_t>(argument.template_entity.index()) << 32 |
            argument.count);
    }
    return h >> 48;
}

uint32_t SemanticAnalysis::find_instantiation(EntityIndex t,
                                              const TemplateArgument *a,
                                              uint32_t count) const
{
    instantiations_by_key.update(
        instantiations, [&](const InstantiationRecord &x) {
            return instantiation_bucket(
                x.template_entity, template_arguments.data() + x.first_argument,
                x.argument_count);
        });
    for (uint32_t k =
             instantiations_by_key.first(instantiation_bucket(t, a, count));
         k; k = instantiations_by_key.after(k)) {
        const InstantiationRecord &x =
            instantiations[InstantiationRef::from_number(k)];
        if (x.template_entity != t || x.argument_count != count)
            continue;
        bool same = true;
        for (uint32_t i = 0; i < x.argument_count && same; i++)
            same = template_arguments[x.first_argument + i] == a[i];
        if (same)
            return k;
    }
    return 0;
}

uint32_t
SemanticAnalysis::record_instantiation(const FunctionTemplate &ft,
                                       const TemplateArgument *arguments,
                                       uint32_t count)
{
    InstantiationRecord record;
    record.template_entity = ft.entity;
    record.first_argument = template_arguments.size();
    record.argument_count = count;
    for (const auto &argument : common::vspan(arguments, count))
        template_arguments.append(argument);
    EntityIndex scope = entity_table[ft.entity].enclosing;
    if (ft.friend_class)
        scope = ft.friend_class;
    record.scope = entity_table.make(Entity::Kind::BlockScope, 0, scope);
    for (auto [i, parameter] :
         enumerate(template_parameter_entities.run(ft.first_parameter, count)))
        bind_template_argument(record.scope, parameter, arguments[i]);
    if (ft.declarator_first_parameter) {
        for (uint32_t i = 0; i < count; i++) {
            EntityIndex old_p =
                template_parameter_entities[ft.declarator_first_parameter - 1 +
                                            i];
            EntityIndex new_p =
                template_parameter_entities[ft.first_parameter + i];
            if (entity_table[old_p].name != entity_table[new_p].name)
                bind_template_argument(record.scope, old_p, arguments[i]);
        }
    }
    if (ft.outer_instantiation) {
        const InstantiationRecord &ox =
            instantiations[InstantiationRef::from_number(
                ft.outer_instantiation)];
        FunctionTemplate oof =
            function_templates[entity_table[ox.template_entity]
                                   .template_record];
        uint32_t first = ox.first_argument;
        if (ox.pattern) {
            oof = function_templates[TemplateRef::from_number(ox.pattern)];
            first = ox.first_deduced;
        }
        for (uint32_t i = 0; i < oof.parameter_count; i++)
            bind_template_argument(
                record.scope,
                template_parameter_entities[ft.outer_first_parameter + i],
                template_arguments[first + i]);
    }
    auto index = instantiations.size();
    instantiations.append(record);
    return index;
}

/* the simple-template-id a simple-declaration of one declarator with an
   initializer declares (the declarator-id of a variable template's
   explicit specialization), or 0 */
/* [dcl.decl]: the declarator-id behind a declarator's * operators (the
   template-id of template<class U> int *v<U*>); a reference's is left, its
   specialization needing an initializer ([dcl.init.ref]/3) */
SyntaxRef SemanticAnalysis::declarator_id_under_pointers(SyntaxRef d,
                                                         bool references)
{
    while (d.is(SyntaxKind::PtrDeclarator) && d.size() == 2 &&
           first_element(d.elements()).size()) {
        SyntaxElement op =
            first_element(first_element(d.elements()).elements());
        if (!op.is(PreprocessingOpOrPunc::Star) &&
            !(references && op.is(PreprocessingOpOrPunc::Ampersand,
                                  PreprocessingOpOrPunc::AmpersandAmpersand)))
            break;
        d = first_element(d.elements(1));
    }
    /* ... and under array bounds (template<> char v<char>[] = "x") */
    while (d.is(SyntaxKind::NoptrDeclarator) && d.size() >= 3 &&
           first_element(d.elements(1)).is(PreprocessingOpOrPunc::LeftBracket))
        d = first_element(d.elements());
    return d;
}

SyntaxRef SemanticAnalysis::variable_specialization_id(SyntaxRef d,
                                                       bool references) const
{
    /* [temp.static]/1: a member's declaration is a member-declaration whose
       one declarator is a member-declarator (a partial specialization of a
       member variable template) */
    if (!d.is(SyntaxKind::SimpleDeclaration, SyntaxKind::MemberDeclaration) ||
        d.size() != 3)
        return 0;
    /* ... or without one (a declaration, [temp.expl.spec]/13) */
    SyntaxRef id = DeclarationTail(d, 0).second;
    if (id.is(SyntaxKind::MemberDeclaratorList) && id.size() == 1)
        id = first_element(id.elements());
    if (id.is(SyntaxKind::InitDeclarator, SyntaxKind::MemberDeclarator)) {
        auto item = id;
        if (item.size() != 2)
            return 0;
        id = first_element(item.elements());
    }
    id = declarator_id_under_pointers(id, references);
    if (!id.is(SyntaxKind::SimpleTemplateId))
        return 0;
    LookupResult x;
    EntityIndex named = 0;
    if (!template_id_name(id, x, named) || x.ambiguous ||
        !variable_template_of(named))
        return 0;
    return id;
}

/* [temp.expl.spec]/1, [dcl.meaning]/1: the same with a qualified
   template-id, N::name<args>, its qualifier a namespace or class the template
   is a member of ([namespace.qual]/2); qualifier is that scope */
SyntaxRef SemanticAnalysis::qualified_variable_specialization_id(
    SyntaxRef d, EntityIndex &qualifier, bool references, bool instantiation)
{
    qualifier = 0;
    variable_specialization_misplaced = false;
    if (!d.is(SyntaxKind::SimpleDeclaration) || d.size() != 3)
        return 0;
    /* ... with an initializer or without one (a declaration) */
    SyntaxRef id = DeclarationTail(d, 0).second;
    if (id.is(SyntaxKind::InitDeclarator)) {
        auto item = id;
        if (item.size() != 2)
            return 0;
        id = first_element(item.elements());
    }
    id = declarator_id_under_pointers(id, references);
    if (!id.qualified_id())
        return 0;
    auto q = id.qualified_id();
    SyntaxElement named_id = last_element(q.elements());
    if (q.size() != 2 || !q.nested_name_specifier() ||
        !named_id.is(SyntaxKind::SimpleTemplateId) ||
        !first_element(named_id.elements()).is_identifier())
        return 0;
    DeclaratorMeaning m;
    if (declarator_qualifier(q.nested_name_specifier(), m) !=
        AnalysisResult::WellFormed)
        return 0;
    /* [temp.class.spec.mfunc]/1, [temp.expl.spec]/2: the member template
       of a class that is no template's, specialized in the namespace scope
       enclosing the class (the namespace scope of its definition) */
    EntityIndex home = {};
    EntityIndex named = {};
    if (m.qualified_namespace) {
        home = m.namespace_qualifier;
        qualifier = home;
        LookupResult x = lookup_in_namespace(
            home, tokens.identifier(named_id.first_token()), LookupFilter::Any);
        named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (x.ambiguous)
            named = {};
    } else if (m.qualifier &&
               entity_table[m.qualifier].kind == Entity::Kind::ClassType) {
        qualifier = m.qualifier;
        home = entity_table[qualifier].enclosing;
        named = entity_table.find(qualifier,
                                  tokens.identifier(named_id.first_token()));
    }
    if (!named || !variable_template_of(named))
        return 0;
    /* [temp.expl.spec]/2: declared in a namespace that encloses the
       template's (clang's error otherwise) */
    EntityIndex scope = home;
    while (scope != current_scope && scope)
        scope = entity_table[scope].enclosing;
    /* ([temp.explicit]/2 before C++11 has no such rule for an explicit
       instantiation: [impl.clang] accepted, without a diagnostic) */
    bool anywhere =
        instantiation && m.qualified_namespace &&
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences);
    if (scope != current_scope && !anywhere) {
        variable_specialization_misplaced = true;
        return 0;
    }
    return named_id;
}

/* the template-name of a declarator-id written as a simple-template-id,
   bare or after a nested-name-specifier (T name<args> = init, T N::name<args>):
   when lookup finds it held by a declaration not analysed (its template's
   own declaration refused), that declaration is the cause, which --why
   follows ([temp.expl.spec]/1, [temp.explicit]/3) */
AnalysisResult SemanticAnalysis::held_specialization_name(SyntaxRef n,
                                                          SyntaxRef declarator,
                                                          const char *rule)
{
    SyntaxRef id = declarator;
    if (id.is(SyntaxKind::InitDeclarator) && id.size() == 2)
        id = first_element(id.elements());
    EntityIndex scope = {};
    if (auto q = id.qualified_id()) {
        if (q.size() != 2 || !q.nested_name_specifier())
            return AnalysisResult::WellFormed;
        DeclaratorMeaning m;
        AnalysisResult qr = declarator_qualifier(q.nested_name_specifier(), m);
        /* (a qualifier the declaration may not have: [dcl.meaning]/1) */
        if (qr == AnalysisResult::IllFormed)
            return qr;
        if (qr != AnalysisResult::WellFormed)
            return AnalysisResult::WellFormed;
        if (m.qualified_namespace)
            scope = m.namespace_qualifier;
        else
            scope = m.qualifier;
        if (!scope)
            return AnalysisResult::WellFormed;
        id = first_element(q.elements(1));
    }
    if (!id.is(SyntaxKind::SimpleTemplateId) ||
        !first_element(id.elements()).is_identifier())
        return AnalysisResult::WellFormed;
    uint32_t name = tokens.identifier(first_element(id.elements()).token());
    LookupResult x;
    if (scope)
        x = lookup_qualified(scope, name, LookupFilter::Any);
    else
        x = lookup_unqualified(name, LookupFilter::Any);
    if (x.entity || !x.unknown_entity)
        return AnalysisResult::WellFormed;
    /* [temp.expl.spec]/2, [temp.explicit]/3: a variable template's
       explicit specialization, or (from C++11, clang's choice) explicit
       instantiation, by a qualified name is declared in a namespace that
       encloses the template's (clang's "not in a namespace enclosing") */
    bool specialization = !strcmp(rule, "temp.expl.spec");
    if (scope && is_namespace(scope) &&
        names_variable_template(x.unknown_entity) &&
        (specialization ||
         tokens.files.behavior.has(LanguageFeature::RvalueReferences))) {
        EntityIndex s = entity_table[x.unknown_entity].enclosing;
        while (s && s != current_scope)
            s = entity_table[s].enclosing;
        if (s != current_scope)
            return ill_formed(n,
                              "a variable template is explicitly specialized "
                              "or instantiated in a namespace that encloses "
                              "it",
                              rule);
    }
    /* [temp.expl.spec]/1, [temp.explicit]/3: a declarator that is no
       function's names a variable template's specialization: a name that
       only function templates have names none ([impl.clang] "no variable
       template matches specialization") */
    if (names_function_template(x.unknown_entity) &&
        !names_variable_template(x.unknown_entity))
        return ill_formed(n,
                          "a variable's template-id names no variable "
                          "template",
                          rule);
    AnalysisResult refused = not_supported(n, rule);
    name_lookup_detail(first_element(id.elements()).token(), x);
    return refused;
}

/*
 * [temp.expl.spec]/1: a variable template's explicit specialization
 * template<> T name<args> = init;: the specialization's variable, declared
 * by this declaration as an instantiation declares one by the template's
 * (declare_variable_specialization), which no instantiation makes then;
 * inline only if declared so ([temp.expl.spec]/12).  One the program used
 * before is not analysed ([temp.expl.spec]/7: clang's error).
 */
AnalysisResult SemanticAnalysis::variable_specialization(SyntaxRef n,
                                                         SyntaxRef inner,
                                                         SyntaxRef id,
                                                         EntityIndex qualifier)
{
    LookupResult x;
    EntityIndex named = 0;
    if (qualifier) {
        if (is_namespace(qualifier))
            x = lookup_in_namespace(qualifier,
                                    tokens.identifier(id.first_token()),
                                    LookupFilter::Any);
        else
            x.entity = entity_table.find(qualifier,
                                         tokens.identifier(id.first_token()));
        named = x.entity;
        if (!named)
            named = x.unknown_entity;
    } else {
        template_id_name(id, x, named);
    }
    TemplateRef vt = variable_template_of(named);
    /* [temp.expl.spec]/2: in a class, of the class's own member template
       (clang: "variable template specialization of 'N' not in class 'A'
       or an enclosing namespace") */
    if (vt && defining_class && !qualifier &&
        entity_table[function_templates[vt].entity].enclosing !=
            defining_class &&
        is_class_entity(entity_table[function_templates[vt].entity].enclosing))
        return ill_formed(n,
                          "a member variable template's specialization "
                          "declared in another class",
                          "temp.expl.spec");
    OwnedArray<TemplateArgument> arguments;
    declaring_specializations++;
    AnalysisResult r{};
    if (qualifier)
        r = template_id_arguments_in(id, vt, qualifier, arguments);
    else
        r = template_id_arguments(id, vt, arguments);
    declaring_specializations--;
    if (r != AnalysisResult::WellFormed)
        return r;
    for (const TemplateArgument &a : arguments)
        if (a.kind == TemplateArgument::KindT::Pack ||
            depends_on_template_parameter(a.type) || a.template_entity)
            return not_supported_because(
                n, "temp.expl.spec",
                "a variable specialization with pack or dependent arguments");
    const FunctionTemplate ft = function_templates[vt];
    auto count = arguments.size();
    /* [temp.expl.spec]: a declaration of a specialization already declared
       explicitly, without an initializer, redeclares it (no rules yet) */
    uint32_t prior = find_instantiation(ft.entity, arguments.data(), count);
    bool initialized = inner.size() == 3 && DeclarationTail(inner, 0).second.is(
                                                SyntaxKind::InitDeclarator);
    if (prior && count == ft.parameter_count &&
        instantiations[InstantiationRef::from_number(prior)]
            .explicit_specialization) {
        if (!initialized)
            return not_supported_because(
                n, "temp.expl.spec",
                "a redeclaration of an explicit variable specialization");
        /* [temp.expl.spec]/14: a static data member template's
           specialization declared, now defined
           (declare_variable_specialization) */
        EntityIndex declared =
            instantiations[InstantiationRef::from_number(prior)].specialization;
        if (declared && !entity_table[declared].defined) {
            variable_instantiating = prior;
            declarator_template_id = true;
            ScopedValue<bool> of_specialization(specialization_declarator,
                                                true);
            r = simple_declaration(inner);
            declarator_template_id = false;
            variable_instantiating = 0;
            return r;
        }
    }
    if (count != ft.parameter_count ||
        find_instantiation(ft.entity, arguments.data(), count))
        return ill_formed(n,
                          "a variable specialization already used "
                          "or with a wrong argument count",
                          "temp.expl.spec");
    uint32_t index = record_instantiation(ft, arguments.data(), count);
    instantiations.at_index(index).explicit_specialization = true;
    variable_instantiating = index + 1;
    declarator_template_id = true;
    {
        /* [temp.expl.spec]: its name is the template-id, so a placeholder
           type's ([dcl.spec.auto]) is deduced as a variable's */
        ScopedValue<bool> of_specialization(specialization_declarator, true);
        r = simple_declaration(inner);
    }
    declarator_template_id = false;
    variable_instantiating = 0;
    if (r != AnalysisResult::WellFormed)
        return r;
    if (!instantiations.at_index(index).specialization)
        return not_supported_because(
            n, "temp.expl.spec",
            "a variable specialization that declared no variable");
    instantiations.at_index(index).defined = true;
    return AnalysisResult::WellFormed;
}

/*
 * [temp.explicit]/1: template T name<args>; instantiates the variable
 * template's specialization (as its use does, instantiate_variable), whose
 * type the declaration shall repeat.
 */
AnalysisResult SemanticAnalysis::variable_explicit_instantiation(
    SyntaxRef n, SyntaxRef d, uint32_t lead, SyntaxRef id, bool extern_,
    EntityIndex qualifier)
{
    SyntaxElement specifiers = first_element(d.elements());
    if (lead || !specifiers.is(SyntaxKind::DeclSpecifierSeq))
        return not_supported_because(
            n, "temp.explicit",
            "an attributed variable instantiation or one without specifiers");
    LookupResult x;
    EntityIndex named = 0;
    template_id_name(id, x, named, qualifier);
    TemplateRef vt = variable_template_of(named);
    if (!vt)
        return not_supported_because(
            n, "temp.explicit",
            "a variable instantiation naming no variable template");
    OwnedArray<TemplateArgument> arguments;
    VTRY(r, template_id_arguments(id, vt, arguments));
    if (dependent_arguments(arguments))
        return not_supported_because(
            n, "temp.explicit",
            "a variable template instantiation with dependent arguments");
    for (const TemplateArgument &a : arguments)
        if (a.kind == TemplateArgument::KindT::Pack || a.template_entity)
            return not_supported_because(n, "temp.explicit",
                                         "a variable template instantiation "
                                         "with a pack or template argument");
    Specified s;
    VTRY_SET(r, decl_specifier_seq(specifiers, s, false));
    if (s.static_ || s.extern_ || s.typedef_ || s.constexpr_ || s.inline_)
        return not_supported_because(
            n, "temp.explicit",
            "a variable template instantiation with an extra specifier");
    for (SyntaxElement part : d.elements()) {
        /* [dcl.ptr]: a pointer or reference declarator around the
           template-id makes the type it repeats */
        while (part.is(SyntaxKind::PtrDeclarator) && part.size() == 2 &&
               first_element(part.elements()).ptr_operator()) {
            DeclaratorMeaning m;
            VTRY_SET(
                r, pointer_operator(first_element(part.elements()), s.type, m));
            part = last_element(part.elements());
        }
        if (part.is(SyntaxKind::PtrDeclarator, SyntaxKind::Declarator,
                    SyntaxKind::NoptrDeclarator))
            return not_supported_because(n, "temp.explicit",
                                         "a variable template instantiation "
                                         "with an array or function "
                                         "declarator");
    }
    /* [temp.explicit]/5 (CWG 1584 wording in [temp.expl.spec]): an
       explicit instantiation of an explicit specialization has no
       effect ([impl.clang] a warning) */
    bool specialized = false;
    if (uint32_t prior = find_instantiation(function_templates[vt].entity,
                                            arguments.data(), arguments.size()))
        specialized =
            instantiations.at_index(prior - 1).explicit_specialization;
    EntityIndex e = 0;
    VTRY_SET(
        r, instantiate_variable(n, vt, arguments.data(), arguments.size(), e));
    /* (an explicit instantiation declaration before the definition left
       the specialization without one, which is not completed here) */
    if (!extern_ && !entity_table[e].defined &&
        entity_table[e].details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::Declaration)
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation definition after a declaration that "
            "came before the template's definition");
    /* (the type repeated; not a second explicit instantiation, a template
       with internal linkage or one outside the enclosing namespaces, which
       clang reports: not yet) [impl.clang] */
    const FunctionTemplate &primary = function_templates[vt];
    /* (a static data member's static is no internal linkage,
       [basic.link]/4; its namespace is its class's) */
    EntityIndex home = entity_table[primary.entity].enclosing;
    bool member = !is_namespace(home);
    while (home && !is_namespace(home))
        home = entity_table[home].enclosing;
    /* (the type and the namespace are still checked, as clang does)
       [impl.clang] */
    if (specialized && !namespace_encloses(current_scope, home))
        return ill_formed_at_token(
            id.first_token(),
            "an explicit instantiation outside the enclosing namespaces",
            "temp.explicit");
    if (specialized && entity_table[e].type == s.type)
        return AnalysisResult::WellFormed;
    if (specialized)
        return ill_formed(n, "a variable instantiation of mismatched type",
                          "temp.explicit");
    bool internal = false;
    if (!member && primary.declarator &&
        first_element(primary.declarator.elements())
            .is(SyntaxKind::DeclSpecifierSeq))
        for (auto sp : first_element(primary.declarator.elements()).elements())
            if (sp.is(StandardKeyword::Static))
                internal = true;
    if (!(entity_table[e].type == s.type) || internal ||
        /* (a definition may follow a declaration, [temp.explicit]/12) */
        (entity_table[e].details().explicitly_instantiated !=
             EntityDetails::InstantiationKind::None &&
         entity_table[e].details().explicitly_instantiated !=
             EntityDetails::InstantiationKind::Declaration) ||
        (!namespace_encloses(current_scope, home) &&
         /* ([impl.clang] anywhere before C++11:
            qualified_variable_specialization_id) */
         tokens.files.behavior.has(LanguageFeature::RvalueReferences)))
        return ill_formed(n,
                          "a variable instantiation of mismatched "
                          "type, linkage or namespace",
                          "temp.explicit");
    /* [temp.explicit]/5: the definition of a member variable template
       shall be in scope at an explicit instantiation definition (clang's
       "explicit instantiation of undefined variable template"); an
       in-class initializer of one that is not inline defines nothing
       ([class.static.data]/4) and an out-of-class declaration does.
       Undefined when the primary and every partial specialization were
       declared in the class only, none inline or constexpr
       ([dcl.constexpr]/1: such a static data member is inline) */
    TemplateRef selected = vt;
    if (uint32_t used = find_instantiation(function_templates[vt].entity,
                                           arguments.data(), arguments.size()))
        if (uint32_t pattern = instantiations.at_index(used - 1).pattern)
            selected = TemplateRef::from_number(pattern);
    if (member && !extern_ && !member_variable_template_defined(selected))
        return ill_formed(n,
                          "explicit instantiation of an undefined variable "
                          "template",
                          "temp.explicit");
    mark_explicit_instantiation(e, extern_);
    return AnalysisResult::WellFormed;
}

/* whether the member variable template vt, or the partial specialization
   vt, has a definition: declared outside the class, or inline
   or constexpr in it, or a member of a class template's specialization */
bool SemanticAnalysis::member_variable_template_defined(TemplateRef vt) const
{
    /* [impl.clang]: a member of a class template's specialization is
       defined by its in-class initializer as instantiated */
    EntityIndex c = entity_table[function_templates[vt].entity].enclosing;
    bool instantiated = c && entity_table[c].instantiation;
    const FunctionTemplate &f = function_templates[vt];
    SyntaxRef d = f.declarator;
    if (!d || !d.is(SyntaxKind::MemberDeclaration) ||
        (f.definition && !f.definition.is(SyntaxKind::MemberDeclaration)))
        return true;
    if (instantiated && declares_initializer(d))
        return true;
    SyntaxElement specifiers =
        first_element(d.elements(leading_gnu_attributes(d)));
    if (specifiers && specifiers.is(SyntaxKind::DeclSpecifierSeq))
        for (auto sp : specifiers.elements())
            if (sp.is(StandardKeyword::Constexpr) ||
                sp.is(StandardKeyword::Inline))
                return true;
    return false;
}

/* [temp.arg]/1: the arguments written from a trailing template parameter
   pack's position on are its elements (f<int, float> of template<class... T>
   void f(): one pack of two), as template_id_arguments gathers them */
void SemanticAnalysis::gather_trailing_pack(
    TemplateRef t, OwnedArray<TemplateArgument> &values)
{
    const FunctionTemplate &f = function_templates[t];
    if (!f.parameter_count ||
        !template_parameter_is_pack(f.first_parameter + f.parameter_count - 1))
        return;
    uint32_t p = f.parameter_count - 1;
    if (values.size() <= p)
        return;
    if (values.size() == p + 1 &&
        values[p].kind == TemplateArgument::KindT::Pack)
        return;
    OwnedArray<TemplateArgument> elements;
    for (size_t i = p; i < values.size(); i++)
        elements.append(values[i]);
    values.resize(p);
    values.append(make_pack({elements.data(), elements.size()}));
}

/*
 * [temp.deduct.decl]/1: "template argument deduction is performed to identify
 * the specialization to which the declaration refers ... P is the type of the
 * function template being considered as a potential match and A is ... the
 * function type from the declaration": whether it succeeds for candidate,
 * the template arguments written taken first ([temp.arg.explicit]), the
 * defaults and associated constraints checked as in any deduction
 * ([temp.deduct]/5).
 */
AnalysisResult
SemanticAnalysis::declared_template_matches(SyntaxRef at, TemplateRef candidate,
                                            const DeclaredTemplateId &d,
                                            bool &matches, bool check_type)
{
    matches = false;
    const FunctionTemplate c = function_templates[candidate];
    /* ([namespace.def]/5: a member of an inline namespace of the owner is a
       member of the owner too: libc++'s std::swap is std::__1::swap) */
    EntityIndex home = entity_table[c.entity].enclosing;
    while (home != d.owner && home && entity_table[home].inline_)
        home = entity_table[home].enclosing;
    if (home != d.owner || c.primary ||
        !entity_table[c.entity].has_qualifiers(d.cv, d.ref))
        return AnalysisResult::WellFormed;
    OwnedArray<TemplateArgument> values;
    OwnedArray<bool> set;
    if (d.id) {
        /* [temp.arg.explicit]/6: more arguments than parameters: not this
           template (no pack) */
        OwnedArray<SyntaxElement> text;
        OwnedArray<bool> text_expansion;
        if (written_arguments_of(d.id, text, text_expansion) !=
            AnalysisResult::WellFormed)
            return AnalysisResult::WellFormed;
        bool pack_last = c.parameter_count &&
                         template_parameter_is_pack(c.first_parameter +
                                                    c.parameter_count - 1);
        if (text.size() > c.parameter_count && !pack_last)
            return AnalysisResult::WellFormed;
        /* [temp.deduct.decl]/1: a parameter beyond the written arguments
           is deduced from the declared type, a default taken only where
           deduction leaves it ([temp.deduct]/5: V8's TValue = MaybeObject
           deduced as FeedbackCell from the return type); the written ones
           are then taken one by one ([temp.arg.explicit]), not completed
           as a template-id's */
        bool deduced_rest = text.size() < c.parameter_count;
        /* a trial: arguments the template's parameters do not take (a
           type-id for a non-type parameter) leave it out, and say
           nothing */
        size_t uses = name_uses.size();
        uint32_t independent = independent_errors;
        uint32_t dependent = dependent_errors;
        size_t unsupported_before = unsupported.size();
        AnalysisResult w = AnalysisResult::WellFormed;
        {
            DiagnosticsSuppressed hush(diagnostics);
            if (deduced_rest)
                w = explicit_function_arguments(d.id, candidate, text,
                                                text_expansion, values);
            else
                w = template_id_arguments(d.id, candidate, values);
        }
        name_uses.resize(uses);
        if (w != AnalysisResult::WellFormed) {
            independent_errors = independent;
            dependent_errors = dependent;
            unsupported.resize(unsupported_before);
            return AnalysisResult::WellFormed;
        }
        gather_trailing_pack(candidate, values);
        if (values.size() > c.parameter_count)
            return AnalysisResult::WellFormed;
    }
    size_t written = values.size();
    for (size_t i = 0; i < c.parameter_count; i++) {
        if (i >= written)
            values.append(TemplateArgument());
        set.append(i < written);
    }
    {
        ScopedValue<bool> declaration_match(matching_declaration, true);
        if (!deduce_type(entity_table[c.entity].type, d.type, values, set,
                         true))
            return AnalysisResult::WellFormed;
    }
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    substituting++;
    AnalysisResult r = default_template_arguments(at, candidate, values, set);
    bool satisfied = true;
    if (r == AnalysisResult::WellFormed)
        r = template_constraints_satisfied(candidate, values, satisfied);
    substituting--;
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    /* [temp.deduct]/8: a substitution failure is a deduction failure */
    if (r == AnalysisResult::IllFormed)
        return AnalysisResult::WellFormed;
    if (r != AnalysisResult::WellFormed)
        return r;
    matches = satisfied;
    if (!matches || !check_type)
        return AnalysisResult::WellFormed;
    /* [temp.deduct.decl]/1: the specialization's function type is the
       declared one; a parameter in a non-deduced context
       ([temp.deduct.type]/5.1, libc++'s type_identity_t<string_view<C>>
       against a const C*) matched by deduce_type is compared here */
    for (bool i : set)
        if (!i)
            return AnalysisResult::WellFormed;
    EntityIndex e = 0;
    const bool existed =
        find_instantiation(c.entity, values.data(), values.size()) != 0;
    /* [temp.deduct]/8: a substitution failure (an enable_if_t that is
       false for these arguments) only says this template is not the one:
       nothing is reported */
    uint32_t independent = independent_errors;
    uint32_t dependent = dependent_errors;
    unevaluated++;
    substituting++;
    {
        DiagnosticsSuppressed hush(diagnostics);
        r = instantiate(at, c.entity, values.data(), values.size(), e);
    }
    substituting--;
    unevaluated--;
    if (!existed && r == AnalysisResult::WellFormed && e)
        instantiations.at_index(entity_table[e].instantiation.index()).probed =
            true;
    if (r == AnalysisResult::IllFormed ||
        (r == AnalysisResult::WellFormed && !e)) {
        independent_errors = independent;
        dependent_errors = dependent;
        matches = false;
        return AnalysisResult::WellFormed;
    }
    if (r != AnalysisResult::WellFormed)
        return r;
    matches = entity_table[e].type == d.type;
    return AnalysisResult::WellFormed;
}

/* ft is the only function template of its name */
bool SemanticAnalysis::sole_function_template(TemplateRef ft) const
{
    OwnedArray<TemplateRef> group;
    function_template_overloads(function_templates[ft].name, group);
    return group.size() <= 1;
}

/*
 * [temp.deduct.decl]/2: "If, for the set of function templates so considered,
 * there is either no match or more than one match after partial ordering has
 * been considered ([temp.func.order]), deduction fails and, in the
 * declaration cases, the program is ill-formed."
 */
AnalysisResult SemanticAnalysis::deduce_declared_template(
    SyntaxRef at, const OwnedArray<TemplateRef> &group,
    const DeclaredTemplateId &d, TemplateRef &chosen)
{
    /* the candidates deduction matches; when partial ordering does not
       separate them, those whose specialization's type is the declared one
       ([temp.deduct.decl]/1: a parameter in a non-deduced context matches
       any argument in deduction) */
    bool tied = false;
    VTRY(r, deduce_declared_template_among(at, group, d, chosen, false, tied));
    if (!tied)
        return r;
    return deduce_declared_template_among(at, group, d, chosen, true, tied);
}

AnalysisResult SemanticAnalysis::deduce_declared_template_among(
    SyntaxRef at, const OwnedArray<TemplateRef> &group,
    const DeclaredTemplateId &d, TemplateRef &chosen, bool check_type,
    bool &tied)
{
    tied = false;
    OwnedArray<TemplateRef> matched;
    for (TemplateRef g : group) {
        bool matches = false;
        VTRY(r, declared_template_matches(at, g, d, matches, check_type));
        if (matches)
            matched.append(g);
    }
    if (matched.empty())
        return not_supported_because(
            at, "temp.deduct.decl",
            "no function template of the name matches the declaration");
    /* [temp.func.order]/2: the more specialized of each pair, then whether
       the one left is more specialized than every other */
    size_t arguments = type_table[d.type.unqualified()].parameter_count;
    bool unknown = false;
    auto order = [&](TemplateRef f, TemplateRef g) {
        return function_template_order(f, g, arguments, unknown, false, false,
                                       OrderingContext::FunctionType);
    };
    TemplateRef best = matched[0];
    for (size_t i = 1; i < matched.size(); i++)
        if (order(matched[i], best) > 0)
            best = matched[i];
    for (TemplateRef other : matched) {
        if (other == best)
            continue;
        int result = order(best, other);
        if (unknown)
            return not_supported_because(
                at, "temp.func.order",
                "a declaration naming overloaded function templates whose "
                "partial ordering is unknown");
        if (result <= 0 && !check_type && matched.size() > 1) {
            tied = true;
            return AnalysisResult::WellFormed;
        }
        /* [temp.deduct.decl]/2: "If ... there is ... more than one
           match after partial ordering has been considered ...,
           deduction fails and, in the declaration cases, the program is
           ill-formed." */
        if (result <= 0)
            return ill_formed(at,
                              "a function template specialization that "
                              "ambiguously refers to more than one function "
                              "template",
                              "temp.deduct.decl");
    }
    chosen = best;
    return AnalysisResult::WellFormed;
}

/*
 * [temp.expl.spec]/1 and [temp.explicit]/3: the function template's
 * specialization the declaration names: its declarator-id the template's
 * name or a simple-template-id of it ([temp.arg.explicit]/3), the
 * arguments not given deduced from the declarator's function type
 * ([temp.deduct.decl]/1: "the function template ... whose type matches
 * the declared type"), which shall be the specialization's.  An explicit
 * instantiation declaration's specialization is declared, its definition
 * left to its uses; an explicit specialization makes the specialization,
 * which no instantiation defines then ([temp.expl.spec]/7: it shall be
 * declared before a use that would instantiate it).
 */
AnalysisResult SemanticAnalysis::named_specialization(
    SyntaxRef n, SyntaxRef declaration, uint32_t lead, bool specialization,
    bool extern_, Specified &s, uint32_t &index, EntityIndex friend_of)
{
    index = 0;
    /* the explicit arguments of the declarator-id's template-id, noted for a
       call (template_callee_parts), are no call's: the next call of the
       name would take them as its own */
    struct WrittenArgumentsClear {
        SemanticAnalysis &a;
        ~WrittenArgumentsClear()
        {
            a.overloaded_written.clear();
            a.overloaded_written_expansion.clear();
            a.overloaded_written_at = 0;
        }
    } clear_written = {*this};
    const char *rule = "temp.explicit";
    if (specialization)
        rule = "temp.expl.spec";
    SyntaxTail tail(declaration, lead);
    SyntaxRef conversion = conversion_function_id_of(declaration);
    uint32_t has_spec =
        tail.size() > 0 && tail[0].is(SyntaxKind::DeclSpecifierSeq);
    if (leading_gnu_attributes(declaration) != lead)
        return not_supported_because(n, rule, "leading attributes");
    /* (a constructor need not have a decl-specifier-seq, [class.ctor]/1:
       whether this is one is known once the template's class is,
       below) */
    if (!has_spec && !conversion && !specialization && friend_of)
        return not_supported_because(
            n, rule, "no decl-specifier-seq (a constructor or destructor)");
    if (tail.size() != 2 + has_spec || tail[has_spec].is_token())
        return not_supported_because(
            n, rule, "a declaration of another form (no declarator)");
    if (!tail[has_spec].is(SyntaxKind::NoptrDeclarator, SyntaxKind::Declarator,
                           SyntaxKind::PtrDeclarator)) {
        /* [class.qual]/2: in A<int>::A<int>(...) the name after :: is the
           injected-class-name, which names the constructor; a constructor
           name takes no template arguments ([temp.names]/3: clang's
           "qualified reference to 'A' is a constructor name rather than a
           template name") */
        SyntaxElement declared = tail[has_spec];
        if (declared.is(SyntaxKind::InitDeclarator) && declared.size())
            declared = first_element(declared.elements());
        if (declared.is(SyntaxKind::QualifiedId) && declared.size() == 2) {
            SyntaxElement qualifier = first_element(declared.elements());
            SyntaxElement last = last_element(declared.elements());
            SyntaxElement before;
            if (qualifier.is(SyntaxKind::NestedNameSpecifier) &&
                qualifier.size() == 2)
                before = first_element(qualifier.elements());
            if (last.is(SyntaxKind::SimpleTemplateId) && last.size() &&
                before.is(SyntaxKind::SimpleTemplateId) && before.size() &&
                first_element(last.elements()).is_identifier() &&
                first_element(before.elements()).is_identifier() &&
                tokens.identifier(first_element(last.elements()).token()) ==
                    tokens.identifier(first_element(before.elements()).token()))
                return ill_formed(last,
                                  "a name after :: that is its class's "
                                  "injected-class-name names the "
                                  "constructor, which takes no template "
                                  "arguments",
                                  "class.qual");
        }
        VTRY(held, held_specialization_name(n, tail[has_spec], rule));
        return not_supported_because(
            n, rule, "a declarator that is neither noptr nor ptr");
    }
    /* a mem-initializer-list is a constructor's body ([class.base.init]),
       which only an explicit specialization defines here */
    bool ctor_body =
        declaration.is(SyntaxKind::FunctionDefinition) && specialization &&
        !declaration.function_definition().function_body().deleted() &&
        !declaration.function_definition().function_body().defaulted() &&
        declaration.function_definition().function_body().ctor_initializer();
    if (declaration.is(SyntaxKind::FunctionDefinition) &&
        !declaration.function_definition().function_body().plain() &&
        !ctor_body &&
        !(specialization &&
          declaration.function_definition().function_body().deleted()))
        return not_supported_because(
            n, rule, "a function definition with a non-plain body");
    if (declaration.is(SyntaxKind::SimpleDeclaration,
                       SyntaxKind::MemberDeclaration) &&
        !tail[has_spec + 1].is(PreprocessingOpOrPunc::Semicolon))
        return not_supported_because(
            n, rule, "a declaration with an initializer-like tail");
    /* (a friend declaration is in its class, naming the namespace's
       template: [namespace.memdef]/3) */
    if (!friend_of &&
        (!is_namespace(current_scope) || defining_class ||
         function_state.active) &&
        !(specialization && defining_class && !function_state.active))
        return not_supported_because(n, rule, "not at namespace scope");
    /* the declared type; what the declarator records for claims is the
       specialization's, which the definition (if any) records again */
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    EntityIndex outer = current_scope;
    Qualifiers saved_cv = function_cv;
    RefQualifier saved_ref = function_ref;
    OwnedArray<ParameterMeaning> saved_parameters =
        static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
    DeclaratorMeaning m;
    QualifiedType type;
    AnalysisResult r = AnalysisResult::WellFormed;
    if (has_spec) {
        ScopedValue allowed(explicit_allowed, explicit_allowed || conversion);
        /* a friend's deduction would instantiate a template whose
           argument is the class being defined: not yet */
        placeholder_allowed = !friend_of;
        r = decl_specifier_seq(tail[0], s, false);
    }
    Qualifiers cv = cv_none;
    RefQualifier ref = RefQualifier::None;
    if (r == AnalysisResult::WellFormed) {
        type = s.type;
        /* [class.ctor]/4: no return type is written for a constructor,
           whose templates' type returns void (as
           constructor_template_declarator makes it) */
        if (!conversion && !s.has_type && (specialization || !has_spec))
            type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
        if (conversion)
            r = qualified_conversion_type(declaration, conversion, type);
    }
    if (r == AnalysisResult::WellFormed) {
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        function_parameters.clear();
        declarator_template_id = true;
        ScopedValue<bool> of_specialization(specialization_declarator,
                                            specialization);
        ScopedValue<bool> of_friend(friend_declarator,
                                    friend_declarator || friend_of);
        r = declarator(declaration, tail[has_spec], type, m);
        declarator_template_id = false;
        /* (in a class, a member's qualifiers, which the type holds) */
        const struct Type &f = type_table[type.unqualified()];
        if (r == AnalysisResult::WellFormed && !friend_of && !s.static_ &&
            defining_class && f.kind == Type::Kind::Function &&
            (f.function_cv || f.function_ref != RefQualifier::None)) {
            function_cv = f.function_cv;
            function_ref = f.function_ref;
            type = QualifiedType::make(
                type_table.function_qualified(type.unqualified(), cv_none,
                                              RefQualifier::None),
                type.cv());
        }
        cv = function_cv;
        ref = function_ref;
        if (r == AnalysisResult::WellFormed)
            r = misplaced_function_qualifiers(
                declaration, type,
                entity_table[current_scope].kind == Entity::Kind::ClassType ||
                    m.qualifier != 0);
    }
    bool defaults = false;
    for (const ParameterMeaning &p : function_parameters)
        if (p.default_argument)
            defaults = true;
    current_scope = outer;
    function_cv = saved_cv;
    function_ref = saved_ref;
    function_parameters =
        static_cast<OwnedArray<ParameterMeaning> &&>(saved_parameters);
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    if (r != AnalysisResult::WellFormed)
        return r;
    /* [temp.expl.spec]/14 and [temp.explicit]/2's kinds of declaration;
       default arguments are [dcl.fct.default]/4's error */
    /* [dcl.meaning]/1: an explicit instantiation may name the template by
       a namespace-qualified declarator-id */
    if (!m.has_id || m.literal_operator ||
        (!m.qualifier && !defining_class &&
         (cv || ref != RefQualifier::None)) ||
        defaults || type_table[type.unqualified()].kind != Type::Kind::Function)
        return not_supported_because(
            n, rule, "not a function with a named declarator-id");
    if (m.qualifier &&
        entity_table[m.qualifier].kind != Entity::Kind::ClassType)
        return not_supported_because(n, rule,
                                     "a qualifier that is not a class");
    /* [ext:gnu_attributes] a specialization's own symbol may carry
       visibility, abi_tag and exclude_from_explicit_instantiation
       (libc++'s _LIBCPP_HIDE_FROM_ABI); they are the specialization's */
    GnuFlags symbol_flags;
    TokenIndex symbol_abi_tag = 0;
    if (specialization) {
        symbol_flags = (s.gnu_flags | m.gnu_flags) &
                       (gnu_function_symbol_flags | gnu_inline_flags);
        symbol_abi_tag = s.abi_tag;
        if (m.abi_tag)
            symbol_abi_tag = m.abi_tag;
    }
    if (s.typedef_ || s.static_ || s.extern_ ||
        (s.gnu_flags | m.gnu_flags).without(symbol_flags) || s.aligned ||
        m.aligned || s.section || m.section || m.asm_label)
        return not_supported_because(n, rule,
                                     "a storage class, typedef or attribute");
    /* [temp.explicit]/3: "An explicit instantiation of a function
       template ... shall not use the inline, constexpr, or consteval
       specifiers"; a friend declaration naming a specialization
       ([temp.friend]/1) is no explicit instantiation and may */
    if (!specialization && !friend_of && (s.inline_ || s.constexpr_)) {
        /* (before C++11 [impl.clang] accepts and ignores inline: CWG 551
           is applied from C++11) */
        if (s.inline_ && !s.constexpr_ &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            s.inline_ = false;
        else
            return ill_formed(n,
                              "an explicit instantiation shall not use the "
                              "inline, constexpr, or consteval specifiers",
                              "temp.explicit");
    }
    /* the template and the arguments given */
    TokenIndex name = 0;
    TemplateRef ft = 0;
    OwnedArray<TemplateArgument> values;
    bool qualified = false;
    EntityIndex owner_scope = current_scope;
    if (friend_of)
        owner_scope = enclosing_namespace(friend_of);
    /* [temp.expl.spec]/2 (CWG727): in a class's member-specification the
       member templates are the class's own */
    EntityIndex member_of = m.qualifier;
    if (!member_of && specialization && !friend_of && defining_class)
        member_of = defining_class;
    /* [class.ctor]/1: a declarator-id that is the class's name declares a
       constructor, whose templates have no name to find */
    bool constructor = !friend_of && member_of && !m.destructor &&
                       !m.template_id && !conversion &&
                       entity_table[member_of].name == tokens.identifier(m.id);
    /* [class.ctor]/1 (CWG1435): a constructor's declarator-id is the
       injected-class-name, never a template-id of the class's name (clang:
       "out-of-line constructor ... cannot have template arguments") */
    if (!friend_of && member_of && !m.destructor && m.template_id &&
        !conversion && !s.has_type && m.id &&
        entity_table[member_of].name == tokens.identifier(m.id))
        return ill_formed(n,
                          "a constructor's declarator-id shall not be a "
                          "template-id",
                          "class.ctor");
    if (!friend_of && !conversion && !s.has_type && !constructor &&
        !m.destructor)
        return not_supported_because(n, rule,
                                     "no return type (not a constructor)");
    /* a lambda's members are neither explicitly specialized nor
       instantiated ([expr.prim.lambda.closure]): not claimed */
    if (member_of && entity_table[member_of].details().lambda)
        return not_supported_because(n, rule, "a member of a closure type");
    if (member_of) {
        owner_scope = member_of;
        EntityIndex held = 0;
        if (constructor) {
            held = entity_table[member_of].details().constructor_templates;
        } else {
            held = entity_table.find(member_of, tokens.identifier(m.id));
            if (held)
                held = member_templates_of(held);
        }
        if (held)
            ft = member_function_template_of(held);
        /* (of several templates of the name, the arguments are the one's
           chosen below) */
        if (ft && m.template_id && m.template_id.size() > 3 &&
            sole_function_template(ft)) {
            OwnedArray<SyntaxElement> written;
            OwnedArray<bool> expansion;
            VTRY(wr, written_arguments_of(m.template_id, written, expansion));
            VTRY(ar, explicit_function_arguments(m.template_id, ft, written,
                                                 expansion, values));
        }
    } else if (m.qualified_namespace) {
        owner_scope = m.namespace_qualifier;
        /* [temp.explicit]/3: in an enclosing namespace of the template */
        /* ([impl.clang] before C++11 an instantiation from another
           namespace is accepted) */
        if (!friend_of && !namespace_encloses(current_scope, owner_scope) &&
            (!strcmp(rule, "temp.expl.spec") ||
             tokens.files.behavior.has(LanguageFeature::RvalueReferences)))
            return ill_formed_at_token(
                m.id, "outside the template's enclosing namespaces", rule);
        ft = function_template_of(lookup_in_namespace(owner_scope,
                                                      tokens.identifier(m.id),
                                                      LookupFilter::Any)
                                      .unknown_entity);
        /* (of several templates of the name, the arguments are the one's
           chosen below) */
        if (ft && m.template_id && m.template_id.size() > 3 &&
            sole_function_template(ft)) {
            OwnedArray<SyntaxElement> written;
            OwnedArray<bool> expansion;
            VTRY(wr, written_arguments_of(m.template_id, written, expansion));
            VTRY(ar, explicit_function_arguments(m.template_id, ft, written,
                                                 expansion, values));
        }
    } else {
        SyntaxElement callee = SyntaxElement::from_token(m.id);
        if (m.template_id)
            callee = m.template_id;
        else
            ft = function_template_of(
                lookup_unqualified(tokens.identifier(m.id), LookupFilter::Any)
                    .unknown_entity);
        if (m.template_id) {
            size_t before = name_uses.size();
            r = template_callee_parts(callee, name, ft, values, qualified);
            name_uses.resize(before);
            if (r != AnalysisResult::WellFormed)
                return r;
        }
    }
    if (!ft) {
        /* [temp.expl.spec]/2 (CWG727): in a class's member-specification,
           of a member template the class itself declares; a name the
           class has no member of (an enclosing class's, a base's) names
           none (clang: "no function template matches") */
        if (member_of && !m.qualifier && member_of == defining_class &&
            !constructor &&
            !entity_table.find(member_of, tokens.identifier(m.id)))
            return ill_formed_at_token(
                m.id,
                "an explicit specialization in a class names a member "
                "template of that class",
                rule);
        /* the template's own declaration not analysed: that is the cause */
        if (!member_of) {
            LookupResult x;
            if (m.qualified_namespace)
                x = lookup_in_namespace(owner_scope, tokens.identifier(m.id),
                                        LookupFilter::Any);
            else
                x = lookup_unqualified(tokens.identifier(m.id),
                                       LookupFilter::Any);
            if (x.unknown && x.unknown_entity) {
                AnalysisResult refused = not_supported(n, rule);
                name_lookup_detail(m.id, x);
                return refused;
            }
            /* [temp.explicit]/4, [temp.expl.spec]/1: the declaration names
               a specialization of a template; a name that finds nothing,
               or only functions that are no template, names none */
            bool plain_functions =
                x.entity && !x.unknown_entity &&
                entity_table[x.entity].kind == Entity::Kind::Function &&
                !entity_table[x.entity].held_by_template;
            bool nothing = !x.entity && !x.unknown_entity;
            if (!x.unknown && !x.ambiguous && !m.template_id &&
                (plain_functions || nothing))
                return ill_formed_at_token(
                    m.id,
                    "an explicit instantiation or specialization names a "
                    "specialization of a template, and the name finds no "
                    "function template",
                    rule);
        }
        /* [temp.expl.spec]/16: a member of a specialization explicitly
           specialized is one its template declares; a class that declares
           no constructor has only the implicit ones (clang: "does not
           specialize an instantiated member") */
        if (constructor && entity_table[member_of].instantiation &&
            entity_table[member_of].defined &&
            !entity_table[member_of].details().first_constructor &&
            !entity_table[member_of].details().constructor_templates &&
            !strcmp(rule, "temp.expl.spec"))
            return ill_formed_at_token(m.id,
                                       "an explicit specialization of a "
                                       "member of a specialization names a "
                                       "member its template declares, not an "
                                       "implicit constructor",
                                       rule);
        return not_supported_because(
            n, rule, "no function template found for the declarator-id");
    }
    {
        OwnedArray<TemplateRef> group;
        function_template_overloads(function_templates[ft].name, group);
        if (group.size() > 1) {
            DeclaredTemplateId declared;
            if (m.template_id && m.template_id.size() > 3)
                declared.id = m.template_id;
            declared.type = type;
            declared.owner = owner_scope;
            declared.cv = cv;
            declared.ref = ref;
            VTRY(chosen, deduce_declared_template(n, group, declared, ft));
            if (declared.id) {
                values.clear();
                OwnedArray<SyntaxElement> written;
                OwnedArray<bool> expansion;
                VTRY(wr,
                     written_arguments_of(m.template_id, written, expansion));
                VTRY(ar, explicit_function_arguments(m.template_id, ft, written,
                                                     expansion, values));
            }
        }
    }
    const FunctionTemplate f = function_templates[ft];
    const Entity t = entity_table[f.entity];
    gather_trailing_pack(ft, values);
    /* [temp.deduct.decl]/1: a member function template's cv-qualifiers
       are part of the function type compared (the declarator's are
       refused above) */
    /* C++11 [dcl.constexpr]/8: a constexpr non-static member function is
       const: a specialization that is neither const nor constexpr does
       not match one that is (clang: "no function template matches") */
    Qualifiers effective_cv = cv;
    if (s.constexpr_ && t.nonstatic_member &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus14)
        effective_cv |= cv_const;
    /* (the template's own const is implied the same way) */
    bool matches = t.has_qualifiers(effective_cv, ref);
    if (!matches && t.nonstatic_member && t.constexpr_ &&
        tokens.files.behavior.edition < StandardEdition::Cplusplus14 &&
        effective_cv.has(cv_const))
        matches = t.has_qualifiers(effective_cv.without(cv_const), ref);
    if (!matches) {
        if (t.nonstatic_member && (t.constexpr_ || s.constexpr_) &&
            tokens.files.behavior.edition < StandardEdition::Cplusplus14)
            return ill_formed(n,
                              "no function template matches the function "
                              "template specialization",
                              "temp.deduct.decl");
        return not_supported_because(n, "temp.deduct.decl",
                                     "a cv-qualified member function template");
    }
    EntityIndex template_home = t.enclosing;
    while (template_home != owner_scope && template_home &&
           entity_table[template_home].inline_)
        template_home = entity_table[template_home].enclosing;
    /* [namespace.memdef]/3, [temp.friend]/1: an unqualified friend
       template-id names the template unqualified lookup finds, of any
       enclosing scope (friend void f2<>(int); in a namespace's class names
       ::f2) */
    if (friend_of && m.template_id && !m.qualifier && !m.qualified_namespace)
        owner_scope = template_home;
    /* C++03 14.7.2/5: an explicit instantiation in another namespace than
       the template's is a warning before C++11 [impl.clang] (an error
       after, [temp.explicit]/4) */
    if (!specialization && !friend_of && !f.primary &&
        !tokens.files.behavior.has(LanguageFeature::RvalueReferences) &&
        is_namespace(owner_scope) && is_namespace(template_home))
        owner_scope = template_home;
    if (template_home != owner_scope || f.primary)
        return ill_formed(
            n, "the template is a member of another scope or primary", rule);
    /* [temp.deduct.decl]/1: the arguments from the function type */
    OwnedArray<bool> set;
    auto given = values.size();
    for (uint32_t i = 0; i < f.parameter_count; i++) {
        if (i >= given)
            values.append(TemplateArgument());
        set.append(i < given);
    }
    matching_declaration = true;
    uint32_t unknowns = deduction_unknowns;
    bool deduced_from_declaration =
        deduce_type(t.type, type, values, set, true);
    matching_declaration = false;
    if (!deduced_from_declaration) {
        /* [temp.deduct.decl]/1: a deduction that follows every rule and
           fails matches no template: an error */
        if (deduction_unknowns == unknowns &&
            !depends_on_template_parameter(type))
            return ill_formed(n,
                              "the declared type deduces no arguments: no "
                              "function template matches",
                              "temp.deduct.decl");
        return not_supported_because(n, "temp.deduct.decl",
                                     "the declared type deduces no arguments");
    }
    size_t refusals_before = unsupported.size();
    r = default_template_arguments(n, ft, values, set);
    if (r != AnalysisResult::WellFormed)
        return not_supported_since(n, "temp.deduct.decl",
                                   "default template arguments fail",
                                   refusals_before);
    uint32_t prior = find_instantiation(f.entity, values.data(), values.size());
    /* a specialization declared_template_matches made to compare types is
       no use of it: this declaration is its first */
    if (prior && instantiations.at_index(prior - 1).probed) {
        instantiations.at_index(prior - 1).probed = false;
        prior = 0;
    }
    /* nor is a friend declaration's template-id: the explicit specialization
       is its first declaration ([temp.expl.spec]/12: with its own inline) */
    if (prior && specialization) {
        const InstantiationRecord &x =
            instantiations[InstantiationRef::from_number(prior)];
        EntityIndex e = x.specialization;
        if (e && !x.explicit_specialization && !x.wanted_by &&
            !x.requested_by && !x.defined && !x.pending &&
            entity_table[e].details().explicitly_instantiated ==
                EntityDetails::InstantiationKind::None)
            prior = 0;
    }
    if (prior) {
        const InstantiationRecord &x =
            instantiations[InstantiationRef::from_number(prior)];
        EntityIndex e = x.specialization;
        if (!e)
            return not_supported_because(
                n, rule, "a prior record without a specialization");
        if (specialization) {
            /* [temp.expl.spec]/7: a specialization used (or explicitly
               instantiated) before is clang's error; one declared by an
               explicit specialization before is declared again */
            if (!x.explicit_specialization &&
                (x.wanted_by || x.requested_by || x.defined || x.pending ||
                 entity_table[e].details().explicitly_instantiated !=
                     EntityDetails::InstantiationKind::None))
                return ill_formed(
                    n,
                    "an explicit specialization shall be declared before the "
                    "first use of the specialization that would cause an "
                    "implicit instantiation",
                    "temp.expl.spec");
            if (entity_table[e].constexpr_ != s.constexpr_ ||
                !(entity_table[e].type == type))
                return ill_formed(
                    n, "an explicit specialization redeclared differently",
                    rule);
            /* ([impl.clang] a later declaration may add inline) */
            entity_table[e].inline_ |= s.inline_ || s.constexpr_;
            entity_table.add_declaration(e, declaration);
            index = prior - 1;
            return AnalysisResult::WellFormed;
        }
        /* [temp.spec]/5: an explicit instantiation that follows a
           declaration of the explicit specialization is allowed, and has
           no effect ([impl.clang] a warning) */
        if (x.explicit_specialization) {
            index = prior - 1;
            return AnalysisResult::WellFormed;
        }
        /* [temp.friend]/1: a friend names the specialization, whatever
           instantiated it */
        if (friend_of) {
            const QualifiedType returns =
                entity_table[e].details().declared_returns;
            if (!(entity_table[e].type == type) &&
                !(returns.unqualified() &&
                  function_returning(entity_table[e].type, returns) == type))
                return ill_formed(n,
                                  "no function template matches the friend's "
                                  "specialization",
                                  "temp.friend");
            index = prior - 1;
            return AnalysisResult::WellFormed;
        }
        /* [temp.explicit]/7, /11: a second definition, or a declaration
           after the definition */
        if (entity_table[e].details().explicitly_instantiated ==
                EntityDetails::InstantiationKind::Definition ||
            (extern_ && x.defined))
            return ill_formed(
                n,
                "an explicit instantiation after a specialization, "
                "definition or use",
                rule);
        if (extern_) {
            instantiations[InstantiationRef::from_number(prior)].pending =
                false;
            entity_table.set(entity_table[e],
                             &EntityDetails::explicitly_instantiated,
                             EntityDetails::InstantiationKind::Declaration);
            entity_table.add_declaration(e, declaration);
            index = prior - 1;
            return AnalysisResult::WellFormed;
        }
    }
    /* [temp.explicit]/13: "if the explicit instantiation declaration
       names ... an entity with internal linkage, the program is
       ill-formed" */
    if (!specialization && extern_ && !friend_of && !member_of &&
        is_namespace(entity_table[f.entity].enclosing) &&
        entity_table[f.entity].linkage_of_name == Entity::Linkage::Internal)
        return ill_formed(
            n,
            "an explicit instantiation declaration of a template with "
            "internal linkage",
            rule);
    /* clang's "explicit instantiation of undefined function template"; a
       member template may be defined further on, which clang accepts (the
       definition waits for the end of the unit, [temp.point]/7: abseil's
       LogMessage) [impl.clang]; a conversion function template's
       definition is not looked for further on: not yet */
    if (!specialization && !extern_ && !f.definition && conversion)
        return ill_formed(
            n, "an explicit instantiation of an undefined function template",
            rule);
    /* (the definition may follow: [impl.clang] the error is the end of the
       unit's) */
    if (!specialization && !extern_ && !f.definition && !member_of)
        undefined_explicit_instantiations.append({.pattern = ft, .node = n});
    EntityIndex e = 0;
    /* (an explicit specialization or an explicit instantiation
       declaration does not instantiate the definition) */
    if (specialization || extern_)
        unevaluated++;
    {
        ScopedValue<bool> hard(explicitly_instantiating, !specialization);
        r = instantiate(n, f.entity, values.data(), values.size(), e);
    }
    if (specialization || extern_)
        unevaluated--;
    if (r == AnalysisResult::IllFormed && !specialization)
        return r;
    if (r != AnalysisResult::WellFormed || !e)
        return not_supported_because(
            n, rule, "the instantiation gave no specialization");
    /* [dcl.spec.auto]/13: a specialization whose return type was deduced
       is declared with the template's placeholder */
    const QualifiedType declared_returns =
        entity_table[e].details().declared_returns;
    /* [temp.explicit]: the exception specification may be left out of the
       declaration (clang), as libstdc++'s extern template of has_facet does;
       one written has to be the specialization's */
    if (!(entity_table[e].type == type) &&
        !(with_non_throwing(entity_table[e].type, false) == type) &&
        !(declared_returns.unqualified() &&
          function_returning(entity_table[e].type, declared_returns) == type))
        return not_supported_because(n, "temp.deduct.decl",
                                     "the specialization has another type");
    /* [temp.explicit]/10: the definition an explicit instantiation
       definition makes is instantiated at the end of the unit
       (instantiate_pending), whose verdict the explicit instantiation
       takes (explicit_instantiation_verdict) */
    if (!specialization && !extern_) {
        explicit_instantiation_record(e, n);
        uint32_t at = entity_table[e].instantiation.index();
        if (!instantiations.at_index(at).defined &&
            !instantiations.at_index(at).pending &&
            !instantiations.at_index(at).defining)
            want_definition(instantiations.at_index(at), at);
    }
    index = entity_table[e].instantiation.index();
    if (specialization) {
        /* [temp.expl.spec]/12: "An explicit specialization of a function
           or variable template is inline only if it is declared with the
           inline specifier or defined as deleted, and independently of
           whether its function or variable template is inline" */
        instantiations.at_index(index).explicit_specialization = true;
        instantiations.at_index(index).defined = true;
        /* ([dcl.constexpr]/1: "A function ... declared with a constexpr
           ... specifier is implicitly an inline function") */
        entity_table[e].inline_ = s.inline_ || s.constexpr_;
        entity_table[e].constexpr_ = s.constexpr_;
        /* [temp.expl.spec]/12: it is a function of its own: the template's
           "= delete" (instantiate) is not its definition; its own
           deleted definition sets the flag again */
        entity_table[e].deleted = false;
        entity_table[e].gnu_flags |= symbol_flags;
        if (symbol_abi_tag)
            entity_table[e].abi_tag = symbol_abi_tag;
        /* its first declaration is this one, not the template's
           (clang's name of it, which a lookup claim gives) */
        entity_table[e].first_declaration = 0;
        entity_table[e].last_declaration = 0;
        entity_table.add_declaration(e, declaration);
        for (DeclaredName &x : declared_names)
            if (x.entity == e) {
                x.declaration = declaration;
                x.outermost = n;
                x.id = m.id;
            }
    }
    return AnalysisResult::WellFormed;
}

/*
 * [temp.explicit]/10: "An explicit instantiation definition that names a
 * class template specialization explicitly instantiates the class
 * template specialization and is an explicit instantiation definition of
 * only those members that have been defined at the point of
 * instantiation."  The class is instantiated as for any use; its member
 * functions are then emitted (explicitly_instantiated), or, for an
 * explicit instantiation declaration (/11), not.
 */
AnalysisResult SemanticAnalysis::class_explicit_instantiation(
    SyntaxRef n, SyntaxRef id, bool extern_, EntityIndex qualifier,
    GnuFlags visibility)
{
    LookupResult x;
    EntityIndex named = 0;
    if (!template_id_name(id, x, named, qualifier))
        return not_supported_because(
            n, "temp.explicit",
            "a class instantiation whose template-id is not resolved");
    TemplateRef ct = class_template_of(named);
    if (!ct) {
        AnalysisResult refused = not_supported(n, "temp.explicit");
        if (SyntaxElement template_name =
                id.simple_template_id().template_name())
            template_name_detail(template_name.token(), x, named);
        return refused;
    }
    /* (a qualified name found the template in the nominated scope) */
    /* [temp.explicit]/4: "If the name declared in the explicit
       instantiation is an unqualified name, the explicit instantiation
       shall appear in the namespace where its template is declared or, if
       that namespace is inline, any namespace from its enclosing namespace
       set"; [impl.clang] before C++11 clang accepts it */
    EntityIndex home = entity_table[function_templates[ct].entity].enclosing;
    if (!qualifier &&
        !declared_in_scope_of(function_templates[ct].entity, current_scope) &&
        is_namespace(current_scope) && is_namespace(home) &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus11)
        return ill_formed(n,
                          "an explicit instantiation of an unqualified name "
                          "shall appear in the namespace of its template",
                          "temp.explicit");
    /* (before C++11 [impl.clang] warns and instantiates) */
    if (!qualifier &&
        tokens.files.behavior.edition >= StandardEdition::Cplusplus11 &&
        !declared_in_scope_of(function_templates[ct].entity, current_scope))
        return not_supported_because(
            n, "temp.explicit",
            "a class template instantiation from another scope");
    EntityIndex t = function_templates[ct].entity;
    /* whether the specialization was named before (/11: a declaration
       after an implicit instantiation is left to clang) */
    size_t uses_before = name_uses.size();
    OwnedArray<TemplateArgument> arguments;
    size_t refusals_before = unsupported.size();
    AnalysisResult r = template_id_arguments(id, ct, arguments);
    name_uses.resize(uses_before);
    /* (a default argument that fails for these arguments makes the
       instantiation ill-formed, [temp.deduct] having no part here) */
    SyntaxElement written = id.simple_template_id().arguments();
    size_t given = 0;
    if (written && written.is(SyntaxKind::TemplateArgumentList))
        given = (written.size() + 1) / 2;
    else if (written)
        given = 1;
    if (r == AnalysisResult::IllFormed &&
        given < function_templates[ct].parameter_count)
        return r;
    if (r != AnalysisResult::WellFormed)
        return not_supported_since(
            n, "temp.explicit",
            "a class instantiation whose template arguments fail",
            refusals_before);
    uint32_t prior = find_instantiation(t, arguments.data(), arguments.size());
    TypeIndex type = 0;
    r = template_type(id, qualifier, qualifier != 0, type);
    /* (the specialization's instantiation was ill-formed: [impl.clang]
       an error reported with a note of this instantiation) */
    if (r == AnalysisResult::IllFormed && unsupported.size() == refusals_before)
        return r;
    if (r != AnalysisResult::WellFormed)
        return not_supported_since(
            n, "temp.explicit",
            "a class instantiation whose template-id forms no type",
            refusals_before);
    const struct Type &ty = type_table[type];
    if (ty.kind != Type::Kind::ClassType)
        return not_supported_because(
            n, "temp.explicit",
            "a class instantiation whose template-id names no class type");
    EntityIndex c = ty.entity;
    /* [temp.explicit]: an explicit instantiation of a class that was
       explicitly specialized, declared only or defined, has no effect
       (clang warns, -Winstantiation-after-specialization) */
    for (size_t k = 0; k < function_templates.size(); k++) {
        const FunctionTemplate &o = function_templates.at_index(k);
        if (o.primary != ct || o.parameter_count ||
            o.pattern_count != arguments.size())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < o.pattern_count && same; i++)
            same = template_arguments[o.first_pattern + i] == arguments[i];
        if (!same)
            continue;
        /* a second one: a duplicate or an extern one after it is an error
           ([temp.spec]/5): not judged */
        for (uint32_t done : specializations_instantiated)
            if (done == k + 1)
                return not_supported_because(
                    n, "temp.explicit",
                    "a repeated instantiation of an explicit specialization");
        specializations_instantiated.append(static_cast<uint32_t>(k + 1));
        return AnalysisResult::WellFormed;
    }
    return explicitly_instantiate_class(n, c, extern_, prior, visibility);
}

/* [temp.explicit]/10: an explicit instantiation definition of class c
   defines its static data members too; emitted whether used or not
   (lowering walks `declared`, those that are defined) */
void SemanticAnalysis::explicitly_instantiated_data_members(SyntaxRef n,
                                                            EntityIndex c)
{
    for (EntityIndex e{1u}; e.index() < entity_table.size(); e++) {
        if (entity_table[e].enclosing != c ||
            entity_table[e].kind != Entity::Kind::Variable ||
            entity_table[e].nonstatic_member || !entity_table[e].name)
            continue;
        /* [ext:gnu_attributes] exclude_from_explicit_instantiation: a member
           an explicit instantiation of its class leaves implicit */
        if (entity_table[e].gnu_flags.has(
                GnuFlag::ExcludeFromExplicitInstantiation))
            continue;
        mark_explicit_instantiation(e, false);
        DeclaredName x;
        x.declaration = n;
        x.outermost = n;
        x.entity = e;
        x.kind = Entity::Kind::Variable;
        x.type = entity_table[e].type;
        x.claimable = false;
        declared_names.append(x);
    }
}

/*
 * [temp.explicit]/10: the class c that an explicit instantiation names is
 * explicitly instantiated: a class template's specialization (prior: it
 * was instantiated before, /11), or a member class of one ([temp.explicit]
 * /3: class-key A<int>::B, defined with the specialization, [temp.inst]/1),
 * its members defined ([temp.explicit]/10) or, for an explicit
 * instantiation declaration, not.
 */
AnalysisResult
SemanticAnalysis::explicitly_instantiate_class(SyntaxRef n, EntityIndex c,
                                               bool extern_, uint32_t prior,
                                               GnuFlags visibility)
{
    if (!c || entity_table[c].kind != Entity::Kind::ClassType)
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation of something that is not a class");
    EntityIndex outer = entity_table[c].enclosing;
    bool member_class = !entity_table[c].instantiation;
    if (member_class) {
        /* (a member class of a class template's specialization) */
        /* [temp.explicit]/3: "If the explicit instantiation is for a
           class or member class, the elaborated-type-specifier in the
           declaration shall include a simple-template-id; otherwise, the
           declaration shall be a ... member of a class template
           specialization": a class of a namespace, of a plain class or of
           an explicit specialization is no templated class (clang:
           "explicit instantiation of non-templated type") */
        bool templated_outer =
            outer && entity_table[outer].kind == Entity::Kind::ClassType &&
            entity_table[outer].instantiation &&
            !is_explicit_specialization(outer);
        /* (each enclosing class plain or an explicit specialization) */
        bool plain_outer = true;
        for (EntityIndex k = outer;
             k && entity_table[k].kind == Entity::Kind::ClassType;
             k = entity_table[k].enclosing)
            if (entity_table[k].instantiation && !is_explicit_specialization(k))
                plain_outer = false;
        if (outer && !is_namespace(outer) &&
            entity_table[outer].kind != Entity::Kind::ClassType)
            plain_outer = false;
        if (!templated_outer && plain_outer)
            return ill_formed(n,
                              "an explicit instantiation of a class shall "
                              "name a template's specialization or a member "
                              "class of one",
                              "temp.explicit");
        if (!templated_outer)
            return not_supported_because(n, "temp.explicit",
                                         "a member class instantiation not "
                                         "within a class specialization");
        /* [temp.explicit]/2: in a namespace enclosing the template's
           (C++11; [impl.clang] before it a warning) */
        EntityIndex home = outer;
        while (home && !is_namespace(home))
            home = entity_table[home].enclosing;
        bool enclosing = is_namespace(current_scope) &&
                         namespace_encloses(current_scope, home);
        if (!enclosing && is_namespace(current_scope) &&
            tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            return ill_formed(n,
                              "an explicit instantiation shall appear in an "
                              "enclosing namespace of its template",
                              "temp.explicit");
        if (!enclosing && !is_namespace(current_scope))
            return not_supported_because(n, "temp.explicit",
                                         "a member class instantiation outside "
                                         "the enclosing namespaces");
        require_complete(outer);
        /* [temp.explicit]/11, [temp.spec]/5: an explicit instantiation
           definition of the enclosing specialization instantiated this
           member class already: another definition is a second one
           (clang's "duplicate explicit instantiation"), and an explicit
           instantiation declaration may not follow it ([temp.explicit]/12,
           CWG470) */
        if (entity_table[outer].defined &&
            entity_table[outer].details().explicitly_instantiated ==
                EntityDetails::InstantiationKind::Definition) {
            if (extern_)
                return ill_formed(n,
                                  "an explicit instantiation declaration "
                                  "shall not follow an explicit instantiation "
                                  "definition of the entity",
                                  "temp.explicit");
            return ill_formed(n,
                              "an explicit instantiation definition shall "
                              "appear at most once for a given template and "
                              "template arguments",
                              "temp.spec");
        }
        if (!entity_table[outer].defined || entity_table[outer].union_ ||
            entity_table[outer].details().explicitly_instantiated !=
                EntityDetails::InstantiationKind::None)
            return not_supported_because(n, "temp.explicit",
                                         "an instantiation of a member class "
                                         "of an unsuitable specialization");
    }
    /* [temp.explicit]/10: an explicit instantiation defines the class */
    require_complete(c);
    const Entity &k = entity_table[c];
    /* a definition that failed when the explicit instantiation completed
       it ([temp.inst]/2: a lazy one is defined here first) */
    if (k.instantiation && !member_class) {
        const InstantiationRecord &done = instantiations[k.instantiation];
        /* (an ill-formed one was reported where the instantiation
           failed) */
        if (done.has_failure && !done.class_ill_formed)
            return not_supported_caused_by(
                n, "temp.explicit",
                "an explicit instantiation of a class whose definition failed",
                done.failure);
    }
    /* [temp.spec]/5: after the explicit specialization's declaration, no
       effect */
    if (!k.defined && member_class &&
        k.details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::Specialization)
        return AnalysisResult::WellFormed;
    /* ([impl.clang] reported once per specialization) */
    if (!k.defined) {
        for (EntityIndex reported : undefined_class_instantiations)
            if (reported == c && !extern_)
                return AnalysisResult::WellFormed;
        undefined_class_instantiations.append(c);
    }
    if (!k.defined)
        return ill_formed(n, "an explicit instantiation of an undefined class",
                          "temp.explicit");
    if (k.union_)
        return not_supported_because(n, "temp.explicit",
                                     "an explicit instantiation of a union");
    if (!member_class) {
        EntityIndex t = instantiations[k.instantiation].template_entity;
        const InstantiationRecord record = instantiations[k.instantiation];
        /* [temp.expl.spec]: an explicit specialization's class is no
           instantiation */
        if (record.pattern &&
            !function_templates[TemplateRef::from_number(record.pattern)]
                 .parameter_count)
            return not_supported_because(
                n, "temp.explicit",
                "an explicit instantiation of an explicitly specialized class");
        /* /10's members defined outside the class: one that failed is not
           known to be well-formed for this class */
        for (const TemplateMemberDefinition &m : template_member_definitions) {
            if (m.template_entity != t)
                continue;
            for (const AnalysedDeclaration &a : declarations)
                if (a.node == m.declaration &&
                    a.result != AnalysisResult::WellFormed) {
                    const char *what =
                        "a class instantiation with a member definition that "
                        "failed";
                    if (a.has_unsupported)
                        return not_supported_caused_by(
                            n, "temp.explicit", what,
                            unsupported[a.first_unsupported]);
                    return not_supported_because(n, "temp.explicit", what);
                }
        }
    }
    EntityDetails::InstantiationKind was =
        entity_table[c].details().explicitly_instantiated;
    /* [ext:microsoft_declspec] in Microsoft mode clang ignores the
       duplicate */
    if (was == EntityDetails::InstantiationKind::Definition && !extern_ &&
        tokens.files.behavior.microsoft_compatibility)
        return AnalysisResult::WellFormed;
    if (was == EntityDetails::InstantiationKind::Definition)
        return ill_formed(
            n, "a repeated explicit instantiation definition of a class",
            "temp.explicit");
    mark_explicit_instantiation(c, extern_);
    apply_instantiation_visibility(c, visibility);
    if (!extern_) {
        explicit_instantiation_record(c, n);
        explicitly_instantiated_data_members(n, c);
    }
    return AnalysisResult::WellFormed;
}

/*
 * [temp.explicit]/3: "If the explicit instantiation is for a function or
 * member function, the unqualified-id in the declarator shall be either a
 * template-id or, where all template arguments can be deduced, a
 * template-name or operator-function-id": here a member function of a
 * class template's specialization, S<A>::f(...), defined.
 */
AnalysisResult SemanticAnalysis::member_explicit_instantiation(
    SyntaxRef n, SyntaxRef declaration, uint32_t lead, bool extern_,
    bool &of_template)
{
    of_template = false;
    SyntaxTail tail(declaration, lead);
    size_t refusals_before = unsupported.size();
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    EntityIndex outer = current_scope;
    Qualifiers saved_cv = function_cv;
    RefQualifier saved_ref = function_ref;
    OwnedArray<ParameterMeaning> saved_parameters =
        static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
    Specified s;
    DeclaratorMeaning m;
    QualifiedType type;
    /* (a constructor's or destructor's has none: its type is void's) */
    bool has_specifiers = tail[0].is(SyntaxKind::DeclSpecifierSeq);
    AnalysisResult r = AnalysisResult::WellFormed;
    if (has_specifiers)
        r = decl_specifier_seq(tail[0], s, false);
    Qualifiers cv = cv_none;
    RefQualifier ref = RefQualifier::None;
    if (r == AnalysisResult::WellFormed) {
        type = s.type;
        if (!has_specifiers)
            type = QualifiedType::make(
                type_table.fundamental(FundamentalType::Void), cv_none);
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        function_parameters.clear();
        /* (a member template's template-id) */
        ScopedValue<bool> with_arguments(declarator_template_id, true);
        r = declarator(declaration, tail[has_specifiers], type, m);
        cv = function_cv;
        ref = function_ref;
        if (r == AnalysisResult::WellFormed)
            r = misplaced_function_qualifiers(
                declaration, type,
                entity_table[current_scope].kind == Entity::Kind::ClassType);
    }
    bool defaults = false;
    for (const ParameterMeaning &p : function_parameters)
        if (p.default_argument)
            defaults = true;
    current_scope = outer;
    function_cv = saved_cv;
    function_ref = saved_ref;
    function_parameters =
        static_cast<OwnedArray<ParameterMeaning> &&>(saved_parameters);
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    if (r != AnalysisResult::WellFormed)
        return not_supported_since(
            n, "temp.explicit", "a member instantiation whose declarator fails",
            refusals_before);
    if (m.has_id && (m.qualified_namespace || m.template_id)) {
        of_template = true;
        return AnalysisResult::WellFormed;
    }
    /* [temp.explicit]/3: an explicit instantiation of a member function
       of a class template "shall not use the inline, constexpr, or
       consteval specifiers" (before C++11 [impl.clang] accepts and ignores
       inline: CWG 551 is applied from C++11) */
    if (m.has_id && m.qualifier && (s.inline_ || s.constexpr_) &&
        type_table[type.unqualified()].kind == Type::Kind::Function) {
        if (s.inline_ && !s.constexpr_ &&
            !tokens.files.behavior.has(LanguageFeature::RvalueReferences))
            s.inline_ = false;
        else
            return ill_formed(n,
                              "an explicit instantiation shall not use the "
                              "inline, constexpr, or consteval specifiers",
                              "temp.explicit");
    }
    if (!m.has_id || !m.qualifier || m.literal_operator || defaults ||
        s.typedef_ || s.static_ || s.extern_ || s.inline_ || s.constexpr_ ||
        ((s.gnu_flags | m.gnu_flags).without(GnuFlag::DefaultVisibility)) ||
        s.aligned || m.aligned || s.section || m.section || m.asm_label)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation with unhandled specifiers or declarator");
    /* a static data member (const B<char>::size_type B<char>::npos) */
    bool variable = type_table[type.unqualified()].kind != Type::Kind::Function;
    if (variable && !has_specifiers)
        return not_supported_because(
            n, "temp.explicit",
            "a non-function member instantiation without specifiers");
    /* [ext:gnu_attributes] [impl.clang]: visibility("default") on an
       explicit instantiation of a member (libc++'s extern template
       _LIBCPP_EXPORTED_FROM_ABI) is the member's, over its class's */
    GnuAttributeSet written_lead;
    uint32_t unread = lead;
    for (SyntaxElement attribute : declaration.elements()) {
        if (!unread--)
            break;
        VTRY(a, gnu_attribute_specifier(attribute, written_lead));
    }
    GnuFlags member_visibility =
        (s.gnu_flags | m.gnu_flags | written_lead.flags) & gnu_visibility_flags;
    const Entity c = entity_table[m.qualifier];
    /* [temp.deduct.decl]: no member function of the declared type, but
       member templates of the name: one of their specializations */
    if (!variable && c.kind == Entity::Kind::ClassType) {
        EntityIndex member = explicit_instantiation_target(
            c, m, type, cv, ref, has_specifiers, false);
        EntityIndex held = 0;
        /* (no decl-specifier-seq: a constructor's, or a conversion
           function's, [class.conv.fct]/1, found by its name) */
        if (!has_specifiers && !m.destructor && !m.conversion_function) {
            held = c.details().constructor_templates;
        } else if (!m.destructor) {
            held = entity_table.find(m.qualifier, tokens.identifier(m.id));
            if (held)
                held = member_templates_of(held);
        }
        if (held &&
            (!member || entity_table[member].enclosing != m.qualifier)) {
            of_template = true;
            return AnalysisResult::WellFormed;
        }
    }
    /* [temp.explicit]: "shall appear in an enclosing namespace of its
       template" (a qualified name's) */
    bool enclosed = false;
    for (EntityIndex in = c.enclosing;; in = entity_table[in].enclosing) {
        enclosed = enclosed || in == current_scope;
        if (!in)
            break;
    }
    if (c.kind != Entity::Kind::ClassType || !c.instantiation ||
        entity_table[c.enclosing].kind == Entity::Kind::ClassType || !enclosed)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation not of a specialization in an enclosed "
            "namespace");
    const InstantiationRecord record = instantiations[c.instantiation];
    if (record.pattern &&
        !function_templates[TemplateRef::from_number(record.pattern)]
             .parameter_count)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation of an explicitly specialized class");
    /* the member: one function of the name, of the declared type (the
       definition outside its class, if waiting, made now for a definition:
       [temp.explicit]/10) */
    EntityIndex f = explicit_instantiation_target(c, m, type, cv, ref,
                                                  has_specifiers, variable);
    /* [temp.explicit]/4: the name of a member function of the
       instantiated class whose functions of the name, none a template, are
       all of other types designates none (clang: "does not refer to a
       function template, variable, or static data member") */
    if (!f && !variable && c.defined && has_specifiers && !m.destructor &&
        !m.conversion_function && !m.operator_function && m.id) {
        OwnedArray<EntityIndex> functions;
        if (EntityIndex named =
                entity_table.find(m.qualifier, tokens.identifier(m.id)))
            overload_set(named, functions);
        bool plain = !functions.empty();
        for (EntityIndex g : functions)
            if (entity_table[g].kind != Entity::Kind::Function ||
                entity_table[g].enclosing != m.qualifier)
                plain = false;
        if (plain)
            return ill_formed(n,
                              "an explicit instantiation of a member function "
                              "shall name a member of the class",
                              "temp.explicit");
    }
    if (!f || entity_table[f].enclosing != m.qualifier)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation that matches no member");
    if (!extern_) {
        if (!variable)
            entity_table[f].member_definition_needed = true;
        uint32_t operator_id = 0;
        if (m.operator_function)
            operator_id = operator_name(m.implemented);
        define_waiting_members(m.qualifier, m.id, true, operator_id);
    }
    if (variable) {
        /* an explicit instantiation declaration: the member is defined
           where the definition is instantiated, which a use asks for */
        if (extern_) {
            if (entity_table[f].details().explicitly_instantiated ==
                EntityDetails::InstantiationKind::Definition)
                return not_supported_because(
                    n, "temp.explicit",
                    "a member instantiation declaration after the definition");
            mark_explicit_instantiation(f, true);
            apply_instantiation_visibility(f, member_visibility);
            return AnalysisResult::WellFormed;
        }
        /* [temp.explicit]/10: an explicit instantiation definition of the
           static data member, defined by the template ([temp.inst]/3),
           else clang's "explicit instantiation of undefined static data
           member"; emitted whether used or not (lowering walks
           `declared`) */
        /* (explicitly specialized: no effect, [temp.explicit]/7; none
           written yet: the end of the unit judges it) */
        EntityIndex pattern = sole_member_pattern(f, m.qualifier, m.id);
        if (explicitly_instantiated(f) ==
            EntityDetails::InstantiationKind::Specialization)
            return AnalysisResult::WellFormed;
        if (!entity_table[f].defined && pattern &&
            !member_definition_written(m.id, pattern))
            undefined_explicit_members.append({.node = n,
                                               .name = m.id,
                                               .pattern = pattern,
                                               .variable = true});
        else if (!entity_table[f].defined)
            return not_supported_because(n, "temp.explicit",
                                         "a static data member the template "
                                         "does not define");
        mark_explicit_instantiation(f, false);
        apply_instantiation_visibility(f, member_visibility);
        DeclaredName x;
        x.declaration = declaration;
        x.outermost = n;
        x.entity = f;
        x.kind = Entity::Kind::Variable;
        x.type = entity_table[f].type;
        x.claimable = false;
        declared_names.append(x);
        return AnalysisResult::WellFormed;
    }
    /* clang's "explicit instantiation of undefined function" (a
       declaration of one is allowed: its definition is another
       translation unit's) */
    /* (one explicitly specialized: the instantiation has no effect,
       [temp.explicit]/7; none written yet: the end of the unit judges
       it) */
    if (!extern_ && !entity_table[f].defined &&
        explicitly_instantiated(f) !=
            EntityDetails::InstantiationKind::Specialization) {
        EntityIndex pattern = sole_member_pattern(f, m.qualifier, m.id);
        if (pattern && !member_definition_written(m.id, pattern))
            undefined_explicit_members.append(
                {.node = n, .name = m.id, .pattern = pattern});
        else
            return not_supported_because(
                n, "temp.explicit",
                "an explicit instantiation of an undefined member");
    }
    /* (a declaration: whether a use before it was emitted is left to
       clang) */
    EntityDetails::InstantiationKind was = explicitly_instantiated(f);
    if (was == EntityDetails::InstantiationKind::Definition)
        return not_supported_because(
            n, "temp.explicit",
            "a repeated explicit instantiation definition of a member");
    mark_explicit_instantiation(f, extern_);
    apply_instantiation_visibility(f, member_visibility);
    return AnalysisResult::WellFormed;
}

/* [temp.explicit]/7: "the definition of ... a member function or static
   data member of a class template shall be present", before the explicit
   instantiation definition as clang has it ("explicit instantiation of
   undefined member"), anywhere in the unit ([impl.clang] the error is
   the end of the unit's): whether a member definition of class template
   pattern outside its class so far is of a member named as the token name
   is */
bool SemanticAnalysis::member_definition_written(TokenIndex name,
                                                 EntityIndex pattern)
{
    if (!name || tokens[name].kind != TokenKind::Identifier)
        return true;
    return std::any_of(
        template_member_definitions.begin(), template_member_definitions.end(),
        [&](const TemplateMemberDefinition &o) {
            if (o.template_entity != pattern)
                return false;
            TokenIndex written = member_definition_name(o);
            return !written || tokens[written].kind != TokenKind::Identifier ||
                   tokens.identifier(written) == tokens.identifier(name);
        });
}

/* the class template whose specialization c declares f, f the only
   member named name (no overload, whose choice the definition might
   make); 0 otherwise */
EntityIndex SemanticAnalysis::sole_member_pattern(EntityIndex f, EntityIndex c,
                                                  TokenIndex name)
{
    EntityIndex found = entity_table.find(c, tokens.identifier(name));
    if (found != f || entity_table[f].details().next_overload)
        return {};
    return specialized_template(c);
}

/* an explicit instantiation's own visibility attribute decides the
   entity's symbol; a later one without leaves it */
void SemanticAnalysis::apply_instantiation_visibility(EntityIndex e,
                                                      GnuFlags visibility)
{
    if (!visibility)
        return;
    entity_table[e].gnu_flags -= gnu_visibility_flags;
    entity_table[e].gnu_flags |= visibility;
}

void SemanticAnalysis::mark_explicit_instantiation(EntityIndex e, bool extern_)
{
    /* [temp.explicit]/10: a member explicitly specialized before is not
       explicitly instantiated; its definition is the specialization's */
    if (entity_table[e].details().explicitly_instantiated ==
        EntityDetails::InstantiationKind::Specialization)
        return;
    if (extern_)
        entity_table.set(entity_table[e],
                         &EntityDetails::explicitly_instantiated,
                         EntityDetails::InstantiationKind::Declaration);
    else
        entity_table.set(entity_table[e],
                         &EntityDetails::explicitly_instantiated,
                         EntityDetails::InstantiationKind::Definition);
}

EntityIndex
SemanticAnalysis::overload_of_type(EntityIndex first, QualifiedType type,
                                   Qualifiers cv, RefQualifier ref,
                                   bool ignore_exception_specification) const
{
    const struct Type &wanted = type_table[type.unqualified()];
    for (EntityIndex o = first;
         o && entity_table[o].kind == Entity::Kind::Function;
         o = entity_table[o].details().next_overload) {
        if (!entity_table[o].has_qualifiers(cv, ref))
            continue;
        if (entity_table[o].type == type)
            return o;
        /* [temp.explicit]: clang matches an explicit instantiation's type
           to the member's without the exception specification, which
           libc++'s extern templates leave out of noexcept members */
        const struct Type &have =
            type_table[entity_table[o].type.unqualified()];
        if (ignore_exception_specification &&
            have.kind == Type::Kind::Function &&
            wanted.kind == Type::Kind::Function &&
            have.operand == wanted.operand &&
            same_parameters(type_table, entity_table[o].type.unqualified(),
                            type.unqualified()))
            return o;
    }
    return 0;
}

/*
 * [temp.expl.spec]/1.3, [over.match.best]/2.7: of the members from first
 * on of type and cv whose constraints the specialization satisfies, the
 * one an explicit specialization names is the most constrained (as
 * clang); match (overload_of_type's) when none is satisfied
 */
EntityIndex SemanticAnalysis::most_constrained_of_type(EntityIndex first,
                                                       EntityIndex match,
                                                       QualifiedType type,
                                                       Qualifiers cv,
                                                       RefQualifier ref)
{
    EntityIndex best{};
    for (EntityIndex o = first;
         o && entity_table[o].kind == Entity::Kind::Function;
         o = entity_table[o].details().next_overload) {
        if (!entity_table[o].has_qualifiers(cv, ref) ||
            entity_table[o].type != type ||
            entity_table[o].constraint_unsatisfied)
            continue;
        if (!best)
            best = o;
        else if (entity_table[o].trailing_requires &&
                 (!entity_table[best].trailing_requires ||
                  member_constraint_order(o, best) > 0))
            best = o;
    }
    if (!best)
        return match;
    return best;
}

/* whether the first declaration of the static data member v, named
   name, declares it an array of unknown bound: name [ ] */
bool SemanticAnalysis::declared_unknown_bound(EntityIndex v,
                                              TokenIndex name) const
{
    uint32_t d = entity_table[v].first_declaration;
    if (!d)
        return false;
    SyntaxRef node = entity_table.declaration(d).node;
    if (!node)
        return false;
    uint32_t spelled = tokens.identifier(name);
    TokenIndex end = tree[node.index()].end_token;
    for (TokenIndex t = node.first_token(); t + 2 < end; t++)
        if (tokens[t].kind == TokenKind::Identifier &&
            tokens.identifier(t) == spelled &&
            tokens[t + 1].kind == TokenKind::OperatorOrPunctuator &&
            tokens[t + 1].op_or_punc == PreprocessingOpOrPunc::LeftBracket &&
            tokens[t + 2].kind == TokenKind::OperatorOrPunctuator &&
            tokens[t + 2].op_or_punc == PreprocessingOpOrPunc::RightBracket)
            return true;
    return false;
}

EntityIndex SemanticAnalysis::explicit_instantiation_target(
    const Entity &c, const DeclaratorMeaning &m, QualifiedType type,
    Qualifiers cv, RefQualifier ref, bool has_specifiers, bool variable)
{
    EntityIndex f = 0;
    if (m.destructor)
        return c.details().destructor;
    if (!has_specifiers && !m.conversion_function) {
        /* a constructor */
        for (EntityIndex k : constructors_of(c))
            if (entity_table[k].type == type &&
                entity_table[k].has_qualifiers(cv, ref))
                f = k;
        return f;
    }
    uint32_t name = tokens.identifier(m.id);
    if (m.operator_function)
        name = operator_name(m.implemented);
    f = entity_table.find(m.qualifier, name);
    if (variable) {
        if (f && entity_table[f].kind == Entity::Kind::Variable &&
            entity_table[f].type == type)
            return f;
        return 0;
    }
    f = overload_of_type(f, type, cv, ref, true);
    if (f && entity_table[f].special != Entity::SpecialMember::None)
        return 0;
    return f;
}

EntityDetails::InstantiationKind
SemanticAnalysis::explicitly_instantiated(EntityIndex f) const
{
    const Entity &x = entity_table[f];
    /* [ext:gnu_attributes] exclude_from_explicit_instantiation: a member
       an explicit instantiation of its class leaves implicit */
    if ((x.kind == Entity::Kind::Variable ||
         x.kind == Entity::Kind::Function) &&
        x.gnu_flags.has(GnuFlag::ExcludeFromExplicitInstantiation))
        /* (its own explicit instantiation counts, its class's does not) */
        return x.details().explicitly_instantiated;
    if (x.kind == Entity::Kind::Variable) {
        if (x.details().explicitly_instantiated !=
                EntityDetails::InstantiationKind::None ||
            !x.enclosing ||
            entity_table[x.enclosing].kind != Entity::Kind::ClassType ||
            (x.inline_ && !x.inline_for_linkage) || x.instantiation)
            return x.details().explicitly_instantiated;
        /* [temp.explicit]/10: an explicit instantiation declaration of a
           class names its static data members as well (an inline one is
           still instantiated, /12): another unit defines them (libstdc++'s
           extern template class numpunct<char>, whose id the library
           defines) */
        if (class_explicitly_instantiated(x) ==
            EntityDetails::InstantiationKind::Declaration)
            return EntityDetails::InstantiationKind::Declaration;
        return EntityDetails::InstantiationKind::None;
    }
    if (x.kind != Entity::Kind::Function)
        return EntityDetails::InstantiationKind::None;
    if (x.details().explicitly_instantiated !=
        EntityDetails::InstantiationKind::None)
        return x.details().explicitly_instantiated;
    EntityDetails::InstantiationKind of_class =
        class_explicitly_instantiated(x);
    /* /12: an inline function is still implicitly instantiated */
    if (of_class == EntityDetails::InstantiationKind::Declaration &&
        x.inline_ && tokens.files.behavior.inline_under_explicit_declaration)
        return EntityDetails::InstantiationKind::None;
    return of_class;
}

EntityDetails::InstantiationKind
SemanticAnalysis::class_explicitly_instantiated(const Entity &x) const
{
    /* /10: a class's member functions, the special members it declares
       among them (an implicitly-declared one is defined where used,
       [class.default.ctor]/4) */
    if (x.implicit)
        return EntityDetails::InstantiationKind::None;
    /* /10: a member template is not instantiated with its class, so its
       specializations are implicit ones */
    if (x.instantiation)
        return EntityDetails::InstantiationKind::None;
    for (EntityIndex c = x.enclosing;
         c && entity_table[c].kind == Entity::Kind::ClassType;
         c = entity_table[c].enclosing) {
        /* /10 names the members instantiated from the template: an
           explicitly specialized member class (LLVM's
           InnerAnalysisManagerProxy<...>::Result) is not one, its inline
           members are emitted where they are used */
        if (entity_table[c].details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::Specialization)
            return EntityDetails::InstantiationKind::None;
        if (entity_table[c].details().explicitly_instantiated !=
            EntityDetails::InstantiationKind::None)
            return entity_table[c].details().explicitly_instantiated;
        /* /10: nor a member class template, so a member of its
           specialization (R<G>::Add<V>'s constructor under extern
           template struct R<G>) is implicitly instantiated */
        if (entity_table[c].instantiation)
            return EntityDetails::InstantiationKind::None;
    }
    return EntityDetails::InstantiationKind::None;
}

} // namespace cplusplus
