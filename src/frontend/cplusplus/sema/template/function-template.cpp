/*
 * function-template.cpp: [temp.fct] Function templates: a function template's
 * declaration and definition, and a template-id naming one's specialization by
 * its value ([temp.names], [over.over]).
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* [class.conv.fct]/6: whether the conversion-type-id of the
   conversion-function-id id has a placeholder type (auto, decltype(auto))
   among its type-specifiers */
static bool conversion_has_placeholder(SyntaxRef id)
{
    if (id.size() != 2 || id[1].is_token())
        return false;
    SyntaxRef seq = id[1];
    if (seq.is(syntax_kind::conversion_type_id))
        seq = seq[0].index();
    for (auto child : seq.elements())
        if (child.is(standard_keyword::auto_) ||
            child.is(syntax_kind::placeholder_type_specifier))
            return true;
    return false;
}

/*
 * A function template's decl-specifier-seq, after the lead GNU attributes
 * of definition (its specializations'), and declarator, in the
 * template-parameters' scope; what they record for claims is the
 * template's, which clang has no claim for.  member_of: a member function
 * template's class, whose cv-qualifier-seq is the member's ([dcl.fct]/6);
 * a constructor template's declarator ([temp.mem]/1) declares no type
 * ([class.ctor]/4), its decl-specifier-seq optional.
 */
analysis_result semantic_analysis::function_template_declarator(
    SyntaxRef definition, uint32_t lead, entity_index member_of,
    entity_index scope, specified &s, declarator_meaning &m,
    qualified_type &type)
{
    bool specifiers = definition[lead].is(syntax_kind::decl_specifier_seq);
    bool constructor =
        member_of &&
        declares_special_member(member_of, definition[lead + specifiers]);
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    scoped_value in_scope(current_scope, scope);
    /* [dcl.spec.auto]/3: a declared return type with a placeholder,
       deduced per specialization (instantiate) */
    placeholder_allowed = true;
    analysis_result r = analysis_result::well_formed;
    if (constructor && specifiers)
        r = constructor_specifiers(definition[lead], s);
    else if (specifiers) {
        /* [class.conv.fct]/2: a conversion function may be explicit */
        SyntaxRef conversion;
        if (member_of)
            conversion = conversion_function_id_of(definition);
        scoped_value allowed(explicit_allowed, explicit_allowed || conversion);
        r = decl_specifier_seq(definition[lead], s, false);
    }
    for (uint32_t i = 0; i < lead && r == analysis_result::well_formed; i++)
        r = gnu_attribute_specifier(definition[i], s);
    if (r == analysis_result::well_formed) {
        type = s.type;
        function_cv = cv_none;
        function_ref = RefQualifier::none;
        function_parameters.clear();
        /* [class.conv.fct]/1: a conversion function template's type is
           its conversion-type-id's, in the template-parameters' scope */
        SyntaxRef conversion;
        if (member_of)
            conversion = conversion_function_id_of(definition);
        if (conversion && s.has_type)
            r = ill_formed(definition[lead],
                           "no return type can be specified for a "
                           "conversion function",
                           "class.conv.fct");
        else if (conversion && conversion_has_placeholder(conversion))
            r = ill_formed(conversion,
                           "a conversion function template shall not have a "
                           "deduced return type",
                           "class.conv.fct");
        else if (conversion)
            r = qualified_conversion_type(definition, conversion, type);
    }
    if (r == analysis_result::well_formed) {
        /* [temp.decls]/1: "A template-id ... shall not be specified in the
           declaration of a primary template declaration" (a function
           template has no partial specialization) */
        SyntaxElement id = definition[lead + specifiers];
        bool function_declarator = false;
        while (id.is_node()) {
            if (id.is(syntax_kind::ptr_declarator) && id.size()) {
                id = id[id.size() - 1];
            } else if (id.is(syntax_kind::declarator,
                             syntax_kind::noptr_declarator) &&
                       id.size()) {
                function_declarator =
                    id.size() >= 2 && id[1].parameters_and_qualifiers();
                id = id[0];
            } else {
                break;
            }
        }
        /* (a static data member's variable template may be partially
           specialized, [temp.class.spec]) */
        if (function_declarator && id.is(syntax_kind::simple_template_id))
            r = ill_formed(id,
                           "a template-id shall not be the name of a primary "
                           "function template's declaration",
                           "temp.decls");
    }
    if (r == analysis_result::well_formed) {
        if (member_of)
            member_template_declarator(1);
        if (constructor)
            r = constructor_template_declarator(
                definition, definition[lead + specifiers], type, m);
        else
            r = declarator(definition, definition[lead + specifiers], type, m);
        if (member_of)
            member_template_declarator(0);
        if (r == analysis_result::well_formed)
            r = misplaced_function_qualifiers(definition, type, member_of != 0);
    }
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    return r;
}

