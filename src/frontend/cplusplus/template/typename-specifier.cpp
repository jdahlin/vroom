/*
 * typename-specifier.cpp: [temp.res] Name resolution.
 *
 *     typename-specifier:
 *         typename nested-name-specifier identifier
 *         typename nested-name-specifier template_opt simple-template-id
 *
 * [temp.res]/2: "A name used in a template declaration or definition and
 * that is dependent on a template-parameter is assumed not to name a type
 * unless the applicable name lookup finds a type name or the name is
 * qualified by the keyword typename."  [temp.names]/4: in a
 * typename-specifier "a < token is always assumed to introduce a
 * template-argument-list".  Which names are assumed to name a type without
 * typename ([temp.res]/4-5) is decided where they are
 * (decl_specifier_facts::implicit_typename, parser::type_id_only).
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

node_index parser::typename_specifier()
{
    size_t mark = begin_node();
    token_index first = position;
    add_token(); /* typename */
    scope_index scope = 0;
    bool known = false;
    node_index qualifier = nested_name_specifier(&scope, &known);
    if (failed())
        return 0;
    if (!qualifier) {
        /* typename before another decl-specifier: Microsoft's extension,
           P9's */
        const implementation_defined_behavior &b = tokens.files.behavior;
        if (b.microsoft_extensions || b.microsoft_compatibility)
            return beyond_this_step();
        return expected("a nested-name-specifier after typename", "temp.res");
    }
    bool template_keyword = accept(standard_keyword::template_);
    if (!at_identifier())
        return expected("an identifier after the nested-name-specifier",
                        "temp.res");
    size_t name_mark = begin_node();
    token_index name_first = position;
    add_token();
    /* a < after a name the parser can look up begins a
       template-argument-list when the name is a template's; after a
       dependent nested-name-specifier clang requires template ([temp.names]
       /4 of C++20; P1787R6 later assumes it) */
    bool arguments = template_keyword;
    /* what a name the parser can look up names: a typedef-name of this
       type names its members too (typedef typename std::list<V> List;) */
    scope_index region = 0;
    if (known)
        names.lookup_qualified(scope, tokens.identifier(name_first), region);
    if (!arguments && at(preprocessing_op_or_punc::LESS)) {
        if (!known)
            return violates("template before a dependent template-name",
                            "temp.names", name_first);
        arguments = is_template_kind(
            names.lookup_qualified(scope, tokens.identifier(name_first)));
    }
    if (arguments && at(preprocessing_op_or_punc::LESS)) {
        template_id_rest(name_mark, name_first,
                         syntax_kind::simple_template_id);
        if (failed())
            return 0;
    } else if (template_keyword) {
        return expected("a simple-template-id after template", "temp.res");
    }
    /* the type is one the parser cannot look into: a dependent one, as far
       as what follows is concerned */
    names.dependent_found++;
    last_type_region = region;
    return finish_node(syntax_kind::typename_specifier, mark, first);
}

/*
 * [temp.res]/3: "A typename-specifier denotes the type or class template
 * denoted by the simple-type-specifier ([dcl.type.simple]) formed by
 * omitting the keyword typename.  The usual qualified name lookup
 * ([basic.lookup.qual]) is used to find the qualified-id even in the
 * presence of typename."  With a dependent nested-name-specifier the name
 * is a member of an unknown specialization ([temp.dep.type]/6), a
 * dependent type (/9), known per specialization, where the declaration is
 * analysed again with the template-parameters' names bound to the
 * arguments.  Otherwise the name found shall be a type ([impl.clang] clang
 * rejects one that is not, at the instantiation; analysis says not supported).
 */
