/*
 * deduction-guide.cpp: [temp.deduct.guide] Deduction guides: a deduction-
 * guide's declaration and the class template argument deduction candidates it
 * makes ([over.match.class.deduct]).
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/* the parts of a deduction-guide: its template-name (the token before the
   parameters), its parameters-and-qualifiers and its simple-template-id */
struct guide_parts {
    token_index name = 0;
    SyntaxRef parameters = 0, id = 0;
};

static guide_parts guide_parts_of(SyntaxRef guide)
{
    guide_parts p;
    for (uint32_t i = 0; i < guide.size(); i++) {
        SyntaxElement c = guide[i];
        if (c.is(syntax_kind::parameters_and_qualifiers)) {
            p.parameters = c.index();
            p.name = guide[i - 1].token();
        } else if (c.is(syntax_kind::simple_template_id)) {
            p.id = c.index();
        }
    }
    return p;
}

/* [temp.deduct.guide]/1: "Deduction guides are used when a template-name
   appears as a type specifier for a deduced class type" */
analysis_result semantic_analysis::deduction_guide(DeductionGuide n)
{
    guide_parts g = guide_parts_of(n);
    token_index name = g.name;
    SyntaxRef id = g.id;
    /* [temp.deduct.guide]/3: "The template-name shall be the same
       identifier as the template-name of the simple-template-id." */
    if (!id || tokens.identifier(id.first_token()) != tokens.identifier(name))
        return ill_formed_at_token(name,
                                   "the template-name shall be the same "
                                   "identifier as the template-name of the "
                                   "simple-template-id",
                                   "temp.deduct.guide");
    return analysis_result::well_formed;
}

/*
 * [temp.deduct.guide]/1: "Deduction guides are not found by name lookup.
 * Instead, when overload resolution is performed to determine the
 * deduced type of a placeholder for a deduced class type
 * ([over.match.class.deduct]), all reachable deduction guides declared
 * for the class template are considered."  A guide with a template-head
 * is a function template of the guide's parameters returning the
 * simple-template-id's class, kept in function_templates with the class
 * template it is for and bound to no name; deduced_class's overload
 * resolution is among them.  A guide without a template-head, and the
 * implicit guides from the class template's constructors
 * ([over.match.class.deduct]/1.1), are not candidates yet.
 */
analysis_result semantic_analysis::deduction_guide(TemplateDeclaration t,
                                                   DeductionGuide n)
{
    VTRY(named, deduction_guide(n));
    /* a guide whose form is not analysed (a pack) is no
       candidate, as every guide was before: no refusal of its own, which
       would refuse the headers that only declare it */
    size_t unsupported_before = unsupported.size();
    scoped_value in_outer(current_scope);
    analysis_result r = deduction_guide_candidate(t, n);
    if (r == analysis_result::unsupported) {
        unsupported.resize(unsupported_before);
        return analysis_result::well_formed;
    }
    return r;
}

analysis_result
semantic_analysis::deduction_guide_candidate(TemplateDeclaration t,
                                             DeductionGuide n)
{
    entity_index outer = current_scope;
    lookup_result x = lookup_unqualified(
        tokens.identifier(guide_parts_of(n).name), lookup_filter::any);
    template_ref ct = class_template_of(x.unknown_entity);
    /* a template-name of a class template, which the guide's simple-template-id
       names too ([temp.deduct.guide]/3) */
    if (!ct || function_templates[ct].is_alias)
        return not_supported_because(
            t, "temp.deduct.guide",
            "a deduction guide for a name that is no class template");
    owned_array<SyntaxRef> parameters;
    VTRY(head, template_head_parameters(t, parameters, true, true, true, true));
    /* [temp.pre]/1, [temp.constr.decl]: a guide template's requires-clause
       is checked as any function template's, with its candidates */
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY(declared, template_parameter_scope(t, parameters, outer, 0, index,
                                            scope, first));
    qualified_type type;
    analysis_result r = with_value(
        current_scope, scope, [&] { return deduction_guide_type(n, type); });
    if (r != analysis_result::well_formed)
        return r;
    if (index != function_templates.size()) {
        index = static_cast<uint32_t>(function_templates.size());
        for (size_t i = 0; i < parameters.size(); i++) {
            entity_index e = template_parameter_entities[first + i];
            if (entity_table[e].kind != entity::Kind::template_entity)
                entity_table[e].template_record = template_ref::at(index);
        }
    }
    function_template record =
        new_template(tokens.identifier(guide_parts_of(n).name), outer, t, index,
                     first, static_cast<uint32_t>(parameters.size()));
    record.declarator = n;
    record.guide_of = ct;
    entity_table[record.entity].type = type;
    if (!is_namespace(outer))
        entity_table[record.entity].inline_ = true;
    function_templates.append(record);
    return analysis_result::well_formed;
}