/*
 * [ext:gnu_attributes] a function template's attributes: its
 * specializations' symbols' (given them at instantiation) and the GNU
 * attributes of allowed, one abi_tag; any other is not analysed
 * (subclause).
 */
analysis_result semantic_analysis::function_template_attributes(
    SyntaxRef n, const specified &s, const declarator_meaning &m,
    GnuFlags allowed, const char *subclause, GnuFlags &gnu_flags,
    token_index &abi_tag)
{
    gnu_flags = s.gnu_flags | m.gnu_flags;
    /* [dcl.stc]/1: extern, a storage-class-specifier, names the linkage a
       function template has anyway ([basic.link]/3) */
    if (s.typedef_ || gnu_flags.without(gnu_function_symbol_flags | allowed) ||
        s.aligned || m.aligned || s.section || m.section || m.asm_label ||
        (s.abi_tag && m.abi_tag && s.abi_tag != m.abi_tag))
        return not_supported_because(
            n, subclause,
            "a function template with an unhandled specifier or attribute");
    abi_tag = m.abi_tag;
    if (!abi_tag)
        abi_tag = s.abi_tag;
    return analysis_result::well_formed;
}

/*
 * [temp.fct]/1: "A function template defines an unbounded set of related
 * functions."  One defined at namespace scope with type parameters only
 * (template<class T, typename U> R f(P...) { ... }): its declarator is
 * analysed with each parameter's name a typedef-name of its
 * template-parameter type, which gives the template's function type (what
 * deduction compares a call's arguments with, and what the specialization's
 * name encodes, [abi:mangle.function-type]); its body is analysed per
 * specialization (instantiate).  The template's name stays the one
 * hold_names binds, which a call finds (call, postfix-expression.cpp); any
 * other use of it is [temp.names].
 */