analysis_result semantic_analysis::typename_type(SyntaxRef n, type_index &type,
                                                 uint32_t &cv)
{
    type = 0;
    cv = 0;
    /* a type-requirement ([expr.prim.req.type]) is one with a ';' */
    uint32_t count = n.size();
    if (n.is(syntax_kind::type_requirement))
        count--;
    if (n.is(syntax_kind::type_requirement) && count == 2 &&
        n[1].is(syntax_kind::simple_template_id))
        return template_type(n[1], 0, false, type, cv);
    if (count < 3 || count > 4 || !n[1].is(syntax_kind::nested_name_specifier))
        return not_supported_because(
            n, "temp.res", "a typename-specifier of an unhandled form");
    SyntaxElement last = n[count - 1];
    if (last.is(syntax_kind::simple_template_id)) {
        /* typename nested-name-specifier template_opt simple-template-id:
           [temp.names]/1's template of the class or namespace named (a
           member alias template, a member class template).  Of a
           dependent nested-name-specifier ([temp.res]/5, [temp.names]/5:
           typename T::template X<U>), a dependent type known by how it
           is written; an instantiation looks the template up in the
           substituted class */
        nominated_scope scope;
        VTRY(r, nested_name_specifier(n[1], scope, true));
        if (scope.dependent) {
            if (n.is(syntax_kind::type_requirement)) {
                const struct type &qr = type_table[scope.dependent];
                if (qr.kind == type_kind::class_type) {
                    scope.entity = qr.entity;
                    scope.dependent = 0;
                }
            }
            if (scope.dependent) {
                type = dependent_written_type(n);
                return analysis_result::well_formed;
            }
        }
        if (!scope.entity)
            return not_supported_because(
                n, "temp.res",
                "a typename-specifier whose nested-name-specifier names no "
                "scope");
        return template_type(last, scope.entity, true, type, cv);
    }
    if (count != 3)
        return not_supported_because(
            n, "temp.res",
            "a typename-specifier with extra tokens before its last name");
    if (!n[2].is_identifier())
        return not_supported_because(
            n, "temp.res",
            "a typename-specifier whose last name is not an identifier");
    token_index t = n[2].token();
    uint32_t name = tokens.identifier(t);
    nominated_scope scope;
    VTRY(r, nested_name_specifier(n[1], scope, true));
    if (scope.dependent) {
        type = dependent_member_type(scope.dependent, name);
        return analysis_result::well_formed;
    }
    lookup_result found =
        lookup_qualified(scope.entity, name, lookup_filter::any);
    if (found.ambiguous)
        return ill_formed_at_token(t,
                                   "the use of a name is ill-formed if it "
                                   "does not allow a unique declaration to "
                                   "be chosen from those found in the "
                                   "namespaces",
                                   "namespace.qual");
    entity_index e = found.entity;
    if (!e && !found.unknown) {
        VTRY(m, missing_member(t, scope.entity));
    }
    return named_member_type(n, t, e, "temp.res", type, cv, false,
                             scope.entity);
}

/* [temp.deduct]/11: "Attempting to use a type in a nested-name-specifier
   of a qualified-id when that type does not contain the specified member"
   (a deduction failure): name t not found in class scope, substituting */
analysis_result semantic_analysis::missing_member(token_index t,
                                                  entity_index scope)
{
    if (!substituting || !scope)
        return analysis_result::well_formed;
    /* [basic.lookup.qual]/1: an enumeration may be named before ::, its
       members are its enumerators ([dcl.enum]/10): any other name is not
       found, a substitution failure ([temp.deduct]/8) */
    if (entity_table[scope].kind == entity_kind::enumeration &&
        !entity_table[scope].unknown_names)
        return ill_formed_at_token(t,
                                   "the name shall represent a member of "
                                   "that enumeration",
                                   "basic.lookup.qual");
    if (entity_table[scope].kind != entity_kind::class_type ||
        !entity_table[scope].defined || entity_table[scope].unknown_names)
        return analysis_result::well_formed;
    return ill_formed_at_token(t,
                               "the name shall represent one or more "
                               "members of that class or of one of its "
                               "base classes",
                               "class.qual");
}

/* [temp.dep.type]/9: typename Q::name for a dependent Q; [temp.over.link]
   compares declarations by their types, so the same Q and name give the
   same type */
type_index semantic_analysis::dependent_member_type(type_index qualifier,
                                                    uint32_t name)
{
    return dependent_type(dependent_members, dependent_members_by_operand,
                          entity_kind::dependent_member, name,
                          qualifier.index());
}

/* a dependent type of kind, hash-consed in list on name and value: the
   same for the same parts ([temp.over.link]) */
type_index semantic_analysis::dependent_type(owned_array<entity_index> &list,
                                             record_chains &by_operand,
                                             entity_kind kind, uint32_t name,
                                             uint64_t value)
{
    /* (by_operand indexes list by the low 32 bits of value, the operand's
       type: a scan of all of it was 4% of a V8 TU's analysis, and a chain
       by name is long for type and value) */
    auto operand_of = [this](entity_index e) {
        return static_cast<uint32_t>(entity_table[e].value);
    };
    by_operand.update(list, operand_of);
    for (uint32_t i = by_operand.first(static_cast<uint32_t>(value)); i;
         i = by_operand.after(i)) {
        entity_index e = list[i - 1];
        if (entity_table[e].value == value && entity_table[e].name == name)
            return entity_table[e].type.unqualified();
    }
    entity_index e = entity_table.make(kind, name, 0);
    entity_table[e].value = value;
    entity_table[e].type = qualified_type::make(
        type_table.of_entity(type_kind::dependent, e), cv_none);
    list.append(e);
    return entity_table[e].type.unqualified();
}

} // namespace cplusplus