/*
 * [temp.deduct.guide]/1: a deduction-guide is a declaration; with no
 * template-head it has no template parameter: a non-template function of the
 * guide's parameters returning the class named, a candidate of deduced_class
 * like a guide template (parameter_count 0), kept the same way.  A form not
 * analysed makes no candidate and no refusal, as for a guide template.
 */
analysis_result semantic_analysis::plain_deduction_guide(DeductionGuide n)
{
    VTRY(named, deduction_guide(n));
    size_t unsupported_before = unsupported.size();
    entity_index outer = current_scope;
    scoped_value in_outer(current_scope);
    analysis_result r = analysis_result::well_formed;
    lookup_result x = lookup_unqualified(
        tokens.identifier(guide_parts_of(n).name), lookup_filter::any);
    template_ref ct = class_template_of(x.unknown_entity);
    if (ct && !function_templates[ct].is_alias) {
        owned_array<SyntaxRef> parameters;
        uint32_t index = 0, first = 0;
        entity_index scope = 0;
        r = template_parameter_scope(n, parameters, outer, 0, index, scope,
                                     first);
        qualified_type type;
        if (r == analysis_result::well_formed)
            r = with_value(current_scope, scope,
                           [&] { return deduction_guide_type(n, type); });
        if (r == analysis_result::well_formed) {
            if (index != function_templates.size())
                index = static_cast<uint32_t>(function_templates.size());
            function_template record =
                new_template(tokens.identifier(guide_parts_of(n).name), outer,
                             n, index, first, 0);
            record.declarator = n;
            record.guide_of = ct;
            entity_table[record.entity].type = type;
            if (!is_namespace(outer))
                entity_table[record.entity].inline_ = true;
            function_templates.append(record);
        }
    }
    if (r == analysis_result::unsupported) {
        unsupported.resize(unsupported_before);
        return analysis_result::well_formed;
    }
    return r;
}

analysis_result semantic_analysis::deduction_guide_type(SyntaxRef guide,
                                                        qualified_type &type)
{
    guide_parts g = guide_parts_of(guide);
    type_index returned = 0;
    VTRY(r, template_type(g.id, 0, false, returned));
    type = qualified_type::make(returned, cv_none);
    function_cv = cv_none;
    function_ref = RefQualifier::none;
    function_parameters.clear();
    return function(g.parameters, type);
}

/*
 * [over.match.class.deduct]/1.1: "For each constructor of the primary class
 * template designated by the template-name, if the template is defined, a
 * function template with the following properties is a guide: The template
 * parameters are the template parameters of C followed by the template
 * parameters (including default template arguments) of the constructor, if
 * any.  The types of the function parameters are those of the constructor.
 * The return type is the simple-template-id naming the template C with its
 * own template parameters as arguments."  Each is kept in function_templates
 * as a deduction guide's record (implicit_guide: its declarator the
 * constructor's parameters-and-qualifiers), once per class template.  A
 * constructor whose parameters are not analysed in the guide's scope (the
 * injected-class-name of the copy constructor) makes no guide.  The class
 * template's pack and template template-parameters make none.
 */