analysis_result
semantic_analysis::function_template_definition(SyntaxRef n,
                                                SyntaxRef definition)
{
    entity_index outer = current_scope;
    owned_array<SyntaxRef> parameters;
    /* [temp.param]/14: a function template's pack may be followed by
       parameters that are deduced or have defaults */
    VTRY(head, template_head_parameters(n, parameters, true, true, true, true));
    /* a function-definition, or a simple-declaration of one declarator
       without an initializer: the template declared, defined later;
       [ext:gnu_attributes] before it, its specializations' */
    bool defines = definition.is(syntax_kind::function_definition);
    uint32_t lead = leading_gnu_attributes(definition);
    SyntaxTail tail(definition, lead);
    /* [dcl.decl]/4: a trailing requires-clause (trailing_constraint),
       where the template-head has none */
    uint32_t trailing = static_cast<bool>(trailing_constraint(n));
    if (trailing && head_constraint(n))
        return not_supported_because(
            n, "temp.constr",
            "a function template with requires-clauses both in head and after");
    if (tail.size() != 3 + trailing ||
        !tail[0].is(syntax_kind::decl_specifier_seq) || tail[1].is_token() ||
        (defines && !tail[2 + trailing].is(syntax_kind::function_body,
                                           syntax_kind::function_try_block)) ||
        (!defines &&
         (!tail[2 + trailing].is(preprocessing_op_or_punc::SEMICOLON) ||
          (!tail[1].is(syntax_kind::noptr_declarator,
                       syntax_kind::ptr_declarator, syntax_kind::declarator)))))
        return not_supported_because(
            n, "temp.fct",
            "a function template declaration of an unhandled form");
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    entity_index lookup_outer = outer;
    if (defining_class)
        lookup_outer = defining_class;
    VTRY(declared, template_parameter_scope(n, parameters, lookup_outer, 0,
                                            index, scope, first));
    specified s;
    declarator_meaning m;
    qualified_type type;
    scoped_value<bool> unchecked(enable_if_template_allowed, true);
    scoped_value<uint32_t> unanalysed(enable_ifs_unanalysed, 0);
    VTRY(r,
         function_template_declarator(definition, lead, 0, scope, s, m, type));
    /* an operator function template (libc++'s byte& operator<<=(byte&,
       _Integer)) or a numeric literal operator template
       (template<char...> operator""_x(), [over.literal]/5) */
    if (!m.has_id || m.qualifier ||
        (m.allocation != allocation_function::none && outer) ||
        function_qualified() ||
        type_table[type.unqualified()].kind != type::Kind::function)
        return not_supported_because(
            n, "temp.fct",
            "a function template declarator of an unhandled form");
    if (m.allocation != allocation_function::none)
        VTRY_SET(r, allocation_template_form(n, m, type, "temp.fct"));
    if (m.literal_operator) {
        entity_index tp = 0;
        if (parameters.size() == 1)
            tp = template_parameter_entities[first];
        bool char_pack =
            tp && template_parameter_is_pack(first) &&
            entity_table[tp].kind == entity::Kind::none &&
            fundamental_of(entity_table[tp].type) == fundamental_type::char_;
        bool class_nttp =
            tp && !template_parameter_is_pack(first) &&
            entity_table[tp].kind == entity::Kind::none &&
            (type_table[entity_table[tp].type.unqualified()].kind ==
                 type::Kind::class_type ||
             type_table[entity_table[tp].type.unqualified()].kind ==
                 type::Kind::placeholder);
        if (parameters.size() != 1 || (!char_pack && !class_nttp) ||
            type_table[type.unqualified()].parameter_count != 0)
            return ill_formed(n,
                              "a literal operator template whose parameter "
                              "list is not allowed",
                              "over.literal");
    }
    if (c_language)
        return ill_formed(n, "a function template with C language linkage",
                          "temp.fct");
    /* [temp.res]/6: the definition's constructs that depend on no
       template parameter, checked here */
    if (defines && !defining_class && is_namespace(outer))
        definition_checks(n, tail[1], tail[2 + trailing], first,
                          static_cast<uint32_t>(parameters.size()));
    GnuFlags gnu_flags;
    token_index abi_tag = 0;
    VTRY_SET(r, function_template_attributes(
                    n, s, m, gnu_inline_flags | GnuFlag::enable_if, "temp.fct",
                    gnu_flags, abi_tag));
    /* [dcl.fct.default]/4: the trailing parameters with a default
       argument */
    uint32_t defaults = 0;
    for (const parameter_meaning &p : function_parameters) {
        /* [temp.arg.explicit]/4: a function parameter pack takes no
           argument; it does not end the defaults before it */
        if (type_table[p.type.unqualified()].kind == type::Kind::pack_expansion)
            continue;
        if (!p.default_argument)
            defaults = 0;
        else
            defaults++;
    }
    /* [temp.variadic]/7: "A pack whose name appears within the pattern of
       a pack expansion is expanded by that pack expansion"; a pack named
       outside one is ill-formed (/7), which the template's own declarator
       does not tell apart from a pattern analysis has no rules for: the
       last parameter's type the only pack expansion, a function parameter
       pack of the template parameter pack (its only one) */
    {
        uint32_t last = static_cast<uint32_t>(parameters.size()) - 1;
        uint32_t packs = 0;
        for (uint32_t i = 0; i < parameters.size(); i++)
            if (template_parameter_is_pack(first + i)) {
                last = i;
                packs++;
            }
        const struct type ft = type_table[type.unqualified()];
        checked_span<const qualified_type> list =
            type_table.parameters(type.unqualified());
        /* [temp.param]/14: "A template parameter pack of a function
           template shall not be followed by another template parameter
           unless that template parameter can be deduced from the
           parameter-type-list": several packs, each named only in pack
           expansions inside the parameters' types (tuple<A...>,
           seq<N...>), no function parameter pack */
        if (packs > 1) {
            for (uint32_t i = 0; i < ft.parameter_count; i++) {
                const struct type pt = type_table[list[i].unqualified()];
                if (pt.kind != type::Kind::pack_expansion)
                    continue;
                /* a function parameter pack among them (index_sequence<I...>,
                   const Args &...): its pattern made of one of the packs */
                bool of_a_pack = false;
                for (uint32_t k = 0; k < parameters.size(); k++)
                    if (template_parameter_is_pack(first + k) &&
                        made_of_template_parameter(type_table, pt.operand,
                                                   entity_table, k))
                        of_a_pack = true;
                if (ft.variadic || !of_a_pack)
                    return not_supported_because(
                        n, "temp.variadic",
                        "a function parameter pack of an unhandled form");
            }
            for (uint32_t i = 0; i < parameters.size(); i++)
                if (template_parameter_is_pack(first + i) &&
                    !pack_only_expanded(
                        entity_table[template_parameter_entities[first + i]]
                            .name,
                        definition[lead].first_token(),
                        definition[lead + 1].end_token()))
                    return not_supported_because(
                        n, "temp.variadic",
                        "several template parameter packs not only used in "
                        "pack expansions");
        }
        bool pack = packs == 1;
        uint32_t pack_name = 0;
        if (pack)
            pack_name =
                entity_table[template_parameter_entities[first + last]].name;
        /* the return type and the parameters' types: the pack named only
           in pack expansions (res<A...>, tuple<A...>&), each name of it
           followed by ... */
        if (pack &&
            made_of_template_parameter(type_table, ft.operand, entity_table,
                                       last) &&
            !pack_only_expanded(pack_name, tail[0].first_token(),
                                tail[0].end_token()))
            return not_supported_because(
                n, "temp.variadic",
                "a pack in the return type not only used in pack expansions");
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            const struct type pt = type_table[list[i].unqualified()];
            if (pt.kind != type::Kind::pack_expansion) {
                if (pack &&
                    made_of_template_parameter(type_table, list[i],
                                               entity_table, last) &&
                    !pack_only_expanded(pack_name, tail[1].first_token(),
                                        tail[1].end_token()))
                    return not_supported_because(
                        n, "temp.variadic",
                        "a pack in a parameter type not only used in pack "
                        "expansions");
                continue;
            }
            if (packs > 1)
                continue;
            if (!pack || ft.variadic ||
                !made_of_template_parameter(type_table, pt.operand,
                                            entity_table, last))
                return not_supported_because(
                    n, "temp.variadic",
                    "a function parameter pack of an unhandled form");
        }
    }
    uint32_t name = tokens.identifier(m.id);
    /* [namespace.memdef]/2, [dcl.meaning]/1: a namespace-qualified
       declarator-id defines a template of that namespace declared before,
       from an enclosing namespace */
    if (m.qualified_namespace) {
        if (!defines || !namespace_encloses(outer, m.namespace_qualifier))
            return not_supported_because(
                n, "namespace.memdef",
                "a qualified function template declaration that is no "
                "definition in an enclosing namespace");
        outer = m.namespace_qualifier;
    }
    /* another declaration of a template declared before
       ([temp.over.link]/6: equivalent template-heads and function types),
       the first's record */
    entity_index prior = entity_table.find(outer, name);
    owned_array<template_ref> group;
    if (prior)
        function_template_overloads(prior, group);
    template_ref earlier;
    for (template_ref g : group) {
        /* [temp.friend]/9: a friend template constrained by an enclosing
           template's parameter redeclares none: it is another template of
           the name, an overload ([temp.over]) */
        if (distinct_friend_template)
            break;
        /* [temp.over.link]/7: "Two function templates are equivalent if
           they are declared in the same scope, have the same name, have
           equivalent template-heads, and have return types, parameter
           lists, and trailing requires-clauses (if any) that are
           equivalent using the rules described above to compare
           expressions involving template parameters"; one that is not is
           another template of the name, an overload ([temp.over]) */
        const function_template f = function_templates[g];
        /* [ext:gnu_attributes] [impl.clang] one with clang's enable_if is
           another template than one without */
        bool same =
            f.gnu_flags.has(GnuFlag::enable_if) ==
                gnu_flags.has(GnuFlag::enable_if) &&
            equivalent_template(f, n, first,
                                static_cast<uint32_t>(parameters.size()), type);
        /* [namespace.udecl]/13: one a using-declaration introduced joins
           the overload set with this one unless they are equivalent */
        if (same && entity_table[f.entity].enclosing != outer)
            return not_supported_because(n, "namespace.udecl",
                                         "a function template equivalent to "
                                         "one from a using-declaration");
        if (same)
            earlier = g;
    }
    if (m.qualified_namespace && !earlier)
        return not_supported_because(
            n, "dcl.meaning",
            "a qualified definition of no function template declared before");
    if (prior && earlier) {
        const function_template f = function_templates[earlier];
        const entity old = entity_table[f.entity];
        if (f.definition && defines)
            /* [basic.def.odr]/1: a second definition */
            return not_supported_because(
                n, "basic.def.odr",
                "a second definition of a function template");
        /* (default arguments of one declaration, which the other's
           declarator the specializations are made from has not; one that
           adds none and defines nothing leaves that declarator) */
        /* (the exception: after friend declarations alone, which name
           none ([dcl.fct.default]/4), the definition's are the template's,
           its declarator the one specializations are made from) */
        bool first_defaults = defaults && defines && f.friend_declaration &&
                              !f.hidden_friend && !f.default_arguments &&
                              !f.definition && !s.friend_;
        bool refused =
            (defaults && !first_defaults) ||
            (f.default_arguments && (f.hidden_friend || f.friend_declaration));
        if (refused)
            return not_supported_because(
                n, "dcl.fct.default",
                "a redeclared function template with default arguments");
        /* (equivalent_template: the same template-head and function
           type) */
        if (old.enclosing != outer || old.constexpr_ != s.constexpr_ ||
            (s.static_ && old.linkage_of_name != entity::Linkage::internal))
            return not_supported_because(
                n, "temp.over.link",
                "a redeclaration with a different scope, constexpr or linkage");
        /* [except.spec]/4 */
        VTRY(compatible,
             compatible_exceptions(
                 m.id, f.entity,
                 resolved_exceptions(m.exceptions, type, gnu_flags)));
        /* different names: the definition's are the ones its body uses
           (instantiate_definition binds the template's own), so a
           definition takes the record's parameters; a declaration leaves
           them ([temp.over.link]/6: names do not matter) */
        bool renamed = false;
        for (uint32_t i = 0; i < f.parameter_count; i++)
            if (entity_table[template_parameter_entities[first + i]].name !=
                entity_table[template_parameter_entities[f.first_parameter + i]]
                    .name)
                renamed = true;
        /* [dcl.inline]/5: an inline declaration after the definition is
           ill-formed; one before it makes the template inline */
        if (s.inline_ && !old.inline_ && f.definition)
            return not_supported_because(n, "dcl.inline",
                                         "an inline redeclaration after a "
                                         "function template's definition");
        if (s.inline_)
            entity_table[f.entity].inline_ = true;
        entity_table.add_declaration(f.entity, n);
        last_function_template = earlier;
        if (first_defaults)
            function_templates[earlier].default_arguments =
                hold_template_defaults(earlier.number());
        /* [temp.param]/10: the default template-arguments of the
           declarations merge */
        if (!(defines && renamed)) {
            VTRY(merged_defaults, redeclared_template_defaults(
                                      n, function_templates[earlier], first,
                                      static_cast<bool>(f.definition), false));
        }
        if (!s.friend_) {
            function_templates[earlier].hidden_friend = false;
            function_templates[earlier].friend_declaration = false;
        }
        if (defines) {
            if (renamed) {
                VTRY(merged,
                     merge_template_defaults(n, f.first_parameter, first,
                                             f.parameter_count, false));
            }
            function_template &record = function_templates[earlier];
            record.declaration = n;
            record.definition = definition;
            record.declarator = definition;
            if (renamed) {
                /* [temp.explicit]/10: an explicit instantiation
                   declaration (extern template) before the definition made
                   specializations whose scope binds the first
                   declaration's parameter names; the definition's names,
                   which its body uses, are bound to the same arguments */
                for (uint32_t k = 0; k < instantiations.size(); k++) {
                    const instantiation_record &x = instantiations.at_index(k);
                    if (x.template_entity != f.entity ||
                        x.argument_count != f.parameter_count)
                        continue;
                    for (uint32_t i = 0; i < x.argument_count; i++)
                        bind_template_argument(
                            x.scope, template_parameter_entities[first + i],
                            template_arguments[x.first_argument + i]);
                }
                record.first_parameter = first;
                entity_table[f.entity].type = type;
            }
            entity_table[f.entity].defined = true;
        }
        return analysis_result::well_formed;
    }
    function_template record = new_template(
        name, outer, n, index, first, static_cast<uint32_t>(parameters.size()));
    record.gnu_flags = gnu_flags;
    record.unanalysed_enable_if = enable_ifs_unanalysed != 0;
    record.enable_if = enable_if_joined(s.enable_if, m.enable_if);
    record.hidden_friend = s.friend_ && defines;
    record.abi_tag = abi_tag;
    record.default_arguments = defaults;
    entity_index t = record.entity;
    entity_table[t].type = type;
    entity_table[t].defined = defines;
    entity_table[t].exceptions =
        resolved_exceptions(m.exceptions, type, gnu_flags);
    entity_table[t].inline_ = s.inline_;
    entity_table[t].constexpr_ = s.constexpr_;
    entity_table[t].immediate = s.consteval_;
    /* [over.oper]: an operator function template's specializations are
       operator functions (named by the operator: [abi:mangling-operator]) */
    entity_table[t].operator_function = m.operator_function;
    entity_table.set(entity_table[t], &entity_details::implemented,
                     m.implemented);
    /* [basic.link]/3.1: a function template declared static has internal
       linkage */
    if (s.static_)
        entity_table[t].linkage_of_name = entity::Linkage::internal;
    if (defines)
        record.definition = definition;
    record.declarator = definition;
    /* the name: hold_names binds a fresh one; one it finds bound already
       declares something else too (an overload, another template), which
       calls of it need [over.match.funcs] for */
    /* the functions of the scope the name denotes ([over.pre]/1), which a
       call of the name weighs against the template's specializations
       ([temp.over]/1): the name is held by an entity of its own, the
       functions kept */
    owned_array<entity_index> functions;
    /* (a scope with a using-directive, an inline namespace's among them,
       or names not known: lookup of the name finds more than the
       scope's own declarations, [namespace.udir]/2, unless no namespace
       the directives nominate declares it or has directives of its own) */
    bool own = !entity_table[outer].unknown_names;
    /* (a nominated namespace's own directives lead on: an inline namespace
       within an inline namespace is no reason by itself, only a namespace
       reached that declares the name or has names not known) */
    /* (the scope's inline namespace set is no reason either:
       [namespace.def]/7 "Members of an inline namespace can be used in most
       respects as though they were members of the enclosing namespace", and
       a call of the name gathers the set's templates and functions,
       function_template_overloads and inline_set_functions) */
    if (own && entity_table[outer].has_using_directive) {
        owned_array<entity_index> reached;
        owned_array<bool> inline_set;
        reached.append(outer);
        inline_set.append(true);
        for (size_t i = 0; own && i < reached.size(); i++) {
            if (!entity_table[reached[i]].has_using_directive)
                continue;
            for (const using_directive_record &u : using_directives) {
                if (u.scope != reached[i])
                    continue;
                bool seen = false;
                for (entity_index r2 : reached)
                    if (r2 == u.nominated)
                        seen = true;
                if (seen)
                    continue;
                const entity &nominated = entity_table[u.nominated];
                bool member = inline_set[i] && nominated.inline_ &&
                              nominated.enclosing == reached[i];
                reached.append(u.nominated);
                inline_set.append(member);
                /* (a nominated namespace that declares the name too is
                   another scope's set, which lookup of a call gathers
                   beside this one: [namespace.udir]/2, [over.match.funcs];
                   LLVM's using namespace sampleprof beside its own
                   operator<< templates) */
                if (nominated.unknown_names)
                    own = false;
            }
        }
    }
    /* [namespace.def]/7: the templates function_template_overloads adds
       from an inline namespace of the scope (or of the scope's enclosing
       namespace) are another scope's declarations, held by that scope's
       name: they join calls of this one by lookup ([namespace.udir]/2), and
       what this declaration does to the scope's own set leaves them */
    owned_array<template_ref> local;
    for (template_ref g : group) {
        bool held_here = false;
        for (entity_index h = prior; h;
             h = entity_table[h].details().using_shadow_of)
            if (function_templates[g].name == h)
                held_here = true;
        if (held_here)
            local.append(g);
    }
    /* [namespace.udecl]/14: a function template may overload a function a
       using-declaration brought into the namespace (<cctype>'s isalnum
       before <locale>'s) */
    bool used_here =
        is_namespace(outer) && entity_table.bound_by_using(outer, name);
    if (prior && local.empty() && own &&
        entity_table[prior].kind == entity::Kind::function &&
        (used_here || (entity_table[prior].enclosing == outer &&
                       !entity_table.bound_by_using(outer, name))) &&
        !entity_table[prior].nonstatic_member) {
        overload_set(prior, functions);
        prior = make_held_name(name, outer);
        entity_table.bind(outer, name, prior);
    }
    size_t before = entity_table.size();
    /* (another function template of the name, group, keeps it: the
       name's templates are overloaded, [temp.over]) */
    /* (an operator function template is followed: operator expressions
       find it, over.match.oper) */
    entity_index held = entity_table.find(outer, name);
    if (!held) {
        held = make_held_name(name, outer);
        entity_table.bind(outer, name, held);
    }
    record.name = held;
    bool overload = (!local.empty() || !functions.empty()) && own &&
                    held == prior &&
                    entity_table[held].kind == entity::Kind::none;
    if (overload)
        for (entity_index f : functions) {
            template_name_function x;
            x.name = held;
            x.function = f;
            template_name_functions.append(x);
        }
    for (template_ref g : local)
        function_templates[g].unusable = !overload;
    if (!overload && (!held || held.index() < before ||
                      entity_table[held].kind != entity::Kind::none)) {
        record.unusable = true;
        for (function_template &other : function_templates)
            if (other.name == held)
                other.unusable = true;
    }
    function_templates.append(record);
    last_function_template = template_ref::at(function_templates.size() - 1);
    if (defaults)
        hold_template_defaults(last_function_template.number());
    return analysis_result::well_formed;
}

