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

namespace cplusplus
{

/*
 * [temp.expl.spec]/16: each template<> specializes an enclosing template or
 * the member template itself, so a member class's declaration
 * (template<> ... class-key A<T>::B ;) has no more of them than its name has
 * simple-template-ids
 */
bool semantic_analysis::extraneous_template_headers(SyntaxElement n) const
{
    unsigned headers = 1;
    while (n.size() == 4 && n[3].is(syntax_kind::explicit_specialization)) {
        headers++;
        n = n[3];
    }
    if (headers < 2 || n.size() != 4 ||
        !n[3].is(syntax_kind::simple_declaration) || !n[3].size())
        return false;
    SyntaxElement specifier = n[3][0];
    if (specifier.is(syntax_kind::decl_specifier_seq))
        specifier = specifier[0];
    if (!specifier.is(syntax_kind::elaborated_type_specifier) ||
        specifier.size() != 3 ||
        !specifier[1].is(syntax_kind::nested_name_specifier))
        return false;
    unsigned ids = 0;
    if (specifier[2].is(syntax_kind::simple_template_id))
        ids++;
    for (uint32_t i = 0; i < specifier[1].size(); i++)
        if (specifier[1][i].is(syntax_kind::simple_template_id))
            ids++;
    return headers > ids;
}

/* [temp.expl.spec]/1: "An explicit specialization of any of the following
   ... can be declared by a declaration introduced by template<>" */
analysis_result
semantic_analysis::explicit_specialization(ExplicitSpecialization n)
{
    flag_set exempt(explicit_declaration_names, true);
    if (!nested_explicit_specialization && extraneous_template_headers(n))
        return ill_formed(n,
                          "extraneous 'template<>' in the declaration of a "
                          "member class",
                          "temp.expl.spec");
    /* template < > declaration: a class's definition, its class-head
       a simple-template-id */
    if (n.size() == 4 && n[3].is(syntax_kind::simple_declaration)) {
        SyntaxRef only = sole_decl_specifier(n[3]);
        if (only && only.is(syntax_kind::class_specifier)) {
            owned_array<SyntaxRef> none;
            return class_specialization_definition(n, only, none);
        }
        /* [temp.expl.spec]/1.7: a member enumeration of a class template,
           template<> enum A<int>::E : int {...}; */
        if (only && only.is(syntax_kind::enum_specifier)) {
            analysis_result er = analysis_result::well_formed;
            if (member_enumeration_specialization(n, only, er))
                return er;
        }
        /* template<> class-key simple-template-id ; declared only */
        auto d = n[3];
        if (only && only.is(syntax_kind::elaborated_type_specifier) &&
            d.size() == 2 && only[0].is_token() &&
            ((only.size() == 2 &&
              only[1].is(syntax_kind::simple_template_id)) ||
             (only.size() == 3 &&
              only[1].is(syntax_kind::nested_name_specifier) &&
              (only[2].is(syntax_kind::simple_template_id) ||
               only[2].is_identifier()))) &&
            d[1].is(preprocessing_op_or_punc::SEMICOLON) &&
            !leading_gnu_attributes(d)) {
            standard_keyword key = only[0].keyword();
            if (key == standard_keyword::struct_ ||
                key == standard_keyword::class_) {
                owned_array<SyntaxRef> none;
                return class_specialization_definition(n, only, none);
            }
        }
    }
    /* [temp.expl.spec]/1.7: a member enumeration declared, template<> enum
       class A<int>::E; */
    if (n.size() == 4 && n[3].is(syntax_kind::opaque_enum_declaration)) {
        analysis_result er = analysis_result::well_formed;
        if (member_enumeration_specialization(n, n[3].index(), er))
            return er;
    }
    /* ... or a function template's specialization, declared or defined */
    if (n.size() != 4 || n[3].is_token())
        return not_supported_because(
            n, "temp.expl.spec",
            "an explicit specialization with no declaration of a handled form");
    auto inner = n[3];
    /* [temp.expl.spec]/16: template <> template <> ... (explicit
       specialization of a member function template of an explicitly or
       implicitly specialized class template) */
    if (inner.is(syntax_kind::explicit_specialization)) {
        flag_set nested(nested_explicit_specialization, true);
        return explicit_specialization(inner.explicit_specialization());
    }
    /* [temp.expl.spec]/16: template <> template <class T> R H<char>::h(T) */
    if (inner.is(syntax_kind::template_declaration) && inner.size() == 2 &&
        inner[1].is(syntax_kind::function_definition,
                    syntax_kind::simple_declaration)) {
        SyntaxRef def = inner[1];
        /* [temp.expl.spec]/16: template<> template<class X> class
           A<int>::B { ... }; a member class template of an implicit
           instantiation, defined for it alone */
        if (def.is(syntax_kind::simple_declaration)) {
            SyntaxRef only = sole_decl_specifier(def);
            token_index class_name = 0;
            SyntaxRef id = 0;
            if (only && only.is(syntax_kind::class_specifier))
                id = out_of_class_class_member(only, class_name, true);
            if (id) {
                SyntaxRef head = only.class_specifier().class_head()[1][0];
                VTRY_VALUE(ns, nested_name_specifier(head.index()));
                if (is_class_entity(ns.entity) &&
                    entity_table[ns.entity].instantiation &&
                    !explicitly_specialized_class(ns.entity))
                    return define_member_class_template_of(ns.entity, n, inner,
                                                           def, false, true);
            }
            if (only && only.is(syntax_kind::class_specifier))
                return not_supported_because(
                    n, "temp.expl.spec",
                    "a member class specialization of this class or form");
            /* [temp.expl.spec]/16: a member variable template of an
               implicit instantiation (template<> template<int> constexpr
               int A<int>::u = 3;) */
            if (out_of_class_variable_member(def)) {
                analysis_result vr = variable_template_definition(inner, def);
                if (vr == analysis_result::well_formed)
                    return vr;
                return not_supported_because(
                    n, "temp.expl.spec",
                    "a member variable template specialization that fails to "
                    "analyse");
            }
        }
        uint32_t lead_attr = leading_gnu_attributes(def);
        SyntaxTail tail(def, lead_attr);
        if (tail.size() >= 2 && !tail[1].is_token()) {
            DeclaratorParts d(tail[1]);
            if (d.noptr && d.qualifier()) {
                VTRY_VALUE(ns, nested_name_specifier(d.qualifier().index()));
                if (is_class_entity(ns.entity))
                    return define_member_template_of(ns.entity, n, inner, def,
                                                     false, true);
            }
        }
        return not_supported_because(
            n, "temp.expl.spec",
            "a nested template specialization of an unhandled member");
    }
    entity_index qualifier = 0;
    if (SyntaxRef id = variable_specialization_id(inner)) {
        /* (a specialization declared without an initializer: clang gives
           an internal template's none of its own, and a nested template<>
           is an error: not yet) [impl.clang] */
        if (inner[1].is(syntax_kind::simple_template_id)) {
            lookup_result x;
            entity_index named = 0;
            template_id_name(id, x, named);
            const function_template &primary =
                function_templates[variable_template_of(named)];
            bool internal = false;
            if (primary.declarator &&
                primary.declarator[0].is(syntax_kind::decl_specifier_seq))
                for (auto sp : primary.declarator[0].elements())
                    if (sp.is(standard_keyword::static_))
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
    if (!inner.is(syntax_kind::function_definition,
                  syntax_kind::simple_declaration,
                  syntax_kind::member_declaration))
        return not_supported_because(n, "temp.expl.spec",
                                     syntax_kind_name(inner.kind()));
    /* [ext:gnu_attributes] before the declaration (e.g. SK_API /
       visibility("default")) */
    uint32_t lead = leading_gnu_attributes(inner);
    for (uint32_t i = 0; i < lead; i++) {
        bool without;
        if (inner[i].is(syntax_kind::gnu_attribute_specifier)) {
            without = gnu_attributes_without_effect(inner[i]);
            if (!without) {
                /* [ext:gnu_attributes] inlining hints (partition_alloc's
                   PA_ALWAYS_INLINE): a member's below, otherwise unused */
                gnu_attributes hints;
                VTRY(a, gnu_attribute_specifier(inner[i], hints));
                without = hints.flags &&
                          !(hints.flags.without(GnuFlag::noinline |
                                                GnuFlag::always_inline));
            }
        } else
            without = attributes_without_effect(inner[i]);
        if (!without)
            return not_supported_because(n, "temp.expl.spec",
                                         "an explicit specialization with an "
                                         "attribute that has an effect");
    }
    gnu_attributes lead_written;
    for (uint32_t i = 0; i < lead; i++) {
        if (inner[i].is(syntax_kind::gnu_attribute_specifier)) {
            VTRY(a, gnu_attribute_specifier(inner[i], lead_written));
        }
    }
    bool defines = inner.is(syntax_kind::function_definition);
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
            tail.size() > 0 && tail[0].is(syntax_kind::decl_specifier_seq);
        if (tail.size() == 2 + has_spec && !tail[has_spec].is_token() &&
            tail[has_spec].is(syntax_kind::noptr_declarator,
                              syntax_kind::ptr_declarator,
                              syntax_kind::declarator) &&
            ((defines && (inner.function_definition().function_body().plain() ||
                          ctor_body || deleted_body)) ||
             (!defines &&
              tail[1 + has_spec].is(preprocessing_op_or_punc::SEMICOLON))) &&
            is_namespace(current_scope) && !defining_class &&
            !function_state.active) {
            size_t expressions_before = expressions.size();
            size_t uses_before = name_uses.size();
            entity_index outer = current_scope;
            Qualifiers saved_cv = function_cv;
            RefQualifier saved_ref = function_ref;
            owned_array<parameter_meaning> saved_parameters =
                static_cast<owned_array<parameter_meaning> &&>(
                    function_parameters);
            specified ms;
            declarator_meaning m;
            qualified_type type;
            analysis_result mr = analysis_result::well_formed;
            SyntaxRef conv_id = conversion_function_id_of(inner);
            if (has_spec) {
                /* [dcl.fct]/2: auto before a trailing-return-type */
                placeholder_allowed = true;
                mr = decl_specifier_seq(tail[0], ms, false);
            }
            Qualifiers cv = cv_none;
            RefQualifier ref = RefQualifier::none;
            if (mr == analysis_result::well_formed) {
                if (conv_id) {
                    if (ms.has_type)
                        mr = analysis_result::ill_formed;
                    else
                        mr = qualified_conversion_type(inner, conv_id, type);
                } else {
                    type = ms.type;
                    /* [class.ctor]/1: a constructor beside `inline` or
                       `constexpr` has no type specifier */
                    if (has_spec && !ms.has_type)
                        type = qualified_type::make(
                            type_table.fundamental(fundamental_type::void_),
                            cv_none);
                }
            }
            if (mr == analysis_result::well_formed) {
                function_cv = cv_none;
                function_ref = RefQualifier::none;
                function_parameters.clear();
                declarator_template_id = true;
                scoped_value<bool> of_specialization(specialization_declarator,
                                                     true);
                mr = declarator(inner, tail[has_spec], type, m);
                declarator_template_id = false;
                cv = function_cv;
                ref = function_ref;
            }
            bool defaults = false;
            for (const parameter_meaning &p : function_parameters)
                if (p.default_argument)
                    defaults = true;
            current_scope = outer;
            function_cv = saved_cv;
            function_ref = saved_ref;
            function_parameters =
                static_cast<owned_array<parameter_meaning> &&>(
                    saved_parameters);
            expressions.resize(expressions_before);
            name_uses.resize(uses_before);
            /* [temp.expl.spec]/5: the members of an explicitly specialized
               class are defined as a normal class's, without template<> */
            if (mr == analysis_result::well_formed && m.has_id && m.qualifier &&
                entity_table[m.qualifier].kind == entity::Kind::class_type &&
                explicitly_specialized_class(m.qualifier) && !m.template_id)
                return ill_formed(n,
                                  "extraneous 'template<>' in the "
                                  "declaration of a member of an explicitly "
                                  "specialized class",
                                  "temp.expl.spec");
            if (mr == analysis_result::well_formed &&
                (m.has_id || m.conversion_function) && m.qualifier &&
                !m.template_id && m.allocation == allocation_function::none &&
                !m.literal_operator && !defaults &&
                entity_table[m.qualifier].kind == entity::Kind::class_type &&
                !explicitly_specialized_class(m.qualifier) &&
                type_table[type.unqualified()].kind == type::Kind::function &&
                !ms.typedef_ && !ms.static_ && !ms.extern_ && !ms.aligned &&
                !m.aligned && !ms.section && !m.section && !m.asm_label) {
                entity_index match = 0;
                if (m.conversion_function) {
                    qualified_type ret = type_table[type.unqualified()].operand;
                    for (entity_index o = own_conversion_functions(m.qualifier);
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
                    entity_index e = entity_table.find(m.qualifier, lookup_id);
                    if (e && entity_table[e].kind == entity::Kind::function &&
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
                    entity_index o =
                        entity_table[m.qualifier].details().first_constructor;
                    if (m.destructor)
                        o = entity_table[m.qualifier].details().destructor;
                    for (; o && !match;
                         o = entity_table[o].details().next_constructor)
                        if (entity_table[o].kind == entity::Kind::function &&
                            same_parameters(type_table,
                                            entity_table[o].type.unqualified(),
                                            type.unqualified()))
                            match = o;
                }
                if (match) {
                    entity_table[match].member_body_deferred = false;
                    entity_table.set(
                        entity_table[match],
                        &entity_details::explicitly_instantiated,
                        entity_details::InstantiationKind::specialization);
                    /* the template's body, analysed with the class (a
                       virtual one) and ill-formed for these arguments, is
                       not this function's: its failure goes too
                       (ASTMatchers' ValueEqualsMatcher<FloatingLiteral,
                       double>::matchesNode) */
                    entity_table.set(entity_table[match],
                                     &entity_details::unsupported_body, 0u);
                    /* [ext:gnu_attributes] [impl.clang]: its visibility
                       attribute (libc++'s _LIBCPP_EXPORTED_FROM_ABI on
                       template<> R C<T>::f()) is the symbol's */
                    apply_instantiation_visibility(
                        match,
                        (ms.gnu_flags | m.gnu_flags | lead_written.flags) &
                            gnu_visibility_flags);
                    entity_table[match].gnu_flags |=
                        (ms.gnu_flags | m.gnu_flags | lead_written.flags) &
                        (GnuFlag::noinline | GnuFlag::always_inline);
                    /* the template's body, queued with the class, is no
                       longer this function's */
                    for (size_t k = 0; k < postponed_bodies.size(); k++)
                        if (postponed_bodies[k].function == match)
                            postponed_bodies[k].c = 0;
                    if (deleted_body) {
                        entity_table[match].deleted = true;
                        entity_table[match].defined = true;
                        entity_table[match].definition = 0;
                        return analysis_result::well_formed;
                    }
                    if (!defines) {
                        VTRY(cr, constexpr_redeclaration(m.id, match,
                                                         ms.constexpr_));
                        if (ms.inline_ || ms.constexpr_)
                            entity_table[match].inline_ = true;
                        entity_table.add_declaration(match, inner);
                        return analysis_result::well_formed;
                    }
                    entity_table[match].defined = false;
                    entity_table[match].definition = 0;
                    /* [temp.expl.spec]/12, [dcl.constexpr]/1 */
                    entity_table[match].inline_ = ms.inline_ || ms.constexpr_;
                    scoped_value<entity_index> specialized(specialized_member,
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
        token_index member_name = 0;
        if (SyntaxRef sid =
                out_of_class_variable_member(inner, member_name, true)) {
            nominated_scope ns;
            SyntaxRef item = inner[1];
            /* [temp.expl.spec]/14: without an initializer it is a
               declaration, not a definition */
            bool declares_only = !item.is(syntax_kind::init_declarator);
            if (!declares_only)
                item = item[0];
            /* (the qualified-id behind ptr-operators and before an array's
               bound: T *C<A>::m, T C<A>::m[N], as out_of_class_variable_member
               reads it) */
            SyntaxElement q = item;
            while (q.is(syntax_kind::ptr_declarator,
                        syntax_kind::noptr_declarator) &&
                   q.size()) {
                if (q.is(syntax_kind::ptr_declarator))
                    q = q[q.size() - 1];
                else
                    q = q[0];
            }
            VTRY(nr, nested_name_specifier(q[0].index()).into(ns));
            entity_index v = 0;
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
                entity_table[v].kind == entity::Kind::variable)
                return ill_formed(
                    n,
                    "extraneous 'template<>' in the definition of a member "
                    "of an explicitly specialized class",
                    "temp.expl.spec");
            if (record &&
                instantiations[instantiation_ref::from_number(record)]
                        .specialization == ns.entity &&
                entity_table[v].kind == entity::Kind::variable && !lead &&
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
                    entity_details::InstantiationKind::specialization) {
                    entity_table[v].defined = false;
                    entity_table[v].definition = 0;
                    /* [temp.static]/2: a member the class declares an array of
                       unknown bound has the specialization's bound, not the
                       one the template's definition gave it */
                    const struct type &now =
                        type_table[entity_table[v].type.unqualified()];
                    if (now.kind == type::Kind::array &&
                        declared_unknown_bound(v, member_name))
                        entity_table[v].type = qualified_type::make(
                            type_table.array_of_unknown_bound_of(now.operand),
                            entity_table[v].type.cv());
                    /* (not the template's weak, inline copy) */
                    entity_table[v].inline_ = false;
                    entity_table.set(
                        entity_table[v],
                        &entity_details::explicitly_instantiated,
                        entity_details::InstantiationKind::specialization);
                }
                if (declares_only) {
                    /* a declaration: no definition, so no initialization
                       of the object here either */
                    specialization_declares_member = true;
                    analysis_result dr = simple_declaration(inner);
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
    specified s;
    uint32_t index = 0;
    VTRY(r, named_specialization(n, inner, lead, true, false, s, index));
    /* [temp.expl.spec]/14 (Note): the template's exception specification
       is instantiated for the comparison: not here */
    entity_index e = instantiations.at_index(index).specialization;
    if (!defines)
        return analysis_result::well_formed;
    if (entity_table[e].defined)
        /* [basic.def.odr]/1: a second definition */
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
        return analysis_result::well_formed;
    }
    /* the definition: the function-definition's declarator declares the
       specialization again (declare_specialization), its body analysed
       as any function's */
    scoped_value<bool> of_specialization(specialization_declarator, true);
    {
        scoped_value in_scope(current_scope);
        scoped_value cv(function_cv);
        scoped_value ref(function_ref);
        instantiating = index + 1;
        declarator_template_id = true;
        r = function_definition(inner);
        declarator_template_id = false;
        instantiating = 0;
    }
    if (r == analysis_result::well_formed &&
        last_declared != instantiations.at_index(index).specialization)
        return not_supported_because(
            n, "temp.expl.spec",
            "a specialization definition that declares a different entity");
    entity_table[e].defined = true;
    return r;
}

/* [temp.explicit]/1: "A class, function, variable, or member template
   specialization can be explicitly instantiated from its template." */
analysis_result
semantic_analysis::explicit_instantiation(ExplicitInstantiation n)
{
    flag_set exempt(explicit_declaration_names, true);
    flag_set instantiating2(explicit_instantiating, true);
    /* [extern] template declaration */
    bool extern_ = n.size() == 3;
    if ((n.size() != 2 && n.size() != 3) || n[n.size() - 1].is_token())
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation of an unhandled form");
    /* [temp.explicit]/3: "An explicit instantiation shall appear in an
       enclosing namespace of its template": here, its own */
    if (!is_namespace(current_scope) || defining_class || function_state.active)
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation outside plain namespace scope");
    auto d = n[n.size() - 1];
    if (!d.is(syntax_kind::simple_declaration))
        return ill_formed(
            n, "an explicit instantiation that is not a simple-declaration",
            "temp.explicit");
    /* [ext:gnu_attributes] before the declaration, as libc++'s
       extern template _LIBCPP_EXPORTED_FROM_ABI void f<T>(T): only those
       that change nothing vcc generates (visibility("default")) */
    uint32_t lead = leading_gnu_attributes(d);
    for (uint32_t i = 0; i < lead; i++)
        if (!d[i].is(syntax_kind::gnu_attribute_specifier) ||
            !gnu_attributes_without_effect(d[i]))
            return not_supported_because(n, "temp.explicit",
                                         "an explicit instantiation with an "
                                         "attribute that has an effect");
    SyntaxTail tail(d, lead);
    if (tail.size() == 2 && tail[0].is(syntax_kind::decl_specifier_seq) &&
        tail[0].size() == 1 &&
        tail[0][0].is(syntax_kind::elaborated_type_specifier)) {
        /* [temp.explicit]/3: "If the explicit instantiation is for a
           class or member class, the elaborated-type-specifier in the
           declaration shall include a simple-template-id": class-key
           simple-template-id, with the attributes clang allows after the
           class-key (template class __attribute__((...)) C<int>) */
        auto e = tail[0][0];
        auto ec = e;
        uint32_t id = 1;
        /* two or more of them make an attribute-specifier-seq (libc++
           writes deprecated and visibility) */
        if (e.size() >= 3 &&
            ec[1].is(syntax_kind::gnu_attribute_specifier,
                     syntax_kind::attribute_specifier_seq) &&
            gnu_attributes_without_effect(ec[1]))
            id = 2;
        /* [ext:gnu_attributes] [impl.clang]: a visibility attribute after
           the class-key (libc++'s extern template class
           _LIBCPP_EXTERN_TEMPLATE_TYPE_VIS C<char>) is the specialization's:
           its members, virtual table and type_info take it */
        GnuFlags class_visibility;
        if (id == 2) {
            gnu_attributes written;
            if (ec[1].is(syntax_kind::gnu_attribute_specifier)) {
                VTRY(g, gnu_attribute_specifier(ec[1], written));
            } else {
                for (auto each : ec[1].elements()) {
                    VTRY(g, gnu_attribute_specifier(each, written));
                }
            }
            class_visibility = written.flags & gnu_visibility_flags;
        }
        if (e.size() == id + 2 && ec[0].is_token() &&
            ec[id].is(syntax_kind::nested_name_specifier) &&
            ec[id + 1].is_token()) {
            /* class-key nested-name-specifier identifier: a member class
               ([temp.explicit]/3), the class ordinary lookup of the
               elaborated-type-specifier finds ([basic.lookup.elab]/3) */
            type_index type = 0;
            VTRY(q, elaborated_type_specifier(e, type));
            return explicitly_instantiate_class(n, type_table[type].entity,
                                                extern_, 0);
        }
        entity_index qualifier = 0;
        if (e.size() == id + 2 && ec[0].is_token() &&
            ec[id].is(syntax_kind::nested_name_specifier) &&
            ec[id + 1].is(syntax_kind::simple_template_id)) {
            /* [temp.explicit]/3: class-key nested-name-specifier
               simple-template-id; the template is looked up in the
               scope the qualifier nominates ([basic.lookup.qual]) */
            VTRY_VALUE(scope, nested_name_specifier(ec[id]));
            if (!scope.entity ||
                (!is_namespace(scope.entity) &&
                 entity_table[scope.entity].kind != entity::Kind::class_type))
                return not_supported_because(n, "temp.explicit",
                                             "an instantiation qualified by no "
                                             "known namespace or class");
            qualifier = scope.entity;
            id++;
        }
        if (e.size() != id + 1 || !ec[0].is_token())
            return not_supported_because(
                n, "temp.explicit",
                "an elaborated-type-specifier of another shape");
        if (!ec[id].is(syntax_kind::simple_template_id)) {
            if (ec[id].is(syntax_kind::nested_name_specifier))
                return not_supported_because(
                    n, "temp.explicit",
                    "a class explicitly instantiated by a qualified name");
            return not_supported_because(
                n, "temp.explicit",
                "an explicit instantiation of a class that is not a "
                "simple-template-id");
        }
        return class_explicit_instantiation(n, ec[id], extern_, qualifier,
                                            class_visibility);
    }
    /* a constructor or destructor: no decl-specifier-seq,
       extern template S<A>::S(); S<A>::~S(); */
    if (tail.size() == 2 && tail[0].is(syntax_kind::noptr_declarator) &&
        tail[0].size() && tail[0][0].is(syntax_kind::qualified_id) &&
        tail[1].is(preprocessing_op_or_punc::SEMICOLON)) {
        bool of_template = false;
        analysis_result r =
            member_explicit_instantiation(n, d, lead, extern_, of_template);
        if (of_template)
            return function_explicit_instantiation(n, d, lead, extern_);
        return r;
    }
    if (tail.size() != 3 || !tail[0].is(syntax_kind::decl_specifier_seq) ||
        tail[1].is_token() || !tail[2].is(preprocessing_op_or_punc::SEMICOLON))
        return ill_formed(n, "an ill-formed explicit instantiation declaration",
                          "temp.explicit");
    /* a member function of a class template's specialization:
       S<A>::f(...) */
    /* (a pointer or reference return type puts the name under ptr-declarator:
       B<char>& B<char>::assign(...)) */
    SyntaxElement named_declarator = tail[1];
    while (named_declarator.is(syntax_kind::ptr_declarator) &&
           named_declarator.size() &&
           !named_declarator[named_declarator.size() - 1].is_token())
        named_declarator = named_declarator[named_declarator.size() - 1];
    SyntaxElement qid;
    if (named_declarator.is(syntax_kind::qualified_id))
        qid = named_declarator;
    else if (named_declarator.is(syntax_kind::noptr_declarator) &&
             named_declarator.size() &&
             named_declarator[0].is(syntax_kind::qualified_id))
        qid = named_declarator[0];
    if (qid &&
        !(qid.size() == 2 && qid[1].is(syntax_kind::simple_template_id))) {
        bool of_template = false;
        analysis_result r =
            member_explicit_instantiation(n, d, lead, extern_, of_template);
        if (of_template)
            return function_explicit_instantiation(n, d, lead, extern_);
        return r;
    }
    if (SyntaxRef id = variable_specialization_id(d))
        return variable_explicit_instantiation(n, d, lead, id, extern_);
    return function_explicit_instantiation(n, d, lead, extern_);
}

/* [temp.explicit]/3: a function template's or member function template's
   specialization, by the declaration's template */
analysis_result
semantic_analysis::function_explicit_instantiation(SyntaxRef n, SyntaxRef d,
                                                   uint32_t lead, bool extern_)
{
    specified s;
    uint32_t index = 0;
    VTRY(r, named_specialization(n, d, lead, false, extern_, s, index));
    entity_index e = instantiations.at_index(index).specialization;
    mark_explicit_instantiation(e, extern_);
    /* [ext:gnu_attributes] [impl.clang]: a visibility attribute on the
       explicit instantiation (libc++'s _LIBCPP_EXPORTED_FROM_ABI on an extern
       template of a hidden function template) decides the specialization's
       symbol, over the template's own */
    gnu_attributes written;
    for (uint32_t i = 0; i < lead; i++) {
        VTRY(a, gnu_attribute_specifier(d[i], written));
    }
    GnuFlags visibility = (s.gnu_flags | written.flags) & gnu_visibility_flags;
    if (visibility) {
        entity_table[e].gnu_flags -= gnu_visibility_flags;
        entity_table[e].gnu_flags |= visibility;
    }
    return analysis_result::well_formed;
}

size_t semantic_analysis::instantiation_bucket(entity_index t,
                                               const template_argument *a,
                                               uint32_t count)
{
    uint64_t h = t.index();
    auto mix = [&](uint64_t v) {
        h = (h ^ v) * 0x9E3779B97F4A7C15u;
        h ^= h >> 29;
    };
    for (auto &argument : common::vspan(a, count)) {
        mix(static_cast<uint64_t>(argument.type.bits) << 8 |
            static_cast<uint64_t>(argument.kind));
        mix(argument.value);
        mix(static_cast<uint64_t>(argument.template_entity.index()) << 32 |
            argument.count);
    }
    return h >> 48;
}

uint32_t semantic_analysis::find_instantiation(entity_index t,
                                               const template_argument *a,
                                               uint32_t count) const
{
    instantiations_by_key.update(
        instantiations, [&](const instantiation_record &x) {
            return instantiation_bucket(
                x.template_entity, template_arguments.data() + x.first_argument,
                x.argument_count);
        });
    for (uint32_t k =
             instantiations_by_key.first(instantiation_bucket(t, a, count));
         k; k = instantiations_by_key.after(k)) {
        const instantiation_record &x =
            instantiations[instantiation_ref::from_number(k)];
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
semantic_analysis::record_instantiation(const function_template &ft,
                                        const template_argument *arguments,
                                        uint32_t count)
{
    instantiation_record record;
    record.template_entity = ft.entity;
    record.first_argument = static_cast<uint32_t>(template_arguments.size());
    record.argument_count = count;
    for (auto &argument : common::vspan(arguments, count))
        template_arguments.append(argument);
    entity_index scope = entity_table[ft.entity].enclosing;
    if (ft.friend_class)
        scope = ft.friend_class;
    record.scope = entity_table.make(entity::Kind::block_scope, 0, scope);
    for (uint32_t i = 0; i < count; i++)
        bind_template_argument(
            record.scope, template_parameter_entities[ft.first_parameter + i],
            arguments[i]);
    if (ft.declarator_first_parameter) {
        for (uint32_t i = 0; i < count; i++) {
            entity_index old_p =
                template_parameter_entities[ft.declarator_first_parameter - 1 +
                                            i];
            entity_index new_p =
                template_parameter_entities[ft.first_parameter + i];
            if (entity_table[old_p].name != entity_table[new_p].name)
                bind_template_argument(record.scope, old_p, arguments[i]);
        }
    }
    if (ft.outer_instantiation) {
        const instantiation_record &ox =
            instantiations[instantiation_ref::from_number(
                ft.outer_instantiation)];
        function_template oof =
            function_templates[entity_table[ox.template_entity]
                                   .template_record];
        uint32_t first = ox.first_argument;
        if (ox.pattern) {
            oof = function_templates[template_ref::from_number(ox.pattern)];
            first = ox.first_deduced;
        }
        for (uint32_t i = 0; i < oof.parameter_count; i++)
            bind_template_argument(
                record.scope,
                template_parameter_entities[ft.outer_first_parameter + i],
                template_arguments[first + i]);
    }
    auto index = static_cast<uint32_t>(instantiations.size());
    instantiations.append(record);
    return index;
}

/* the simple-template-id a simple-declaration of one declarator with an
   initializer declares (the declarator-id of a variable template's
   explicit specialization), or 0 */
SyntaxRef semantic_analysis::variable_specialization_id(SyntaxRef d) const
{
    /* [temp.static]/1: a member's declaration is a member-declaration whose
       one declarator is a member-declarator (a partial specialization of a
       member variable template) */
    if (!d.is(syntax_kind::simple_declaration,
              syntax_kind::member_declaration) ||
        d.size() != 3)
        return 0;
    /* ... or without one (a declaration, [temp.expl.spec]/13) */
    SyntaxRef id = d[1];
    if (d[1].is(syntax_kind::member_declarator_list) && d[1].size() == 1)
        id = d[1][0];
    if (id.is(syntax_kind::init_declarator, syntax_kind::member_declarator)) {
        auto item = id;
        if (item.size() != 2)
            return 0;
        id = item[0];
    }
    if (!id.is(syntax_kind::simple_template_id))
        return 0;
    lookup_result x;
    entity_index named = 0;
    if (!template_id_name(id, x, named) || x.ambiguous ||
        !variable_template_of(named))
        return 0;
    return id.index();
}

/* [temp.expl.spec]/1, [dcl.meaning]/1: the same with a qualified
   template-id, N::name<args>, its qualifier a namespace or class the template
   is a member of ([namespace.qual]/2); qualifier is that scope */
SyntaxRef
semantic_analysis::qualified_variable_specialization_id(SyntaxRef d,
                                                        entity_index &qualifier)
{
    qualifier = 0;
    if (!d.is(syntax_kind::simple_declaration) || d.size() != 3)
        return 0;
    /* ... with an initializer or without one (a declaration) */
    SyntaxRef id = d[1];
    if (d[1].is(syntax_kind::init_declarator)) {
        auto item = d[1];
        if (item.size() != 2)
            return 0;
        id = item[0];
    }
    if (!id.qualified_id())
        return 0;
    auto q = id.qualified_id();
    if (q.size() != 2 || !q.nested_name_specifier() ||
        !q[1].is(syntax_kind::simple_template_id) || !q[1][0].is_identifier())
        return 0;
    declarator_meaning m;
    if (declarator_qualifier(q.nested_name_specifier(), m) !=
        analysis_result::well_formed)
        return 0;
    /* [temp.class.spec.mfunc]/1, [temp.expl.spec]/2: the member template
       of a class that is no template's, specialized in the namespace scope
       enclosing the class (the namespace scope of its definition) */
    entity_index home = {};
    entity_index named = {};
    if (m.qualified_namespace) {
        home = m.namespace_qualifier;
        qualifier = home;
        lookup_result x = lookup_in_namespace(
            home, tokens.identifier(q[1][0].token()), lookup_filter::any);
        named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (x.ambiguous)
            named = {};
    } else if (m.qualifier &&
               entity_table[m.qualifier].kind == entity::Kind::class_type) {
        qualifier = m.qualifier;
        home = entity_table[qualifier].enclosing;
        named =
            entity_table.find(qualifier, tokens.identifier(q[1][0].token()));
    }
    if (!named || !variable_template_of(named))
        return 0;
    /* [temp.expl.spec]/2: declared in a namespace that encloses the
       template's (clang's error otherwise) */
    entity_index scope = home;
    while (scope != current_scope && scope)
        scope = entity_table[scope].enclosing;
    if (scope != current_scope)
        return 0;
    return q[1];
}

/*
 * [temp.expl.spec]/1: a variable template's explicit specialization
 * template<> T name<args> = init;: the specialization's variable, declared
 * by this declaration as an instantiation declares one by the template's
 * (declare_variable_specialization), which no instantiation makes then;
 * inline only if declared so ([temp.expl.spec]/12).  One the program used
 * before is not analysed ([temp.expl.spec]/7: clang's error).
 */
analysis_result
semantic_analysis::variable_specialization(SyntaxRef n, SyntaxRef inner,
                                           SyntaxRef id, entity_index qualifier)
{
    lookup_result x;
    entity_index named = 0;
    if (qualifier) {
        if (is_namespace(qualifier))
            x = lookup_in_namespace(qualifier, tokens.identifier(id[0].token()),
                                    lookup_filter::any);
        else
            x.entity =
                entity_table.find(qualifier, tokens.identifier(id[0].token()));
        named = x.entity;
        if (!named)
            named = x.unknown_entity;
    } else {
        template_id_name(id, x, named);
    }
    template_ref vt = variable_template_of(named);
    owned_array<template_argument> arguments;
    declaring_specializations++;
    analysis_result r;
    if (qualifier)
        r = template_id_arguments_in(id, vt, qualifier, arguments);
    else
        r = template_id_arguments(id, vt, arguments);
    declaring_specializations--;
    if (r != analysis_result::well_formed)
        return r;
    for (const template_argument &a : arguments)
        if (a.kind == template_argument::kind_t::pack ||
            depends_on_template_parameter(a.type) || a.template_entity)
            return not_supported_because(
                n, "temp.expl.spec",
                "a variable specialization with pack or dependent arguments");
    const function_template ft = function_templates[vt];
    auto count = static_cast<uint32_t>(arguments.size());
    /* [temp.expl.spec]: a declaration of a specialization already declared
       explicitly, without an initializer, redeclares it (no rules yet) */
    if (uint32_t prior = find_instantiation(ft.entity, arguments.data(), count))
        if (count == ft.parameter_count &&
            instantiations[instantiation_ref::from_number(prior)]
                .explicit_specialization &&
            !(inner.size() == 3 && inner[1].is(syntax_kind::init_declarator)))
            return not_supported_because(
                n, "temp.expl.spec",
                "a redeclaration of an explicit variable specialization");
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
        scoped_value<bool> of_specialization(specialization_declarator, true);
        r = simple_declaration(inner);
    }
    declarator_template_id = false;
    variable_instantiating = 0;
    if (r != analysis_result::well_formed)
        return r;
    if (!instantiations.at_index(index).specialization)
        return not_supported_because(
            n, "temp.expl.spec",
            "a variable specialization that declared no variable");
    instantiations.at_index(index).defined = true;
    return analysis_result::well_formed;
}

/*
 * [temp.explicit]/1: template T name<args>; instantiates the variable
 * template's specialization (as its use does, instantiate_variable), whose
 * type the declaration shall repeat.
 */
analysis_result semantic_analysis::variable_explicit_instantiation(
    SyntaxRef n, SyntaxRef d, uint32_t lead, SyntaxRef id, bool extern_)
{
    if (lead || !d[0].is(syntax_kind::decl_specifier_seq))
        return not_supported_because(
            n, "temp.explicit",
            "an attributed variable instantiation or one without specifiers");
    lookup_result x;
    entity_index named = 0;
    template_id_name(id, x, named);
    template_ref vt = variable_template_of(named);
    owned_array<template_argument> arguments;
    VTRY(r, template_id_arguments(id, vt, arguments));
    if (dependent_arguments(arguments))
        return not_supported_because(
            n, "temp.explicit",
            "a variable template instantiation with dependent arguments");
    for (const template_argument &a : arguments)
        if (a.kind == template_argument::kind_t::pack || a.template_entity)
            return not_supported_because(n, "temp.explicit",
                                         "a variable template instantiation "
                                         "with a pack or template argument");
    specified s;
    VTRY_SET(r, decl_specifier_seq(d[0], s, false));
    if (s.static_ || s.extern_ || s.typedef_ || s.constexpr_ || s.inline_)
        return not_supported_because(
            n, "temp.explicit",
            "a variable template instantiation with an extra specifier");
    entity_index e = 0;
    VTRY_SET(r,
             instantiate_variable(n, vt, arguments.data(),
                                  static_cast<uint32_t>(arguments.size()), e));
    /* (the type repeated; not a second explicit instantiation, a template
       with internal linkage or one outside the enclosing namespaces, which
       clang reports: not yet) [impl.clang] */
    const function_template &primary = function_templates[vt];
    bool internal = false;
    if (primary.declarator &&
        primary.declarator[0].is(syntax_kind::decl_specifier_seq))
        for (auto sp : primary.declarator[0].elements())
            if (sp.is(standard_keyword::static_))
                internal = true;
    if (!(entity_table[e].type == s.type) || internal ||
        entity_table[e].details().explicitly_instantiated !=
            entity_details::InstantiationKind::none ||
        !namespace_encloses(current_scope,
                            entity_table[primary.entity].enclosing))
        return ill_formed(n,
                          "a variable instantiation of mismatched "
                          "type, linkage or namespace",
                          "temp.explicit");
    mark_explicit_instantiation(e, extern_);
    return analysis_result::well_formed;
}

/* [temp.arg]/1: the arguments written from a trailing template parameter
   pack's position on are its elements (f<int, float> of template<class... T>
   void f(): one pack of two), as template_id_arguments gathers them */
void semantic_analysis::gather_trailing_pack(
    template_ref t, owned_array<template_argument> &values)
{
    const function_template &f = function_templates[t];
    if (!f.parameter_count ||
        !template_parameter_is_pack(f.first_parameter + f.parameter_count - 1))
        return;
    uint32_t p = f.parameter_count - 1;
    if (values.size() <= p)
        return;
    if (values.size() == p + 1 &&
        values[p].kind == template_argument::kind_t::pack)
        return;
    owned_array<template_argument> elements;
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
analysis_result semantic_analysis::declared_template_matches(
    SyntaxRef at, template_ref candidate, const declared_template_id &d,
    bool &matches, bool check_type)
{
    matches = false;
    const function_template c = function_templates[candidate];
    /* ([namespace.def]/5: a member of an inline namespace of the owner is a
       member of the owner too: libc++'s std::swap is std::__1::swap) */
    entity_index home = entity_table[c.entity].enclosing;
    while (home != d.owner && home && entity_table[home].inline_)
        home = entity_table[home].enclosing;
    if (home != d.owner || c.primary ||
        !entity_table[c.entity].has_qualifiers(d.cv, d.ref))
        return analysis_result::well_formed;
    owned_array<template_argument> values;
    owned_array<bool> set;
    if (d.id) {
        /* [temp.arg.explicit]/6: more arguments than parameters: not this
           template (no pack) */
        owned_array<SyntaxElement> text;
        owned_array<bool> text_expansion;
        if (written_arguments_of(d.id, text, text_expansion) !=
            analysis_result::well_formed)
            return analysis_result::well_formed;
        bool pack_last = c.parameter_count &&
                         template_parameter_is_pack(c.first_parameter +
                                                    c.parameter_count - 1);
        if (text.size() > c.parameter_count && !pack_last)
            return analysis_result::well_formed;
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
        analysis_result w = analysis_result::well_formed;
        {
            diagnostics_suppressed hush(diagnostics);
            if (deduced_rest)
                w = explicit_function_arguments(d.id, candidate, text,
                                                text_expansion, values);
            else
                w = template_id_arguments(d.id, candidate, values);
        }
        name_uses.resize(uses);
        if (w != analysis_result::well_formed) {
            independent_errors = independent;
            dependent_errors = dependent;
            unsupported.resize(unsupported_before);
            return analysis_result::well_formed;
        }
        gather_trailing_pack(candidate, values);
        if (values.size() > c.parameter_count)
            return analysis_result::well_formed;
    }
    size_t written = values.size();
    for (size_t i = 0; i < c.parameter_count; i++) {
        if (i >= written)
            values.append(template_argument());
        set.append(i < written);
    }
    {
        scoped_value<bool> declaration_match(matching_declaration, true);
        if (!deduce_type(entity_table[c.entity].type, d.type, values, set,
                         true))
            return analysis_result::well_formed;
    }
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    substituting++;
    analysis_result r = default_template_arguments(at, candidate, values, set);
    bool satisfied = true;
    if (r == analysis_result::well_formed)
        r = template_constraints_satisfied(candidate, values, satisfied);
    substituting--;
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    /* [temp.deduct]/8: a substitution failure is a deduction failure */
    if (r == analysis_result::ill_formed)
        return analysis_result::well_formed;
    if (r != analysis_result::well_formed)
        return r;
    matches = satisfied;
    if (!matches || !check_type)
        return analysis_result::well_formed;
    /* [temp.deduct.decl]/1: the specialization's function type is the
       declared one; a parameter in a non-deduced context
       ([temp.deduct.type]/5.1, libc++'s type_identity_t<string_view<C>>
       against a const C*) matched by deduce_type is compared here */
    for (size_t i = 0; i < set.size(); i++)
        if (!set[i])
            return analysis_result::well_formed;
    entity_index e = 0;
    const bool existed =
        find_instantiation(c.entity, values.data(),
                           static_cast<uint32_t>(values.size())) != 0;
    /* [temp.deduct]/8: a substitution failure (an enable_if_t that is
       false for these arguments) only says this template is not the one:
       nothing is reported */
    uint32_t independent = independent_errors;
    uint32_t dependent = dependent_errors;
    unevaluated++;
    substituting++;
    {
        diagnostics_suppressed hush(diagnostics);
        r = instantiate(at, c.entity, values.data(),
                        static_cast<uint32_t>(values.size()), e);
    }
    substituting--;
    unevaluated--;
    if (!existed && r == analysis_result::well_formed && e)
        instantiations.at_index(entity_table[e].instantiation.index()).probed =
            true;
    if (r == analysis_result::ill_formed ||
        (r == analysis_result::well_formed && !e)) {
        independent_errors = independent;
        dependent_errors = dependent;
        matches = false;
        return analysis_result::well_formed;
    }
    if (r != analysis_result::well_formed)
        return r;
    matches = entity_table[e].type == d.type;
    return analysis_result::well_formed;
}

/* ft is the only function template of its name */
bool semantic_analysis::sole_function_template(template_ref ft) const
{
    owned_array<template_ref> group;
    function_template_overloads(function_templates[ft].name, group);
    return group.size() <= 1;
}

/*
 * [temp.deduct.decl]/2: "If, for the set of function templates so considered,
 * there is either no match or more than one match after partial ordering has
 * been considered ([temp.func.order]), deduction fails and, in the
 * declaration cases, the program is ill-formed."
 */
analysis_result semantic_analysis::deduce_declared_template(
    SyntaxRef at, const owned_array<template_ref> &group,
    const declared_template_id &d, template_ref &chosen)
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

analysis_result semantic_analysis::deduce_declared_template_among(
    SyntaxRef at, const owned_array<template_ref> &group,
    const declared_template_id &d, template_ref &chosen, bool check_type,
    bool &tied)
{
    tied = false;
    owned_array<template_ref> matched;
    for (template_ref g : group) {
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
    auto order = [&](template_ref f, template_ref g) {
        return function_template_order(f, g, arguments, unknown, false, false,
                                       ordering_context::function_type);
    };
    template_ref best = matched[0];
    for (size_t i = 1; i < matched.size(); i++)
        if (order(matched[i], best) > 0)
            best = matched[i];
    for (template_ref other : matched) {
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
            return analysis_result::well_formed;
        }
        if (result <= 0)
            return not_supported_because(
                at, "temp.deduct.decl",
                "a declaration naming overloaded function templates that "
                "partial ordering does not separate");
    }
    chosen = best;
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::named_specialization(
    SyntaxRef n, SyntaxRef declaration, uint32_t lead, bool specialization,
    bool extern_, specified &s, uint32_t &index, entity_index friend_of)
{
    index = 0;
    /* the explicit arguments of the declarator-id's template-id, noted for a
       call (template_callee_parts), are no call's: the next call of the
       name would take them as its own */
    struct written_arguments_clear {
        semantic_analysis &a;
        ~written_arguments_clear()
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
        tail.size() > 0 && tail[0].is(syntax_kind::decl_specifier_seq);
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
    if (!tail[has_spec].is(syntax_kind::noptr_declarator,
                           syntax_kind::declarator,
                           syntax_kind::ptr_declarator))
        return not_supported_because(
            n, rule, "a declarator that is neither noptr nor ptr");
    /* a mem-initializer-list is a constructor's body ([class.base.init]),
       which only an explicit specialization defines here */
    bool ctor_body =
        declaration.is(syntax_kind::function_definition) && specialization &&
        !declaration.function_definition().function_body().deleted() &&
        !declaration.function_definition().function_body().defaulted() &&
        declaration.function_definition().function_body().ctor_initializer();
    if (declaration.is(syntax_kind::function_definition) &&
        !declaration.function_definition().function_body().plain() &&
        !ctor_body &&
        !(specialization &&
          declaration.function_definition().function_body().deleted()))
        return not_supported_because(
            n, rule, "a function definition with a non-plain body");
    if (declaration.is(syntax_kind::simple_declaration,
                       syntax_kind::member_declaration) &&
        !tail[has_spec + 1].is(preprocessing_op_or_punc::SEMICOLON))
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
    entity_index outer = current_scope;
    Qualifiers saved_cv = function_cv;
    RefQualifier saved_ref = function_ref;
    owned_array<parameter_meaning> saved_parameters =
        static_cast<owned_array<parameter_meaning> &&>(function_parameters);
    declarator_meaning m;
    qualified_type type;
    analysis_result r = analysis_result::well_formed;
    if (has_spec) {
        scoped_value allowed(explicit_allowed, explicit_allowed || conversion);
        /* a friend's deduction would instantiate a template whose
           argument is the class being defined: not yet */
        placeholder_allowed = !friend_of;
        r = decl_specifier_seq(tail[0], s, false);
    }
    Qualifiers cv = cv_none;
    RefQualifier ref = RefQualifier::none;
    if (r == analysis_result::well_formed) {
        type = s.type;
        /* [class.ctor]/4: no return type is written for a constructor,
           whose templates' type returns void (as
           constructor_template_declarator makes it) */
        if (!conversion && !s.has_type && (specialization || !has_spec))
            type = qualified_type::make(
                type_table.fundamental(fundamental_type::void_), cv_none);
        if (conversion)
            r = qualified_conversion_type(declaration, conversion, type);
    }
    if (r == analysis_result::well_formed) {
        function_cv = cv_none;
        function_ref = RefQualifier::none;
        function_parameters.clear();
        declarator_template_id = true;
        scoped_value<bool> of_specialization(specialization_declarator,
                                             specialization);
        r = declarator(declaration, tail[has_spec], type, m);
        declarator_template_id = false;
        cv = function_cv;
        ref = function_ref;
        if (r == analysis_result::well_formed)
            r = misplaced_function_qualifiers(
                declaration, type,
                entity_table[current_scope].kind == entity::Kind::class_type ||
                    m.qualifier != 0);
    }
    bool defaults = false;
    for (const parameter_meaning &p : function_parameters)
        if (p.default_argument)
            defaults = true;
    current_scope = outer;
    function_cv = saved_cv;
    function_ref = saved_ref;
    function_parameters =
        static_cast<owned_array<parameter_meaning> &&>(saved_parameters);
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    if (r != analysis_result::well_formed)
        return r;
    /* [temp.expl.spec]/14 and [temp.explicit]/2's kinds of declaration;
       default arguments are [dcl.fct.default]/4's error */
    /* [dcl.meaning]/1: an explicit instantiation may name the template by
       a namespace-qualified declarator-id */
    if (!m.has_id || (m.qualified_namespace && friend_of) ||
        m.literal_operator ||
        (!m.qualifier && (cv || ref != RefQualifier::none)) || defaults ||
        type_table[type.unqualified()].kind != type::Kind::function)
        return not_supported_because(
            n, rule, "not a function with a named declarator-id");
    if (m.qualifier &&
        entity_table[m.qualifier].kind != entity::Kind::class_type)
        return not_supported_because(n, rule,
                                     "a qualifier that is not a class");
    /* [ext:gnu_attributes] a specialization's own symbol may carry
       visibility, abi_tag and exclude_from_explicit_instantiation
       (libc++'s _LIBCPP_HIDE_FROM_ABI); they are the specialization's */
    GnuFlags symbol_flags;
    token_index symbol_abi_tag = 0;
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
    if (!specialization && !friend_of && (s.inline_ || s.constexpr_))
        return not_supported_because(
            n, rule, "an explicit instantiation with inline or constexpr");
    /* the template and the arguments given */
    token_index name = 0;
    template_ref ft = 0;
    owned_array<template_argument> values;
    bool qualified = false;
    entity_index owner_scope = current_scope;
    if (friend_of)
        owner_scope = enclosing_namespace(friend_of);
    /* [temp.expl.spec]/2 (CWG727): in a class's member-specification the
       member templates are the class's own */
    entity_index member_of = m.qualifier;
    if (!member_of && specialization && !friend_of && defining_class)
        member_of = defining_class;
    /* [class.ctor]/1: a declarator-id that is the class's name declares a
       constructor, whose templates have no name to find */
    bool constructor = !friend_of && member_of && !m.destructor &&
                       !m.template_id && !conversion &&
                       entity_table[member_of].name == tokens.identifier(m.id);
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
        entity_index held = 0;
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
            owned_array<SyntaxElement> written;
            owned_array<bool> expansion;
            VTRY(wr, written_arguments_of(m.template_id, written, expansion));
            VTRY(ar, explicit_function_arguments(m.template_id, ft, written,
                                                 expansion, values));
        }
    } else if (m.qualified_namespace) {
        owner_scope = m.namespace_qualifier;
        /* [temp.explicit]/3: in an enclosing namespace of the template */
        if (!namespace_encloses(current_scope, owner_scope))
            return not_supported_because(
                n, rule, "outside the template's enclosing namespaces");
        ft = function_template_of(lookup_in_namespace(owner_scope,
                                                      tokens.identifier(m.id),
                                                      lookup_filter::any)
                                      .unknown_entity);
        /* (of several templates of the name, the arguments are the one's
           chosen below) */
        if (ft && m.template_id && m.template_id.size() > 3 &&
            sole_function_template(ft)) {
            owned_array<SyntaxElement> written;
            owned_array<bool> expansion;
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
                lookup_unqualified(tokens.identifier(m.id), lookup_filter::any)
                    .unknown_entity);
        if (m.template_id) {
            size_t before = name_uses.size();
            r = template_callee_parts(callee, name, ft, values, qualified);
            name_uses.resize(before);
            if (r != analysis_result::well_formed)
                return r;
        }
    }
    if (!ft)
        return not_supported_because(
            n, rule, "no function template found for the declarator-id");
    {
        owned_array<template_ref> group;
        function_template_overloads(function_templates[ft].name, group);
        if (group.size() > 1) {
            declared_template_id declared;
            if (m.template_id && m.template_id.size() > 3)
                declared.id = m.template_id;
            declared.type = type;
            declared.owner = owner_scope;
            declared.cv = cv;
            declared.ref = ref;
            VTRY(chosen, deduce_declared_template(n, group, declared, ft));
            if (declared.id) {
                values.clear();
                owned_array<SyntaxElement> written;
                owned_array<bool> expansion;
                VTRY(wr,
                     written_arguments_of(m.template_id, written, expansion));
                VTRY(ar, explicit_function_arguments(m.template_id, ft, written,
                                                     expansion, values));
            }
        }
    }
    const function_template f = function_templates[ft];
    const entity t = entity_table[f.entity];
    gather_trailing_pack(ft, values);
    /* [temp.deduct.decl]/1: a member function template's cv-qualifiers
       are part of the function type compared (the declarator's are
       refused above) */
    if (!t.has_qualifiers(cv, ref))
        return not_supported_because(n, "temp.deduct.decl",
                                     "a cv-qualified member function template");
    entity_index template_home = t.enclosing;
    while (template_home != owner_scope && template_home &&
           entity_table[template_home].inline_)
        template_home = entity_table[template_home].enclosing;
    /* [namespace.memdef]/3, [temp.friend]/1: an unqualified friend
       template-id names the template unqualified lookup finds, of any
       enclosing scope (friend void f2<>(int); in a namespace's class names
       ::f2) */
    if (friend_of && m.template_id && !m.qualifier && !m.qualified_namespace)
        owner_scope = template_home;
    if (template_home != owner_scope || f.primary)
        return ill_formed(
            n, "the template is a member of another scope or primary", rule);
    /* [temp.deduct.decl]/1: the arguments from the function type */
    owned_array<bool> set;
    auto given = static_cast<uint32_t>(values.size());
    for (uint32_t i = 0; i < f.parameter_count; i++) {
        if (i >= given)
            values.append(template_argument());
        set.append(i < given);
    }
    matching_declaration = true;
    bool deduced_from_declaration =
        deduce_type(t.type, type, values, set, true);
    matching_declaration = false;
    if (!deduced_from_declaration)
        return not_supported_because(n, "temp.deduct.decl",
                                     "the declared type deduces no arguments");
    size_t refusals_before = unsupported.size();
    r = default_template_arguments(n, ft, values, set);
    if (r != analysis_result::well_formed)
        return not_supported_since(n, "temp.deduct.decl",
                                   "default template arguments fail",
                                   refusals_before);
    uint32_t prior = find_instantiation(f.entity, values.data(),
                                        static_cast<uint32_t>(values.size()));
    /* a specialization declared_template_matches made to compare types is
       no use of it: this declaration is its first */
    if (prior && instantiations.at_index(prior - 1).probed) {
        instantiations.at_index(prior - 1).probed = false;
        prior = 0;
    }
    if (prior) {
        const instantiation_record &x =
            instantiations[instantiation_ref::from_number(prior)];
        entity_index e = x.specialization;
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
                     entity_details::InstantiationKind::none))
                return ill_formed(
                    n,
                    "an explicit specialization shall be declared before the "
                    "first use of the specialization that would cause an "
                    "implicit instantiation",
                    "temp.expl.spec");
            if (entity_table[e].inline_ != (s.inline_ || s.constexpr_) ||
                entity_table[e].constexpr_ != s.constexpr_ ||
                !(entity_table[e].type == type))
                return not_supported_because(
                    n, rule,
                    "an explicit specialization redeclared differently");
            entity_table.add_declaration(e, declaration);
            index = prior - 1;
            return analysis_result::well_formed;
        }
        /* [temp.explicit]/7, /11: after an explicit specialization, a
           second definition, or a declaration after the definition */
        if (x.explicit_specialization ||
            entity_table[e].details().explicitly_instantiated ==
                entity_details::InstantiationKind::definition ||
            (extern_ && x.defined))
            return ill_formed(
                n,
                "an explicit instantiation after a specialization, "
                "definition or use",
                rule);
        if (extern_) {
            instantiations[instantiation_ref::from_number(prior)].pending =
                false;
            entity_table.set(entity_table[e],
                             &entity_details::explicitly_instantiated,
                             entity_details::InstantiationKind::declaration);
            entity_table.add_declaration(e, declaration);
            index = prior - 1;
            return analysis_result::well_formed;
        }
    }
    /* clang's "explicit instantiation of undefined function template"; a
       member template may be defined further on, which clang accepts (the
       definition waits for the end of the unit, [temp.point]/7: abseil's
       LogMessage) [impl.clang]; a conversion function template's
       definition is not looked for further on: not yet */
    if (!specialization && !extern_ && !f.definition &&
        (!member_of || conversion))
        return ill_formed(
            n, "an explicit instantiation of an undefined function template",
            rule);
    entity_index e = 0;
    /* (an explicit specialization or an explicit instantiation
       declaration does not instantiate the definition) */
    if (specialization || extern_)
        unevaluated++;
    r = instantiate(n, f.entity, values.data(),
                    static_cast<uint32_t>(values.size()), e);
    if (specialization || extern_)
        unevaluated--;
    if (r != analysis_result::well_formed || !e)
        return not_supported_because(
            n, rule, "the instantiation gave no specialization");
    /* [dcl.spec.auto]/13: a specialization whose return type was deduced
       is declared with the template's placeholder */
    const qualified_type declared_returns =
        entity_table[e].details().declared_returns;
    if (!(entity_table[e].type == type) &&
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
        for (declared_name &x : declared_names)
            if (x.entity == e) {
                x.declaration = declaration;
                x.outermost = n;
                x.id = m.id;
            }
    }
    return analysis_result::well_formed;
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
analysis_result semantic_analysis::class_explicit_instantiation(
    SyntaxRef n, SyntaxRef id, bool extern_, entity_index qualifier,
    GnuFlags visibility)
{
    lookup_result x;
    entity_index named = 0;
    if (!template_id_name(id, x, named, qualifier))
        return not_supported_because(
            n, "temp.explicit",
            "a class instantiation whose template-id is not resolved");
    template_ref ct = class_template_of(named);
    if (!ct) {
        analysis_result refused = not_supported(n, "temp.explicit");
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
       set"; [impl.clang] C++98 is not analysed (clang accepts it there) */
    entity_index home = entity_table[function_templates[ct].entity].enclosing;
    if (!qualifier &&
        !declared_in_scope_of(function_templates[ct].entity, current_scope) &&
        is_namespace(current_scope) && is_namespace(home) &&
        tokens.files.behavior.edition >= standard_edition::cplusplus_11)
        return ill_formed(n,
                          "an explicit instantiation of an unqualified name "
                          "shall appear in the namespace of its template",
                          "temp.explicit");
    if (!qualifier &&
        !declared_in_scope_of(function_templates[ct].entity, current_scope))
        return not_supported_because(
            n, "temp.explicit",
            "a class template instantiation from another scope");
    entity_index t = function_templates[ct].entity;
    /* whether the specialization was named before (/11: a declaration
       after an implicit instantiation is left to clang) */
    size_t uses_before = name_uses.size();
    owned_array<template_argument> arguments;
    size_t refusals_before = unsupported.size();
    analysis_result r = template_id_arguments(id, ct, arguments);
    name_uses.resize(uses_before);
    if (r != analysis_result::well_formed)
        return not_supported_since(
            n, "temp.explicit",
            "a class instantiation whose template arguments fail",
            refusals_before);
    uint32_t prior = find_instantiation(
        t, arguments.data(), static_cast<uint32_t>(arguments.size()));
    type_index type = 0;
    r = template_type(id, qualifier, qualifier != 0, type);
    if (r != analysis_result::well_formed)
        return not_supported_since(
            n, "temp.explicit",
            "a class instantiation whose template-id forms no type",
            refusals_before);
    const struct type &ty = type_table[type];
    if (ty.kind != type::Kind::class_type)
        return not_supported_because(
            n, "temp.explicit",
            "a class instantiation whose template-id names no class type");
    entity_index c = ty.entity;
    /* [temp.explicit]: an explicit instantiation of a class that was
       explicitly specialized, declared only or defined, has no effect
       (clang warns, -Winstantiation-after-specialization) */
    for (size_t k = 0; k < function_templates.size(); k++) {
        const function_template &o = function_templates.at_index(k);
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
        return analysis_result::well_formed;
    }
    return explicitly_instantiate_class(n, c, extern_, prior, visibility);
}

/* [temp.explicit]/10: an explicit instantiation definition of class c
   defines its static data members too; emitted whether used or not
   (lowering walks `declared`, those that are defined) */
void semantic_analysis::explicitly_instantiated_data_members(SyntaxRef n,
                                                             entity_index c)
{
    for (entity_index e{1}; e.index() < entity_table.size(); e++) {
        if (entity_table[e].enclosing != c ||
            entity_table[e].kind != entity::Kind::variable ||
            entity_table[e].nonstatic_member || !entity_table[e].name)
            continue;
        mark_explicit_instantiation(e, false);
        declared_name x;
        x.declaration = n;
        x.outermost = n;
        x.entity = e;
        x.kind = entity::Kind::variable;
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
analysis_result
semantic_analysis::explicitly_instantiate_class(SyntaxRef n, entity_index c,
                                                bool extern_, uint32_t prior,
                                                GnuFlags visibility)
{
    if (!c || entity_table[c].kind != entity::Kind::class_type)
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation of something that is not a class");
    entity_index outer = entity_table[c].enclosing;
    bool member_class = !entity_table[c].instantiation;
    if (member_class) {
        /* (a member class of a class template's specialization) */
        if (!outer || entity_table[outer].kind != entity::Kind::class_type ||
            !entity_table[outer].instantiation)
            return not_supported_because(n, "temp.explicit",
                                         "a member class instantiation not "
                                         "within a class specialization");
        /* [temp.explicit]/2: in a namespace enclosing the template's */
        entity_index home = outer;
        while (home && !is_namespace(home))
            home = entity_table[home].enclosing;
        if (!is_namespace(current_scope) ||
            !namespace_encloses(current_scope, home))
            return not_supported_because(n, "temp.explicit",
                                         "a member class instantiation outside "
                                         "the enclosing namespaces");
        require_complete(outer);
        if (!entity_table[outer].defined || entity_table[outer].union_ ||
            entity_table[outer].details().explicitly_instantiated !=
                entity_details::InstantiationKind::none)
            return not_supported_because(n, "temp.explicit",
                                         "an instantiation of a member class "
                                         "of an unsuitable specialization");
    }
    /* [temp.explicit]/10: an explicit instantiation defines the class */
    require_complete(c);
    const entity &k = entity_table[c];
    /* a definition that failed when the explicit instantiation completed
       it ([temp.inst]/2: a lazy one is defined here first) */
    if (k.instantiation && !member_class) {
        const instantiation_record &done = instantiations[k.instantiation];
        /* (an ill-formed one was reported where the instantiation
           failed) */
        if (done.has_failure && !done.class_ill_formed)
            return not_supported_caused_by(
                n, "temp.explicit",
                "an explicit instantiation of a class whose definition failed",
                done.failure);
    }
    if (!k.defined)
        return ill_formed(n, "an explicit instantiation of an undefined class",
                          "temp.explicit");
    if (k.union_)
        return not_supported_because(n, "temp.explicit",
                                     "an explicit instantiation of a union");
    if (!member_class) {
        entity_index t = instantiations[k.instantiation].template_entity;
        const instantiation_record record = instantiations[k.instantiation];
        /* [temp.expl.spec]: an explicit specialization's class is no
           instantiation */
        if (record.pattern &&
            !function_templates[template_ref::from_number(record.pattern)]
                 .parameter_count)
            return not_supported_because(
                n, "temp.explicit",
                "an explicit instantiation of an explicitly specialized class");
        /* /10's members defined outside the class: one that failed is not
           known to be well-formed for this class */
        for (const template_member_definition &m :
             template_member_definitions) {
            if (m.template_entity != t)
                continue;
            for (const analysed_declaration &a : declarations)
                if (a.node == m.declaration &&
                    a.result != analysis_result::well_formed) {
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
    entity_details::InstantiationKind was =
        entity_table[c].details().explicitly_instantiated;
    if (was == entity_details::InstantiationKind::definition)
        return ill_formed(
            n, "a repeated explicit instantiation definition of a class",
            "temp.explicit");
    mark_explicit_instantiation(c, extern_);
    apply_instantiation_visibility(c, visibility);
    if (!extern_) {
        explicit_instantiation_record(c, n);
        explicitly_instantiated_data_members(n, c);
    }
    return analysis_result::well_formed;
}

/*
 * [temp.explicit]/3: "If the explicit instantiation is for a function or
 * member function, the unqualified-id in the declarator shall be either a
 * template-id or, where all template arguments can be deduced, a
 * template-name or operator-function-id": here a member function of a
 * class template's specialization, S<A>::f(...), defined.
 */
analysis_result semantic_analysis::member_explicit_instantiation(
    SyntaxRef n, SyntaxRef declaration, uint32_t lead, bool extern_,
    bool &of_template)
{
    of_template = false;
    SyntaxTail tail(declaration, lead);
    size_t refusals_before = unsupported.size();
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    entity_index outer = current_scope;
    Qualifiers saved_cv = function_cv;
    RefQualifier saved_ref = function_ref;
    owned_array<parameter_meaning> saved_parameters =
        static_cast<owned_array<parameter_meaning> &&>(function_parameters);
    specified s;
    declarator_meaning m;
    qualified_type type;
    /* (a constructor's or destructor's has none: its type is void's) */
    bool has_specifiers = tail[0].is(syntax_kind::decl_specifier_seq);
    analysis_result r = analysis_result::well_formed;
    if (has_specifiers)
        r = decl_specifier_seq(tail[0], s, false);
    Qualifiers cv = cv_none;
    RefQualifier ref = RefQualifier::none;
    if (r == analysis_result::well_formed) {
        type = s.type;
        if (!has_specifiers)
            type = qualified_type::make(
                type_table.fundamental(fundamental_type::void_), cv_none);
        function_cv = cv_none;
        function_ref = RefQualifier::none;
        function_parameters.clear();
        /* (a member template's template-id) */
        scoped_value<bool> with_arguments(declarator_template_id, true);
        r = declarator(declaration, tail[has_specifiers], type, m);
        cv = function_cv;
        ref = function_ref;
        if (r == analysis_result::well_formed)
            r = misplaced_function_qualifiers(
                declaration, type,
                entity_table[current_scope].kind == entity::Kind::class_type);
    }
    bool defaults = false;
    for (const parameter_meaning &p : function_parameters)
        if (p.default_argument)
            defaults = true;
    current_scope = outer;
    function_cv = saved_cv;
    function_ref = saved_ref;
    function_parameters =
        static_cast<owned_array<parameter_meaning> &&>(saved_parameters);
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    if (r != analysis_result::well_formed)
        return not_supported_since(
            n, "temp.explicit", "a member instantiation whose declarator fails",
            refusals_before);
    if (m.has_id && (m.qualified_namespace || m.template_id)) {
        of_template = true;
        return analysis_result::well_formed;
    }
    if (!m.has_id || !m.qualifier || m.literal_operator || defaults ||
        s.typedef_ || s.static_ || s.extern_ || s.inline_ || s.constexpr_ ||
        ((s.gnu_flags | m.gnu_flags).without(GnuFlag::default_visibility)) ||
        s.aligned || m.aligned || s.section || m.section || m.asm_label)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation with unhandled specifiers or declarator");
    /* a static data member (const B<char>::size_type B<char>::npos) */
    bool variable = type_table[type.unqualified()].kind != type::Kind::function;
    if (variable && !has_specifiers)
        return not_supported_because(
            n, "temp.explicit",
            "a non-function member instantiation without specifiers");
    /* [ext:gnu_attributes] [impl.clang]: visibility("default") on an
       explicit instantiation of a member (libc++'s extern template
       _LIBCPP_EXPORTED_FROM_ABI) is the member's, over its class's */
    gnu_attributes written_lead;
    for (uint32_t i = 0; i < lead; i++) {
        VTRY(a, gnu_attribute_specifier(declaration[i], written_lead));
    }
    GnuFlags member_visibility =
        (s.gnu_flags | m.gnu_flags | written_lead.flags) & gnu_visibility_flags;
    const entity c = entity_table[m.qualifier];
    /* [temp.deduct.decl]: no member function of the declared type, but
       member templates of the name: one of their specializations */
    if (!variable && c.kind == entity::Kind::class_type) {
        entity_index member = explicit_instantiation_target(
            c, m, type, cv, ref, has_specifiers, false);
        entity_index held = 0;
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
            return analysis_result::well_formed;
        }
    }
    /* [temp.explicit]: "shall appear in an enclosing namespace of its
       template" (a qualified name's) */
    bool enclosed = false;
    for (entity_index in = c.enclosing;; in = entity_table[in].enclosing) {
        enclosed = enclosed || in == current_scope;
        if (!in)
            break;
    }
    if (c.kind != entity::Kind::class_type || !c.instantiation ||
        entity_table[c.enclosing].kind == entity::Kind::class_type || !enclosed)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation not of a specialization in an enclosed "
            "namespace");
    const instantiation_record record = instantiations[c.instantiation];
    if (record.pattern &&
        !function_templates[template_ref::from_number(record.pattern)]
             .parameter_count)
        return not_supported_because(
            n, "temp.explicit",
            "a member instantiation of an explicitly specialized class");
    /* the member: one function of the name, of the declared type (the
       definition outside its class, if waiting, made now for a definition:
       [temp.explicit]/10) */
    entity_index f = explicit_instantiation_target(c, m, type, cv, ref,
                                                   has_specifiers, variable);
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
                entity_details::InstantiationKind::definition)
                return not_supported_because(
                    n, "temp.explicit",
                    "a member instantiation declaration after the definition");
            mark_explicit_instantiation(f, true);
            apply_instantiation_visibility(f, member_visibility);
            return analysis_result::well_formed;
        }
        /* [temp.explicit]/10: an explicit instantiation definition of the
           static data member, defined by the template ([temp.inst]/3),
           else clang's "explicit instantiation of undefined static data
           member"; emitted whether used or not (lowering walks
           `declared`) */
        if (!entity_table[f].defined)
            return not_supported_because(n, "temp.explicit",
                                         "a static data member the template "
                                         "does not define");
        mark_explicit_instantiation(f, false);
        apply_instantiation_visibility(f, member_visibility);
        declared_name x;
        x.declaration = declaration;
        x.outermost = n;
        x.entity = f;
        x.kind = entity::Kind::variable;
        x.type = entity_table[f].type;
        x.claimable = false;
        declared_names.append(x);
        return analysis_result::well_formed;
    }
    /* clang's "explicit instantiation of undefined function" (a
       declaration of one is allowed: its definition is another
       translation unit's) */
    if (!extern_ && !entity_table[f].defined)
        return not_supported_because(
            n, "temp.explicit",
            "an explicit instantiation of an undefined member");
    /* (a declaration: whether a use before it was emitted is left to
       clang) */
    entity_details::InstantiationKind was = explicitly_instantiated(f);
    if (was == entity_details::InstantiationKind::definition)
        return not_supported_because(
            n, "temp.explicit",
            "a repeated explicit instantiation definition of a member");
    mark_explicit_instantiation(f, extern_);
    apply_instantiation_visibility(f, member_visibility);
    return analysis_result::well_formed;
}

/* an explicit instantiation's own visibility attribute decides the
   entity's symbol; a later one without leaves it */
void semantic_analysis::apply_instantiation_visibility(entity_index e,
                                                       GnuFlags visibility)
{
    if (!visibility)
        return;
    entity_table[e].gnu_flags -= gnu_visibility_flags;
    entity_table[e].gnu_flags |= visibility;
}

void semantic_analysis::mark_explicit_instantiation(entity_index e,
                                                    bool extern_)
{
    /* [temp.explicit]/10: a member explicitly specialized before is not
       explicitly instantiated; its definition is the specialization's */
    if (entity_table[e].details().explicitly_instantiated ==
        entity_details::InstantiationKind::specialization)
        return;
    if (extern_)
        entity_table.set(entity_table[e],
                         &entity_details::explicitly_instantiated,
                         entity_details::InstantiationKind::declaration);
    else
        entity_table.set(entity_table[e],
                         &entity_details::explicitly_instantiated,
                         entity_details::InstantiationKind::definition);
}

entity_index
semantic_analysis::overload_of_type(entity_index first, qualified_type type,
                                    Qualifiers cv, RefQualifier ref,
                                    bool ignore_exception_specification) const
{
    const struct type &wanted = type_table[type.unqualified()];
    for (entity_index o = first;
         o && entity_table[o].kind == entity::Kind::function;
         o = entity_table[o].details().next_overload) {
        if (!entity_table[o].has_qualifiers(cv, ref))
            continue;
        if (entity_table[o].type == type)
            return o;
        /* [temp.explicit]: clang matches an explicit instantiation's type
           to the member's without the exception specification, which
           libc++'s extern templates leave out of noexcept members */
        const struct type &have =
            type_table[entity_table[o].type.unqualified()];
        if (ignore_exception_specification &&
            have.kind == type::Kind::function &&
            wanted.kind == type::Kind::function &&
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
entity_index semantic_analysis::most_constrained_of_type(entity_index first,
                                                         entity_index match,
                                                         qualified_type type,
                                                         Qualifiers cv,
                                                         RefQualifier ref)
{
    entity_index best{};
    for (entity_index o = first;
         o && entity_table[o].kind == entity::Kind::function;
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
bool semantic_analysis::declared_unknown_bound(entity_index v,
                                               token_index name) const
{
    uint32_t d = entity_table[v].first_declaration;
    if (!d)
        return false;
    SyntaxRef node = entity_table.declaration(d).node;
    if (!node)
        return false;
    uint32_t spelled = tokens.identifier(name);
    token_index end = tree[node.index()].end_token;
    for (token_index t = node.first_token(); t + 2 < end; t++)
        if (tokens[t].kind == token_kind::identifier &&
            tokens.identifier(t) == spelled &&
            tokens[t + 1].kind == token_kind::operator_or_punctuator &&
            tokens[t + 1].op_or_punc ==
                preprocessing_op_or_punc::LEFT_BRACKET &&
            tokens[t + 2].kind == token_kind::operator_or_punctuator &&
            tokens[t + 2].op_or_punc == preprocessing_op_or_punc::RIGHT_BRACKET)
            return true;
    return false;
}

entity_index semantic_analysis::explicit_instantiation_target(
    const entity &c, const declarator_meaning &m, qualified_type type,
    Qualifiers cv, RefQualifier ref, bool has_specifiers, bool variable)
{
    entity_index f = 0;
    if (m.destructor)
        return c.details().destructor;
    if (!has_specifiers && !m.conversion_function) {
        /* a constructor */
        for (entity_index k : constructors_of(c))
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
        if (f && entity_table[f].kind == entity::Kind::variable &&
            entity_table[f].type == type)
            return f;
        return 0;
    }
    f = overload_of_type(f, type, cv, ref, true);
    if (f && entity_table[f].special != entity::SpecialMember::none)
        return 0;
    return f;
}

entity_details::InstantiationKind
semantic_analysis::explicitly_instantiated(entity_index f) const
{
    const entity &x = entity_table[f];
    if (x.kind == entity::Kind::variable)
        return x.details().explicitly_instantiated;
    if (x.kind != entity::Kind::function)
        return entity_details::InstantiationKind::none;
    /* [ext:gnu_attributes] exclude_from_explicit_instantiation: a member
       an explicit instantiation of its class leaves implicit */
    if (x.gnu_flags.has(GnuFlag::exclude_from_explicit_instantiation))
        return entity_details::InstantiationKind::none;
    if (x.details().explicitly_instantiated !=
        entity_details::InstantiationKind::none)
        return x.details().explicitly_instantiated;
    entity_details::InstantiationKind of_class =
        class_explicitly_instantiated(x);
    /* /12: an inline function is still implicitly instantiated */
    if (of_class == entity_details::InstantiationKind::declaration &&
        x.inline_ && tokens.files.behavior.inline_under_explicit_declaration)
        return entity_details::InstantiationKind::none;
    return of_class;
}

entity_details::InstantiationKind
semantic_analysis::class_explicitly_instantiated(const entity &x) const
{
    /* /10: a class's member functions, the special members it declares
       among them (an implicitly-declared one is defined where used,
       [class.default.ctor]/4) */
    if (x.implicit)
        return entity_details::InstantiationKind::none;
    /* /10: a member template is not instantiated with its class, so its
       specializations are implicit ones */
    if (x.instantiation)
        return entity_details::InstantiationKind::none;
    for (entity_index c = x.enclosing;
         c && entity_table[c].kind == entity::Kind::class_type;
         c = entity_table[c].enclosing) {
        /* /10 names the members instantiated from the template: an
           explicitly specialized member class (LLVM's
           InnerAnalysisManagerProxy<...>::Result) is not one, its inline
           members are emitted where they are used */
        if (entity_table[c].details().explicitly_instantiated ==
            entity_details::InstantiationKind::specialization)
            return entity_details::InstantiationKind::none;
        if (entity_table[c].details().explicitly_instantiated !=
            entity_details::InstantiationKind::none)
            return entity_table[c].details().explicitly_instantiated;
        /* /10: nor a member class template, so a member of its
           specialization (R<G>::Add<V>'s constructor under extern
           template struct R<G>) is implicitly instantiated */
        if (entity_table[c].instantiation)
            return entity_details::InstantiationKind::none;
    }
    return entity_details::InstantiationKind::none;
}

} // namespace cplusplus