void semantic_analysis::implicit_deduction_guides(template_ref ct)
{
    function_template &rec = function_templates[ct];
    if (rec.guides_made)
        return;
    rec.guides_made = true;
    const function_template c = rec;
    if (!c.definition || !c.definition.is(syntax_kind::class_specifier))
        return;
    for (uint32_t i = 0; i < c.parameter_count; i++)
        if (template_parameter_is_pack(c.first_parameter + i) ||
            entity_table[template_parameter_entities[c.first_parameter + i]]
                    .kind == entity::Kind::template_entity)
            return;
    auto members = c.definition.class_specifier().member_specification();
    for (SyntaxElement mem : members.elements()) {
        size_t unsupported_before = unsupported.size();
        scoped_value in_scope(current_scope);
        scoped_value in_class(defining_class);
        Qualifiers saved_cv = function_cv;
        RefQualifier saved_ref = function_ref;
        owned_array<parameter_meaning> saved_params =
            static_cast<owned_array<parameter_meaning> &&>(function_parameters);
        {
            diagnostics_suppressed_if hush(diagnostics, true);
            (void)implicit_guide_member(ct, mem);
        }
        function_cv = saved_cv;
        function_ref = saved_ref;
        function_parameters =
            static_cast<owned_array<parameter_meaning> &&>(saved_params);
        unsupported.resize(unsupported_before);
    }
}

/*
 * [over.match.class.deduct]/1.1: a guide's parameter types may name the
 * member types of the primary template (value_type): the primary's
 * alias-declarations and typedefs, analysed in the guide's scope.
 */
void semantic_analysis::bind_guide_member_types(SyntaxRef definition,
                                                entity_index scope)
{
    for (SyntaxElement m :
         definition.class_specifier().member_specification().elements()) {
        if (AliasDeclaration ad = m.alias_declaration()) {
            size_t u = unsupported.size();
            (void)alias_declaration(ad);
            unsupported.resize(u);
        } else if (m.is(syntax_kind::member_declaration) && m.size() >= 2 &&
                   m[0].is(syntax_kind::decl_specifier_seq) &&
                   syntax_parser.keyword_of(tokens[m[0].first_token()]) ==
                       standard_keyword::typedef_) {
            /* typedef T name; the declarator alone, or in a list of one */
            SyntaxElement declared_name = m[1];
            if (declared_name.is(syntax_kind::member_declarator_list) &&
                declared_name.size() == 1)
                declared_name = declared_name[0];
            if (!declared_name.is_token() ||
                tokens[declared_name.token()].kind != token_kind::identifier)
                continue;
            size_t u = unsupported.size();
            specified ds;
            if (decl_specifier_seq(m[0].index(), ds, false) ==
                    analysis_result::well_formed &&
                ds.typedef_ && ds.type.unqualified()) {
                uint32_t td_name = tokens.identifier(declared_name.token());
                entity_index td = entity_table.make(entity::Kind::typedef_name,
                                                    td_name, scope);
                entity_table[td].type = ds.type;
                entity_table[td].defined = true;
                entity_table.bind(scope, td_name, td);
            }
            unsupported.resize(u);
        }
    }
}