/*
 * [temp.names]/1 with [over.over]/2: a template-id naming one function
 * template whose template arguments are all explicit, not called: the one
 * specialization ([temp.arg.explicit]/4: "if all of the template arguments
 * can be deduced or obtained from default template-arguments, they may all
 * be omitted"; here none is), a function the expression names.  Several
 * templates of the name, or arguments left to deduce from a target type,
 * are [over.over]'s.
 */
analysis_result
semantic_analysis::function_template_id_value(SyntaxRef n, template_ref ft,
                                              expression_meaning &m)
{
    token_index name = 0;
    template_ref found = 0;
    bool qualified = false;
    owned_array<template_argument> specified;
    VTRY(parts, template_callee_parts(n, name, found, specified, qualified));
    if (name && name == overload_target_token) {
        /* [over.over]: the specialization template_id_for_target chose */
        overloaded_written.clear();
        overloaded_written_expansion.clear();
        overloaded_written_at = 0;
        size_t uses_before = name_uses.size();
        analysis_result named = named_entity(name, overload_target_choice, m);
        name_uses.resize(uses_before);
        return named;
    }
    for (const template_argument &a : specified)
        if (made_of_template_parameter(type_table, a.type) ||
            a.template_entity || a.kind == template_argument::kind_t::pack)
            return not_supported_because(
                n, "temp.dep",
                "a function template-id with dependent or pack arguments");
    /* ([temp.arg.explicit]/9: the arguments of a pack are one pack, which
       template_candidates makes) */
    bool has_pack = false;
    for (uint32_t i = 0; i < function_templates[ft].parameter_count; i++)
        if (template_parameter_is_pack(function_templates[ft].first_parameter +
                                       i))
            has_pack = true;
    if (found != ft || overloaded_written_at || has_pack ||
        specified.size() != function_templates[ft].parameter_count) {
        /* [over.over]: the templates of the name whose arguments are all
           written or defaulted, less those substitution rejects
           ([temp.deduct]/8): one specialization left is the one named */
        owned_array<SyntaxElement> written;
        owned_array<bool> expansion;
        SyntaxRef written_at = overloaded_written_at;
        for (SyntaxElement a : overloaded_written)
            written.append(a);
        for (bool x : overloaded_written_expansion)
            expansion.append(x);
        /* (the written arguments template_callee_parts kept for a call's
           template_call: no call follows) */
        overloaded_written.clear();
        overloaded_written_expansion.clear();
        overloaded_written_at = 0;
        const char *none = "a function template-id naming no single "
                           "specialization here";
        if (!found)
            return not_supported_because(n, "over.over", none);
        owned_array<template_ref> group;
        function_template_overloads(function_templates[found].name, group);
        for (template_ref g : group)
            if (entity_table[function_templates[g].entity].nonstatic_member)
                return not_supported_because(n, "over.over", none);
        owned_array<overload_candidate> candidates;
        owned_array<uint32_t> first;
        owned_array<template_argument> all;
        qualified_type no_target;
        if (written_at) {
            VTRY(made, template_candidates(n, group, {}, candidates, first, all,
                                           written, written_at, none_value,
                                           expansion, no_target));
        } else {
            VTRY(made, template_candidates(n, group, {}, candidates, first, all,
                                           none_value, 0, specified, none_value,
                                           no_target));
        }
        if (candidates.size() != 1)
            return not_supported_because(n, "over.over", none);
        entity_index chosen = 0;
        VTRY(made,
             instantiate(
                 n, function_templates[candidates[0].template_index].entity,
                 all.data() + first[0],
                 static_cast<uint32_t>(all.size()) - first[0], chosen));
        size_t uses_before = name_uses.size();
        analysis_result named = named_entity(name, chosen, m);
        name_uses.resize(uses_before);
        return named;
    }
    entity_index e = 0;
    VTRY(r, instantiate(n, function_templates[ft].entity, specified.data(),
                        static_cast<uint32_t>(specified.size()), e));
    size_t uses_before = name_uses.size();
    analysis_result named = named_entity(name, e, m);
    name_uses.resize(uses_before);
    return named;
}

uint32_t semantic_analysis::hold_template_defaults(uint32_t template_index)
{
    uint32_t i = 0;
    for (const parameter_meaning &p : function_parameters) {
        if (p.default_argument)
            template_default_arguments.append({.template_index = template_index,
                                               .parameter = i,
                                               .argument = p.default_argument});
        i++;
    }
    uint32_t count = 0;
    for (const template_default_argument &d : template_default_arguments)
        if (d.template_index == template_index)
            count++;
    return count;
}

} // namespace cplusplus