analysis_result semantic_analysis::implicit_guide_member(template_ref ct,
                                                         SyntaxElement mem)
{
    const function_template c = function_templates[ct];
    uint32_t class_name = entity_table[c.entity].name;
    owned_array<SyntaxRef> parameters;
    for (uint32_t i = 0; i < c.parameter_count; i++)
        parameters.append(template_parameter_nodes[c.first_parameter + i]);
    SyntaxElement decl = mem;
    if (mem.is(syntax_kind::template_declaration)) {
        if (mem.size() != 2 || !mem[0].is(syntax_kind::template_head))
            return analysis_result::unsupported;
        owned_array<SyntaxRef> own;
        if (!template_head_list(mem[0], own))
            return analysis_result::unsupported;
        for (SyntaxRef p : own)
            parameters.append(p);
        decl = mem[1];
    }
    if (!decl.is(syntax_kind::function_definition,
                 syntax_kind::member_declaration))
        return analysis_result::unsupported;
    /* [over.match.class.deduct]/1.1: a guide has its constructor's
       associated constraints, which an implicit guide's record does not
       keep: no guide from a constrained constructor template only
       declared, rather than one that is viable regardless */
    if (mem.is(syntax_kind::template_declaration) &&
        decl.is(syntax_kind::member_declaration) && head_constraint(mem))
        return analysis_result::unsupported;
    uint32_t at = leading_gnu_attributes(decl.index());
    bool is_explicit = false, is_conditional = false;
    if (at < decl.size() && decl[at].is(syntax_kind::decl_specifier_seq)) {
        for (token_index t = decl[at].first_token(); t < decl[at].end_token();
             t++)
            if (SyntaxElement::from_token(t).is(standard_keyword::explicit_)) {
                is_explicit = true;
                if (t + 1 < decl[at].end_token() &&
                    SyntaxElement::from_token(t + 1).is(
                        preprocessing_op_or_punc::LEFT_PARENTHESIS))
                    is_conditional = true;
            }
        at++;
    }
    if (at >= decl.size())
        return analysis_result::unsupported;
    DeclaratorParts ctor(decl[at]);
    if (!ctor.direct || !ctor.id.is_identifier() ||
        tokens.identifier(ctor.id.token()) != class_name || !ctor.parameters())
        return analysis_result::unsupported;
    /* [dcl.fct]/22: an abbreviated constructor template's invented
       template-parameters follow */
    size_t written = parameters.size();
    if (!abbreviated_clause(SyntaxElement(ctor.parameters()), parameters))
        return analysis_result::unsupported;
    bool abbreviated = parameters.size() != written;
    entity_index outer = entity_table[c.entity].enclosing;
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY(declared, template_parameter_scope(c.declaration, parameters, outer, 0,
                                            index, scope, first));
    /* the return type: the class template with its own parameters */
    owned_array<template_argument> own_arguments;
    for (uint32_t i = 0; i < c.parameter_count; i++) {
        entity_index pe = template_parameter_entities[first + i];
        template_argument a;
        if (entity_table[pe].kind == entity::Kind::typedef_name) {
            a.kind = template_argument::kind_t::type;
            a.type = entity_table[pe].type;
        } else {
            a.kind = template_argument::kind_t::value;
            a.type = entity_table[pe].type;
            a.template_entity = pe;
            a.value = i;
        }
        own_arguments.append(a);
    }
    qualified_type type = qualified_type::make(
        dependent_specialization(c.entity, own_arguments), cv_none);
    current_scope = scope;
    defining_class = 0;
    function_cv = cv_none;
    function_ref = RefQualifier::none;
    function_parameters.clear();
    bind_guide_member_types(c.definition, scope);
    VTRY(typed, function(ctor.parameters().index(), type));
    if (index != function_templates.size()) {
        index = static_cast<uint32_t>(function_templates.size());
        for (size_t i = 0; i < parameters.size(); i++) {
            entity_index e = template_parameter_entities[first + i];
            if (entity_table[e].kind != entity::Kind::template_entity)
                entity_table[e].template_record = template_ref::at(index);
        }
    }
    function_template record =
        new_template(class_name, outer, c.declaration, index, first,
                     static_cast<uint32_t>(parameters.size()));
    record.declarator = ctor.parameters().index();
    record.guide_of = ct;
    record.implicit_guide = true;
    record.explicit_guide = is_explicit;
    record.explicit_conditional = is_conditional;
    record.guide_constructor = mem.index();
    record.guide_of_template =
        mem.is(syntax_kind::template_declaration) || abbreviated;
    entity_table[record.entity].type = type;
    if (!is_namespace(outer))
        entity_table[record.entity].inline_ = true;
    function_templates.append(record);
    return analysis_result::well_formed;
}

analysis_result
semantic_analysis::implicit_guide_type(const function_template &ft,
                                       const template_argument *arguments,
                                       SyntaxRef at, qualified_type &type)
{
    template_ref ct = ft.guide_of;
    entity_index c = 0;
    /* [temp.deduct]/8: before the class is instantiated, which declares the
       constructor too and where the same failure would be an error */
    if (guide_parameter_names_no_member(ft, arguments))
        return ill_formed(at,
                          "a parameter type of the deduction guide names no "
                          "member type of its template argument",
                          "temp.deduct");
    VTRY(r, instantiate_class(at, ct, arguments,
                              function_templates[ct].parameter_count, c));
    type = entity_table[c].type;
    function_cv = cv_none;
    function_ref = RefQualifier::none;
    function_parameters.clear();
    scoped_value saved_scope(current_scope);
    /* [over.match.class.deduct]/1.1: the guide is the primary template's
       constructor.  For arguments that choose an explicit or partial
       specialization, that class declares none of the primary's names: the
       guide's own parameter scope stays */
    uint32_t made_by = entity_table[c].instantiation.number();
    bool from_primary =
        !made_by ||
        !instantiations[instantiation_ref::from_number(made_by)].pattern;
    if (!ft.guide_of_template && from_primary)
        current_scope = c;
    else if (!from_primary)
        bind_guide_member_types(function_templates[ft.guide_of].definition,
                                current_scope);
    /* [over.match.class.deduct]/1: a guide has its constructor's template
       parameters, parameter types and class, not its exception
       specification, which may name members of the class */
    forming_guide_type = true;
    analysis_result res = function(ft.declarator, type);
    forming_guide_type = false;
    return res;
}

/*
 * [temp.deduct]/8, /11.4: whether a parameter type of the implicit guide
 * writes typename P::name for a type parameter P whose argument has no
 * member name: not a class, or a complete class where the lookup finds
 * nothing.  (A default argument is no part of the guide's type.)
 */
bool semantic_analysis::guide_parameter_names_no_member(
    const function_template &ft, const template_argument *arguments)
{
    SyntaxElement list(ft.declarator);
    uint32_t depth = 0;
    bool in_default = false;
    for (token_index t = list.first_token(); t + 3 < list.end_token(); t++) {
        const token &x = tokens[t];
        if (x.kind == token_kind::operator_or_punctuator) {
            preprocessing_op_or_punc op =
                preprocessing_op_or_punc_primary(x.op_or_punc);
            if (op == preprocessing_op_or_punc::LEFT_PARENTHESIS)
                depth++;
            else if (op == preprocessing_op_or_punc::RIGHT_PARENTHESIS)
                depth--;
            else if (op == preprocessing_op_or_punc::EQUAL && depth == 1)
                in_default = true;
            else if (op == preprocessing_op_or_punc::COMMA && depth == 1)
                in_default = false;
            continue;
        }
        if (in_default ||
            syntax_parser.keyword_of(x) != standard_keyword::typename_ ||
            tokens[t + 1].kind != token_kind::identifier ||
            tokens[t + 2].kind != token_kind::operator_or_punctuator ||
            preprocessing_op_or_punc_primary(tokens[t + 2].op_or_punc) !=
                preprocessing_op_or_punc::COLON_COLON ||
            tokens[t + 3].kind != token_kind::identifier)
            continue;
        for (uint32_t i = 0; i < ft.parameter_count; i++) {
            entity_index p =
                template_parameter_entities[ft.first_parameter + i];
            if (entity_table[p].name != tokens.identifier(t + 1) ||
                arguments[i].kind != template_argument::kind_t::type)
                continue;
            const struct type &a = type_table[arguments[i].type.unqualified()];
            if (a.kind == type::Kind::fundamental ||
                a.kind == type::Kind::pointer)
                return true;
            if (a.kind != type::Kind::class_type ||
                !entity_table[a.entity].defined)
                continue;
            lookup_result found = lookup_qualified(
                a.entity, tokens.identifier(t + 3), lookup_filter::any);
            if (!found.entity && !found.unknown_entity && !found.ambiguous)
                return true;
        }
    }
    return false;
}

} // namespace cplusplus
