/*
 * partial-specialization.cpp: [temp.class.spec] Partial specializations: their
 * declarations (of class and variable templates), and [temp.class.spec.match]
 * which one a specialization uses.
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/*
 * [temp.class.spec]/1 (with [temp.pre]/1's
 * variable templates): template<class T> const bool v<T, void_t<T&>> =
 * true;: a partial specialization of a variable template, recorded as a
 * class template's is (class_specialization_definition): its arguments in
 * terms of its parameters, which instantiate_variable matches
 * (matching_specialization) and whose declaration it analyses with the
 * deduced arguments.
 */
analysis_result semantic_analysis::variable_partial_specialization(
    SyntaxRef n, SyntaxRef declaration, SyntaxRef id, entity_index qualifier)
{
    entity_index outer = current_scope;
    /* [basic.lookup.qual]/3: what follows the qualified-id is looked up in
       the template's namespace */
    if (qualifier)
        outer = qualifier;
    owned_array<SyntaxRef> parameters;
    /* [temp.param]/14: a partial specialization's packs are deduced,
       wherever they are */
    VTRY(r, template_head_parameters(n, parameters, true, true, true, true));
    /* [temp.class.spec]/9: "The template parameter list of a
       specialization shall not contain default template argument values." */
    for (SyntaxRef parameter : parameters)
        if (template_parameter_has_default(parameter))
            return ill_formed(parameter,
                              "default template arguments may not be used in "
                              "partial specializations",
                              "temp.class.spec");
    lookup_result x;
    entity_index named = 0;
    if (qualifier) {
        SyntaxElement template_name = id.simple_template_id().template_name();
        if (!template_name)
            return not_supported_because(
                n, "temp.class.spec",
                "a qualified variable partial specialization with no "
                "template-name");
        if (is_namespace(qualifier))
            x = lookup_in_namespace(qualifier,
                                    tokens.identifier(template_name.token()),
                                    lookup_filter::any);
        else
            x.entity = entity_table.find(
                qualifier, tokens.identifier(template_name.token()));
        named = x.entity;
        if (!named)
            named = x.unknown_entity;
        if (x.ambiguous)
            return not_supported_because(
                n, "temp.class.spec",
                "an ambiguous name of a variable partial specialization");
    } else {
        template_id_name(id, x, named);
    }
    template_ref vt = variable_template_of(named);
    if (!vt)
        return not_supported_because(
            n, "temp.class.spec",
            "a partial specialization naming no variable template");
    const function_template primary = function_templates[vt];
    if (parameters.empty() || function_templates[vt].name != named ||
        entity_table[primary.entity].enclosing != outer)
        return not_supported_because(n, "temp.class.spec",
                                     "a variable partial specialization with "
                                     "no parameters or elsewhere");
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, 0, index, scope,
                                         first));
    owned_array<template_argument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(id, vt, scope, arguments);
    partial_arguments--;
    declaring_specializations--;
    if (r != analysis_result::well_formed)
        return r;
    /* [temp.class.spec]/9.2: a parameter used only in an expression of
       an argument (<I + 5, I * 2>) is not deducible: not judged */
    for (const template_argument &a : arguments) {
        if (a.template_entity &&
            entity_table[a.template_entity].details().expression)
            return not_supported_because(
                n, "temp.class.spec",
                "a partial specialization argument that is an expression");
        if (a.kind != template_argument::kind_t::pack || a.count == UINT32_MAX)
            continue;
        for (uint32_t k = 0; k < a.count; k++) {
            entity_index d = pack_arguments[a.value + k].template_entity;
            if (d && entity_table[d].details().expression)
                return not_supported_because(
                    n, "temp.class.spec",
                    "a partial specialization pack argument containing an "
                    "expression");
        }
    }
    bool dependent = dependent_arguments(arguments);
    bool identity = primary_arguments(n, primary.declaration, arguments, first,
                                      parameters.size());
    /* [temp.class.spec]/9: more specialized than the primary */
    if (!dependent || identity)
        return not_supported_because(
            n, "temp.class.spec",
            "a variable partial specialization not more specialized");
    if (permuted_arguments(n, arguments, first, parameters.size()))
        return ill_formed(n,
                          "variable template partial specialization is not "
                          "more specialized than the primary template",
                          "temp.class.spec");
    /* [temp.class.spec]/1: prior instantiations for other arguments are
       unaffected. If this partial specialization would be selected for a
       prior use, no diagnostic is required. Keep the result cached at that
       use and consider this declaration on subsequent instantiations. */
    function_template record;
    record.entity = primary.entity;
    record.declaration = n;
    record.declarator = declaration;
    record.first_parameter = first;
    record.parameter_count = static_cast<uint32_t>(parameters.size());
    record.is_variable = true;
    record.primary = vt;
    /* [temp.class.spec]/1: an early instantiation did not see it */
    if (primary.entity.index() < prefix_entities)
        later_partial_specialization = true;
    record.first_pattern = static_cast<uint32_t>(template_arguments.size());
    record.pattern_count = static_cast<uint32_t>(arguments.size());
    for (const template_argument &a : arguments)
        template_arguments.append(a);
    function_templates.append(record);
    if (!parameters.empty())
        equivalent_partial_specializations(
            static_cast<uint32_t>(function_templates.size()));
    return analysis_result::well_formed;
}

/*
 * [temp.class.spec]/1 (CWG 1980): a partial specialization
 * equivalent to another of the template (each at least as specialized as
 * the other: their arguments the same but for the names of their
 * parameters, void_t<typename T::a> and void_t<typename T::b> both void)
 * redeclares it, which [impl.clang] clang reports as a redefinition and then
 * uses neither; the template is not used ([temp.over.link]/7: functionally
 * equivalent but not equivalent, no diagnostic required)
 */
void semantic_analysis::equivalent_partial_specializations(uint32_t added)
{
    const function_template a =
        function_templates[template_ref::from_number(added)];
    for (uint32_t k = 0; k < function_templates.size(); k++) {
        const function_template &o = function_templates.at_index(k);
        if (k + 1 == added || o.primary != a.primary || !o.parameter_count)
            continue;
        /* [temp.over.link]/7: the template-heads' constraints equivalent
           too */
        if (!same_constraints(a.declaration, o.declaration))
            continue;
        bool unknown = false;
        ordering_deduction one, other;
        bool forward =
            class_at_least_as_specialized(added, k + 1, unknown, one);
        bool backward =
            class_at_least_as_specialized(k + 1, added, unknown, other);
        /* [ext:clang_trailing_pack_ordering] an ignored expansion on one
           side only orders the two */
        if (forward && backward && !unknown &&
            one.ignored_expansion == other.ignored_expansion)
            function_templates[a.primary].unusable = true;
    }
}

/*
 * [temp.class.spec]/9, [temp.class.order]: whether a partial
 * specialization's arguments are its own parameters, each once, in another
 * order than the primary's (template<class T, class U> struct S<U, T>):
 * deduction succeeds both ways, so it is not more specialized than the
 * primary template (a constrained one may be, [temp.constr.order]).
 */
bool semantic_analysis::permuted_arguments(
    SyntaxRef n, const owned_array<template_argument> &arguments,
    uint32_t first, size_t count)
{
    if (arguments.size() != count || count > 32 || template_head_constrained(n))
        return false;
    uint32_t seen = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (arguments[i].kind == template_argument::kind_t::pack)
            return false;
        bool found = false;
        for (uint32_t j = 0; j < count && !found; j++)
            if (argument_is_parameter(arguments[i],
                                      template_parameter_entities[first + j])) {
                if (seen & (1u << j))
                    return false;
                seen |= 1u << j;
                found = true;
            }
        if (!found)
            return false;
    }
    return true;
}

/*
 * [temp.class.spec]/9: "The specialization shall be more specialized than
 * the primary template": whether partial specialization n's arguments are
 * its parameters (first, count of them) in order, the primary's own,
 * unless n is constrained and the primary is not (/9 Example 1's #2:
 * more constrained, [temp.constr.order]); other cases are
 * [temp.class.order]'s, not analysed.
 */
bool semantic_analysis::primary_arguments(
    SyntaxRef n, SyntaxRef primary,
    const owned_array<template_argument> &arguments, uint32_t first,
    size_t count)
{
    if (arguments.size() != count)
        return false;
    for (uint32_t i = 0; i < count; i++)
        if (!argument_is_parameter(arguments[i],
                                   template_parameter_entities[first + i]))
            return false;
    if (!template_head_constrained(n))
        return true;
    if (!template_head_constrained(primary))
        return false;
    /* [temp.class.spec]/9: a partial specialization with the same
       type-constraints as the primary template plus a requires-clause is
       strictly more constrained than the primary */
    if (head_constraint(n) && !head_constraint(primary)) {
        owned_array<SyntaxRef> spec_params, prim_params;
        if (n.size() && n[0].is(syntax_kind::template_head) && primary.size() &&
            primary[0].is(syntax_kind::template_head) &&
            template_head_list(n[0], spec_params) &&
            template_head_list(primary[0], prim_params) &&
            spec_params.size() == prim_params.size()) {
            bool all_match = true;
            for (size_t i = 0; i < prim_params.size(); i++) {
                template_parameter_parts sp, pp;
                if (!template_parameter_form(spec_params[i], sp) ||
                    !template_parameter_form(prim_params[i], pp)) {
                    all_match = false;
                    break;
                }
                if (pp.constraint &&
                    (!sp.constraint ||
                     !same_tokens(sp.constraint, pp.constraint))) {
                    all_match = false;
                    break;
                }
            }
            if (all_match)
                return false;
        }
    }
    return true;
}

/* whether the class is an explicit specialization of a class template (its
   definition is the template<> one), not an implicit instantiation */
bool semantic_analysis::explicitly_specialized_class(entity_index c) const
{
    uint32_t record = entity_table[c].instantiation.number();
    if (!record)
        return false;
    const instantiation_record &r =
        instantiations[instantiation_ref::from_number(record)];
    return r.specialization == c && r.pattern &&
           !function_templates[template_ref::from_number(r.pattern)]
                .parameter_count;
}

/*
 * [temp.expl.spec]/17: "A member class of a class template may be
 * explicitly specialized for a given implicit instantiation of the class
 * template", template<> struct S<int>::M; or with a class body.  The
 * implicit instantiation of the enclosing specialization has declared the
 * member (its class-specifier analysed again, [temp.inst]/1); the
 * specialization is the member's definition for that specialization only,
 * found as an out-of-class definition of a member class is.  A member the
 * template defines in its class is defined already there: not yet.
 */
bool semantic_analysis::member_class_specialization(SyntaxRef n,
                                                    SyntaxRef specifier,
                                                    analysis_result &result)
{
    SyntaxRef nested;
    token_index id = 0;
    bool defines = specifier.is(syntax_kind::class_specifier);
    if (defines) {
        auto head = class_head_name(specifier[0]);
        if (head.is_node() && head.qualified_class_head_name() &&
            head.size() == 2 &&
            head[0].is(syntax_kind::nested_name_specifier) &&
            head[1].is_token() && head[1].is_identifier()) {
            nested = head[0];
            id = head[1].token();
        }
    } else if (specifier.size() == 3 &&
               specifier[1].is(syntax_kind::nested_name_specifier) &&
               specifier[2].is_token() && specifier[2].is_identifier()) {
        nested = specifier[1];
        id = specifier[2].token();
    }
    if (!nested)
        return false;
    nominated_scope ns;
    analysis_result nr = nested_name_specifier(nested.index()).into(ns);
    if (nr != analysis_result::well_formed) {
        result = nr;
        return true;
    }
    if (!is_class_entity(ns.entity))
        return false;
    uint32_t record = entity_table[ns.entity].instantiation.number();
    if (!record ||
        instantiations[instantiation_ref::from_number(record)].specialization !=
            ns.entity)
        return false;
    /* [temp.expl.spec]/5: the members of an explicitly specialized class
       are defined as a normal class's, without template<> */
    if (explicitly_specialized_class(ns.entity)) {
        result = ill_formed(n,
                            "extraneous 'template<>' in the declaration of "
                            "a member of an explicitly specialized class",
                            "temp.expl.spec");
        return true;
    }
    entity_index member = entity_table.find(ns.entity, tokens.identifier(id));
    if (!member || entity_table[member].kind != entity_kind::class_type ||
        entity_table[member].defined || entity_table[member].instantiation)
        return false;
    /* [temp.explicit]/10: not a member an explicit instantiation of the
       enclosing specialization instantiates */
    entity_table[member].set(&entity_details::explicitly_instantiated,
                             instantiation_kind::specialization);
    if (!defines) {
        result = analysis_result::well_formed;
        return true;
    }
    /* [temp.expl.spec]/17: the specialization is the member's definition
       for this specialization, not the template's, which the implicit
       instantiation had left to define where the class must be complete
       (define_deferred_member_class) */
    for (size_t i = 0; i < deferred_member_classes.size(); i++) {
        if (deferred_member_classes[i].member != member)
            continue;
        deferred_member_classes[i] =
            deferred_member_classes[deferred_member_classes.size() - 1];
        deferred_member_classes.resize(deferred_member_classes.size() - 1);
        break;
    }
    flag_set exempt(explicit_declaration_names, true);
    result = simple_declaration(n[3]);
    return true;
}

/*
 * [temp.expl.spec]/1.7: "A member ... enumeration of a class template"
 * explicitly specialized for an implicit instantiation of the class
 * template, template<> enum A<int>::E : int {...};.  The instantiation
 * declared the member (opaque, its definition not yet instantiated); the
 * specialization defines it for that specialization only, as an
 * out-of-class definition of a member enumeration does.  /7: it shall be
 * declared before the use that would instantiate the member's definition:
 * one defined already is not specialized.
 */
bool semantic_analysis::member_enumeration_specialization(
    SyntaxRef n, SyntaxRef specifier, analysis_result &result)
{
    /* template<> enum class A<int>::E; (an opaque-enum-declaration, its
       parts its own) declares the specialization, its definition to follow
       ([dcl.enum]/3) */
    bool opaque = specifier.is(syntax_kind::opaque_enum_declaration);
    SyntaxElement head = specifier;
    if (!opaque)
        head = specifier[0];
    if (!opaque && !head.is(syntax_kind::enum_head))
        return false;
    SyntaxRef nested;
    token_index id = {};
    for (SyntaxElement part : head.elements())
        if (part.is(syntax_kind::enum_head_name) && part.size() == 2 &&
            part[0].is(syntax_kind::nested_name_specifier) &&
            part[1].is_identifier()) {
            nested = part[0];
            id = part[1].token();
        }
    if (!nested)
        return false;
    nominated_scope ns;
    analysis_result nr = nested_name_specifier(nested.index()).into(ns);
    if (nr != analysis_result::well_formed) {
        result = nr;
        return true;
    }
    if (!is_class_entity(ns.entity))
        return false;
    uint32_t record = entity_table[ns.entity].instantiation.number();
    if (!record ||
        instantiations[instantiation_ref::from_number(record)].specialization !=
            ns.entity)
        return false;
    /* [temp.expl.spec]/5: the members of an explicitly specialized class
       are defined as a normal class's, without template<> */
    if (explicitly_specialized_class(ns.entity)) {
        result = ill_formed(n,
                            "extraneous 'template<>' in the declaration of "
                            "a member of an explicitly specialized class",
                            "temp.expl.spec");
        return true;
    }
    entity_index member = entity_table.find(ns.entity, tokens.identifier(id));
    if (!member || entity_table[member].kind != entity_kind::enumeration)
        return false;
    if (entity_table[member].defined) {
        /* [temp.inst]/3: a scoped member enumeration defined in its class
           template's body is instantiated where it is used, not with the
           class (analysis defines it with the class: whether a use came
           first is not known) */
        /* (one defined out of the class redeclares the one the class
           declared: two declarations) */
        const entity &e = entity_table[member];
        if (as_enumeration(member)->scoped() &&
            e.first_declaration == e.last_declaration) {
            result = not_supported_because(
                n, "temp.inst",
                "an explicit specialization of a scoped member enumeration "
                "its class template defines in the class");
            return true;
        }
        result = ill_formed_at_token(
            id,
            "an explicit specialization shall be declared before the first "
            "use of the specialization that would cause an implicit "
            "instantiation: the member enumeration is defined already",
            "temp.expl.spec");
        return true;
    }
    /* (the template's definition waiting for it, of a scoped one,
       replaced: define_waiting_members) */
    define_waiting_members(ns.entity, id, false);
    if (opaque) {
        /* [dcl.enum]/3: a redeclaration has the same enum-key and
           underlying type (a scoped one's is int unless given) */
        bool scoped = false;
        fundamental_type fixed = fundamental_type::none;
        for (SyntaxElement part : head.elements()) {
            if (part.is(syntax_kind::enum_key)) {
                scoped = true;
                if (fixed == fundamental_type::none)
                    fixed = fundamental_type::int_;
            }
            if (part.is(syntax_kind::enum_base) && part.size() == 2) {
                specified base;
                analysis_result br = decl_specifier_seq(part[1], base, true);
                if (br != analysis_result::well_formed) {
                    result = br;
                    return true;
                }
                fixed = fundamental_of(base.type);
            }
        }
        const EnumProperties &was = as_enumeration(member)->properties();
        if (was.scoped != scoped || !was.fixed_underlying ||
            was.underlying != fixed) {
            result = ill_formed_at_token(id,
                                         "each redeclaration of an "
                                         "enumeration shall have the same "
                                         "enum-key and underlying type",
                                         "dcl.enum");
            return true;
        }
        explicitly_specialized_enumerations.append(member);
        result = analysis_result::well_formed;
        return true;
    }
    flag_set exempt(explicit_declaration_names, true);
    result = simple_declaration(n[3]);
    if (result == analysis_result::well_formed)
        explicitly_specialized_enumerations.append(member);
    return true;
}

/*
 * [temp.class.spec]/1: "A partial specialization of a class template
 * provides an alternative definition of the template that is used instead
 * of the primary definition when the arguments in a specialization match
 * those given in the partial specialization."  [temp.expl.spec]/1: template<>
 * with no parameters, the class of those arguments.  A namespace-scope
 * class's definition whose class-head names the primary template, found by
 * the template-id's name, with arguments in terms of the specialization's
 * parameters; instantiate_class chooses it (matching_specialization).
 */
analysis_result semantic_analysis::class_specialization_definition(
    SyntaxRef n, SyntaxRef specifier, const owned_array<SyntaxRef> &parameters)
{
    const char *rule = "temp.class.spec";
    if (parameters.empty())
        rule = "temp.expl.spec";
    /* [temp.class.spec]/9: no default template argument in a partial
       specialization's template-parameter-list */
    for (SyntaxRef parameter : parameters)
        if (template_parameter_has_default(parameter))
            return ill_formed(parameter,
                              "default template arguments may not be used in "
                              "partial specializations",
                              "temp.class.spec");
    /* [temp.class.spec]/10: "The usual access checking rules do not apply
       to non-dependent names used to specify template arguments of the
       simple-template-id of the partial specialization" (as an explicit
       specialization's, [temp.spec]/6; accessible()) */
    flag_set exempt(explicit_declaration_names, true);
    entity_index outer = current_scope;
    /* [temp.class.spec]/5: a partial specialization of a member class
       template is declared in the member's class (member_template_declaration
       leaves defining_class clear); [temp.expl.spec]'s are not analysed
       there ([temp.expl.spec]/2) */
    bool member = entity_table[outer].kind == entity_kind::class_type;
    if ((!is_namespace(outer) && !(member && !parameters.empty())) ||
        defining_class)
        return not_supported_because(
            n, rule, "a class specialization in this scope or inside a class");
    /* [temp.expl.spec]/17: a member class of a class template
       specialization, template<> struct S<int>::M ... */
    if (parameters.empty() && n.size() == 4 &&
        n[3].is(syntax_kind::simple_declaration)) {
        analysis_result mr = analysis_result::well_formed;
        if (member_class_specialization(n, specifier, mr))
            return mr;
    }
    /* [temp.expl.spec]/1 also declares a specialization without defining
       it: class-key simple-template-id ; (an elaborated-type-specifier),
       whose definition may follow */
    bool defines = specifier.is(syntax_kind::class_specifier);
    /* the specialization's simple-template-id: a name that is a token
       (a plain identifier) is not one */
    auto written = specifier[1];
    if (defines)
        written = class_head_name(specifier[0]);
    bool qualified_head = false;
    /* class-key nested-name-specifier simple-template-id ; */
    SyntaxRef nested_part;
    if (!defines && specifier.size() == 3 &&
        specifier[1].is(syntax_kind::nested_name_specifier) &&
        specifier[2].is(syntax_kind::simple_template_id)) {
        nested_part = specifier[1];
        written = specifier[2];
    } else if (!written.is_node()) {
        return not_supported_because(
            n, rule, "a class specialization head that is not a name");
    } else if (written.qualified_class_head_name() && written.size() == 2 &&
               written[0].is(syntax_kind::nested_name_specifier) &&
               written[1].is(syntax_kind::simple_template_id)) {
        nested_part = written[0];
        written = written[1];
    }
    if (nested_part) {
        nominated_scope ns;
        if (member_partial_class)
            ns.entity = member_partial_class;
        else {
            analysis_result nr =
                nested_name_specifier(nested_part.index()).into(ns);
            if (nr != analysis_result::well_formed)
                return nr;
        }
        if (!is_class_entity(ns.entity) && !is_namespace(ns.entity))
            return not_supported_because(
                n, rule, "a specialization qualified by no class or namespace");
        /* [temp.expl.spec]/2: in a namespace enclosing the primary's */
        if (is_namespace(ns.entity) &&
            !namespace_encloses(current_scope, ns.entity) &&
            !tokens.files.behavior.microsoft_extensions)
            return ill_formed(n,
                              "a specialization shall be declared in a "
                              "namespace enclosing the specialized template's",
                              "temp.expl.spec");
        outer = ns.entity;
        qualified_head = true;
    }
    lookup_result x;
    entity_index named = 0;
    if (qualified_head) {
        if (!written.size() || !written[0].is_token())
            return not_supported_because(n, rule,
                                         "a qualified specialization name that "
                                         "is not a plain template-id");
        x = lookup_qualified(outer, tokens.identifier(written[0].token()),
                             lookup_filter::any);
        if (x.unknown)
            named = x.unknown_entity;
        else
            named = x.entity;
    } else if (!template_id_name(written, x, named)) {
        return not_supported_because(
            n, rule,
            "a class specialization whose template-id is not resolved");
    }
    template_ref ct = class_template_of(named);
    /* [temp.class.spec]/6, [temp.expl.spec]/3: declared where the
       primary template is, by its name (not an injected-class-name) */
    if (!ct) {
        analysis_result refused = not_supported(n, rule);
        SyntaxElement template_name =
            written.simple_template_id().template_name();
        if (qualified_head && written.size() && written[0].is_token())
            template_name = written[0];
        if (template_name)
            template_name_detail(template_name.token(), x, named);
        return refused;
    }
    if (function_templates[ct].name != named)
        return not_supported_because(
            n, rule, "the name is a class template's injected-class-name");
    /* ... or in the namespace its inline namespaces are members of
       ([namespace.memdef]/3, [temp.expl.spec]/2), or in a namespace
       enclosing it ([temp.class.spec]/5: any scope in which the primary
       may be defined; found through a using-directive) */
    if (!declared_in_scope_of(function_templates[ct].entity, outer) &&
        !(is_namespace(outer) &&
          namespace_encloses(
              outer, entity_table[function_templates[ct].entity].enclosing)))
        return not_supported_because(
            n, rule,
            "a specialization of a class template declared in another scope");
    const function_template primary = function_templates[ct];
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY(r, template_parameter_scope(n, parameters, outer, 0, index, scope,
                                     first));
    /* the arguments, in the parameters' scope; what they record for
       claims is the template's */
    owned_array<template_argument> arguments;
    partial_arguments++;
    declaring_specializations++;
    r = template_id_arguments_in(written, ct, scope, arguments);
    partial_arguments--;
    declaring_specializations--;
    if (r != analysis_result::well_formed)
        return r;
    /* [temp.param]/14: a template parameter pack of a partial
       specialization followed by another parameter is ill-formed unless
       that one is deducible from the arguments (clang: "cannot be
       deduced"); a pack expansion that is not the last of a function
       type's parameters or of a specialization's arguments is a
       non-deduced context ([temp.deduct.type]/5.7): not judged */
    for (const template_argument &a : arguments)
        if (a.kind == template_argument::kind_t::type &&
            pack_expansion_not_last(a.type))
            return not_supported_because(
                n, "temp.deduct.type",
                "a partial specialization's argument with a pack expansion "
                "that is not last");
    /* [temp.class.spec]/9.2: a parameter used only in expressions of the
       arguments (<I + 5, I * 2>), a non-deduced context, is not
       deducible: an error when no argument deduces anything */
    {
        bool expressions2 = false, deduces = false;
        for (const template_argument &a : arguments) {
            if (a.template_entity &&
                entity_table[a.template_entity].details().expression)
                expressions2 = true;
            else if (a.template_entity || depends_on_template_parameter(a.type))
                deduces = true;
        }
        if (expressions2 && !deduces)
            return ill_formed(n,
                              "a partial specialization's template parameter "
                              "is used only in non-deduced expressions of "
                              "its arguments, and cannot be deduced",
                              "temp.class.spec");
    }
    bool dependent = dependent_arguments(arguments);
    bool identity = primary_arguments(n, primary.declaration, arguments, first,
                                      parameters.size());
    /* [temp.class.spec]/9: arguments
       that are the primary's own parameters are more specialized when the
       constraints are more constrained than the primary's
       ([temp.constr.order]): template<input_iterator I> struct S<I> after
       template<input_or_output_iterator> struct S.  Both constrained:
       decided below, once the specialization is recorded. */
    /* [temp.class.order]/1: with the same arguments, a non-type parameter
       whose type is more specialized than the primary's (auto* p against
       auto v) makes the specialization more specialized */
    bool specialized_by_type = false;
    if (identity)
        for (size_t i = 0; i < parameters.size() && identity; i++) {
            const entity &mine =
                entity_table[template_parameter_entities[first + i]];
            const entity &theirs = entity_table
                [template_parameter_entities[primary.first_parameter + i]];
            if (mine.kind == entity_kind::none &&
                theirs.kind == entity_kind::none &&
                contains_placeholder(mine.type) &&
                contains_placeholder(theirs.type) &&
                !(mine.type == theirs.type)) {
                identity = false;
                specialized_by_type = true;
            }
        }
    bool constrained_identity = identity && !parameters.empty() &&
                                template_head_constrained(n) &&
                                template_head_constrained(primary.declaration);
    /* a declaration without a definition is not recorded: not judged */
    if (constrained_identity && defines)
        identity = false;
    /* [temp.expl.spec]: no dependent argument; [temp.class.spec]/9: "The
       specialization shall be more specialized than the primary template"
       (primary_arguments) */
    if (parameters.empty() == dependent || identity)
        return not_supported_because(
            n, rule,
            "specialization arguments whose dependence does not fit its head");
    if (!parameters.empty() && !specialized_by_type &&
        permuted_arguments(n, arguments, first, parameters.size()))
        return ill_formed(n,
                          "class template partial specialization is not more "
                          "specialized than the primary template",
                          "temp.class.spec");
    /* [temp.expl.spec]/7, [temp.class.spec]/1: one declared after a
       specialization it would be used for was instantiated makes the
       program ill-formed (no diagnostic required); any instantiation
       before it is not analysed.  One of an explicit specialization is
       that specialization's own (declared, it is defined at its next
       use), never another's.  One named but not defined yet (a
       specialization's head, instantiate_class) is not instantiated */
    /* only an instantiation whose arguments this one matches would have
       used it: [temp.class.spec]/1, [temp.class.spec.match]/2 */
    const record_chains &by_template = instantiations_of_templates();
    for (uint32_t i2 = by_template.first(primary.entity); i2;
         i2 = by_template.after(i2))
        if (const instantiation_record &r2 =
                instantiations[instantiation_ref::from_number(i2)];
            r2.template_entity == primary.entity && r2.specialization &&
            entity_table[r2.specialization].kind == entity_kind::class_type &&
            (entity_table[r2.specialization].defined || r2.defining) &&
            !(r2.pattern &&
              !function_templates[template_ref::from_number(r2.pattern)]
                   .parameter_count) &&
            r2.argument_count == arguments.size()) {
            owned_array<template_argument> d;
            owned_array<bool> set;
            for (size_t i = 0; i < parameters.size(); i++) {
                d.append(template_argument());
                set.append(false);
            }
            bool match = true;
            matching_partial = true;
            for (size_t i = 0; i < arguments.size() && match; i++) {
                const template_argument &y =
                    template_arguments[r2.first_argument + i];
                if (arguments[i].kind == template_argument::kind_t::pack &&
                    y.kind == template_argument::kind_t::pack)
                    match = deduce_pack_argument(arguments[i], y, d, set);
                else
                    match = deduce_argument(arguments[i], y, d, set);
            }
            matching_partial = false;
            if (match && !parameters.empty() && template_head_constrained(n)) {
                /* [temp.class.spec.match]/3: it is used for the instance
                   only if "the deduced template arguments satisfy the
                   associated constraints of the partial specialization":
                   judged on a provisional record of this one */
                bool all_set = true;
                for (size_t i = 0; i < set.size(); i++)
                    all_set = all_set && set[i];
                if (all_set) {
                    function_template provisional;
                    provisional.entity = primary.entity;
                    provisional.declaration = n;
                    provisional.first_parameter = first;
                    provisional.parameter_count =
                        static_cast<uint32_t>(parameters.size());
                    provisional.is_class = true;
                    provisional.primary = ct;
                    function_templates.append(provisional);
                    bool satisfied = true;
                    analysis_result judged = template_constraints_satisfied(
                        template_ref::at(function_templates.size() - 1), d,
                        satisfied);
                    function_templates.truncate(function_templates.size() - 1);
                    if (judged != analysis_result::well_formed)
                        return judged;
                    if (!satisfied)
                        match = false;
                }
            }
            if (match)
                return not_supported_because(n, rule,
                                             "a specialization declared after "
                                             "a matching one was instantiated");
        }
    /* [temp.class.spec]/1: a partial specialization declared only is
       recorded by its definition */
    if (!defines && !parameters.empty())
        return analysis_result::well_formed;
    function_template record;
    record.entity = primary.entity;
    record.declaration = n;
    record.definition = 0;
    if (defines)
        record.definition = specifier;
    record.first_parameter = first;
    record.parameter_count = static_cast<uint32_t>(parameters.size());
    record.is_class = true;
    record.primary = ct;
    record.first_pattern = static_cast<uint32_t>(template_arguments.size());
    record.pattern_count = static_cast<uint32_t>(arguments.size());
    /* a second explicit specialization of the same arguments: a
       redefinition ([basic.def.odr]/1) */
    templates_by_primary.update(
        function_templates,
        [](const function_template &t) { return t.primary; });
    for (uint32_t on = templates_by_primary.first(ct); on;
         on = templates_by_primary.after(on)) {
        function_template &o =
            function_templates[template_ref::from_number(on)];
        if (o.primary != ct || o.parameter_count || !parameters.empty())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < o.pattern_count && same; i++)
            same = template_arguments[o.first_pattern + i] == arguments[i];
        if (!same)
            continue;
        /* [basic.def]/1: declared again, or defined after its
           declaration (the instantiations that named it define it at
           their next use, instantiate_class) */
        if (!defines)
            return analysis_result::well_formed;
        if (o.definition)
            return not_supported_because(
                n, rule, "a redefinition of an explicit specialization");
        o.declaration = n;
        o.definition = specifier;
        return analysis_result::well_formed;
    }
    for (const template_argument &a : arguments)
        template_arguments.append(a);
    function_templates.append(record);
    /* normalization substituting a composite argument (Foo<T&> into
       True<T*>) may fail, which makes it not more specialized
       ([temp.constr.normal]/1): not judged */
    composite_concept_arguments = 0;
    reference_arguments.clear();
    if (constrained_identity && defines &&
        (!more_constrained_specialization(
             static_cast<uint32_t>(function_templates.size()), ct.number()) ||
         composite_concept_arguments))
        return not_supported_because(
            n, rule,
            "a specialization whose arguments are the primary's and whose "
            "constraints are not more constrained");
    if (!parameters.empty())
        equivalent_partial_specializations(
            static_cast<uint32_t>(function_templates.size()));
    if (function_templates.back().entity.index() < prefix_entities)
        later_partial_specialization = true;
    return analysis_result::well_formed;
}

/*
 * [temp.class.spec.match]/1: "When a class template is used in a context
 * that requires an instantiation of the class, it is necessary to
 * determine whether the instantiation is to be generated using the primary
 * template or one of the partial specializations."  /2: "A partial
 * specialization matches a given actual template argument list if the
 * template arguments of the partial specialization can be deduced from the
 * actual template argument list" (exactly: [temp.deduct.type]/1's "make P
 * ... identical to A").  An explicit specialization of the arguments is
 * the specialization itself.  More than one partial specialization
 * matching is /1.2's partial ordering ([temp.class.order],
 * partial-ordering.cpp).
 */
/*
 * [temp.class.spec.match]/2-3 (C++20 [temp.spec.partial.match]): "If the
 * template arguments of a partial specialization cannot be deduced
 * because of the structure of its template-parameter-list and the
 * template-id, the program is ill-formed" ... "the deduced template
 * arguments are substituted into" the specialization's arguments: they
 * shall be valid and the same as the use's.  The specialization's
 * template-id analysed again with its parameters bound to what deduction
 * found; a failure there is no match ([temp.deduct]/8), the arguments
 * that aliases fold kept (void_t<typename T::type> of CWG 1558)
 */
analysis_result semantic_analysis::substitute_specialization(
    uint32_t specialization, const owned_array<template_argument> &deduced,
    const template_argument *arguments, uint32_t count, bool &substituted)
{
    substituted = false;
    const function_template s =
        function_templates[template_ref::from_number(specialization)];
    SyntaxRef id = 0;
    if (s.is_variable) {
        /* [basic.lookup.unqual]/1: the template-id's name is looked up where
           the specialization was declared, a member variable template's in
           its class */
        scoped_value<entity_index> declared_in(
            current_scope, entity_table[s.entity].enclosing);
        /* ... not from the member-specification of a class being defined
           now (a use while a class is instantiated): lookup_unqualified
           would start in that class and not reach the namespace the
           template is in, and no partial specialization would match */
        entity_index class_kept = defining_class;
        if (is_namespace(entity_table[s.entity].enclosing))
            class_kept = 0;
        scoped_value<entity_index> not_in_class(defining_class, class_kept);
        id = variable_specialization_id(s.declarator);
        /* named by a qualified template-id, N::v<args> ([dcl.meaning]/1;
           it was checked where the specialization was declared) */
        if (!id && s.declarator.size() == 3 &&
            s.declarator[1].is(syntax_kind::init_declarator) &&
            s.declarator[1][0].qualified_id() &&
            s.declarator[1][0].qualified_id().size() == 2)
            id = s.declarator[1][0].qualified_id()[1].index();
    } else {
        SyntaxRef head = s.definition[0].index();
        auto written = class_head_name(head);
        id = written.index();
        /* a member class template's partial specialization defined outside
           its class (template<class T> template<class U> struct
           S<T>::X<U*>): the arguments are the last template-id's, S<T> being
           bound where the specialization was declared */
        if (written.qualified_class_head_name() && written.size() == 2 &&
            written[0].is(syntax_kind::nested_name_specifier) &&
            written[1].is(syntax_kind::simple_template_id))
            id = written[1].index();
    }
    entity_index scope = entity_table.make(entity_kind::block_scope, 0,
                                           entity_table[s.entity].enclosing);
    for (uint32_t i = 0; i < s.parameter_count; i++)
        bind_template_argument(
            scope, template_parameter_entities[s.first_parameter + i],
            deduced[i]);
    substitution_mark mark = mark_substitution();
    owned_array<template_argument> again;
    substituting++;
    partial_arguments++;
    declaring_specializations++;
    analysis_result r =
        with_value(lookup_horizon, s.declaration.first_token(), [&] {
            return template_id_arguments_in(id, s.primary, scope, again);
        });
    partial_arguments--;
    declaring_specializations--;
    substituting--;
    if (r == analysis_result::ill_formed && undo_substitution(mark))
        return analysis_result::well_formed;
    if (r != analysis_result::well_formed)
        return r;
    if (again.size() != count)
        return analysis_result::well_formed;
    for (uint32_t i = 0; i < count; i++)
        if (!(again[i] == arguments[i]))
            return analysis_result::well_formed;
    substituted = true;
    return analysis_result::well_formed;
}

bool semantic_analysis::pack_expansion_not_last(qualified_type t,
                                                uint32_t depth) const
{
    if (depth > 8)
        return false;
    const struct type &r = type_table[t.unqualified()];
    if (r.kind == type_kind::function) {
        checked_span<const qualified_type> list =
            type_table.parameters(t.unqualified());
        for (uint32_t i = 0; i < r.parameter_count; i++) {
            if (type_table[list[i].unqualified()].kind ==
                    type_kind::pack_expansion &&
                i + 1 != r.parameter_count)
                return true;
            if (pack_expansion_not_last(list[i], depth + 1))
                return true;
        }
        return pack_expansion_not_last(r.operand, depth + 1);
    }
    if (r.kind == type_kind::pack_expansion)
        return pack_expansion_not_last(r.operand, depth + 1);
    if (r.kind == type_kind::dependent &&
        entity_table[r.entity].instantiation) {
        uint32_t count = specialization_argument_count(r.entity);
        for (uint32_t i = 0; i < count; i++) {
            const template_argument &a =
                specialization_template_argument(r.entity, i);
            if (a.kind == template_argument::kind_t::type &&
                pack_expansion_not_last(a.type, depth + 1))
                return true;
            if (a.kind != template_argument::kind_t::pack)
                continue;
            for (uint32_t k = 0; k < a.count; k++) {
                const template_argument &e = pack_arguments[a.value + k];
                if (e.kind == template_argument::kind_t::pack &&
                    e.count == UINT32_MAX && k + 1 != a.count)
                    return true;
            }
        }
    }
    return false;
}

/* [temp.deduct.type]/8: a partial specialization's argument x against
   the argument y it is matched with, the parameters it names deduced
   into d (set) */
bool semantic_analysis::deduce_argument(const template_argument &x,
                                        const template_argument &y,
                                        owned_array<template_argument> &d,
                                        owned_array<bool> &set)
{
    if (x.kind != y.kind)
        return false;
    if (x.kind == template_argument::kind_t::type)
        return deduce_type(x.type, y.type, d, set, true);
    if (!x.template_entity)
        return x == y;
    /* [temp.deduct.type]/5.5: a value-dependent argument other than a
       parameter's name (is_integral<T>::value) is a non-deduced context:
       the match is the one of the substituted arguments
       (substitute_specialization) */
    if (entity_table[x.template_entity].kind == entity_kind::dependent_value)
        return true;
    /* [temp.deduct.type]/13 (the type of a non-type parameter declared
       with a dependent type, R (*F)(A...)): the parameters of that type
       are deduced from the type of the argument */
    if (x.type.unqualified() && depends_on_template_parameter(x.type) &&
        y.type.unqualified() && !deduce_type(x.type, y.type, d, set, true))
        return false;
    if (!placeholder_type_deduces(x.type, y.type))
        return false;
    if (set[x.value])
        return d[x.value] == y;
    d[x.value] = y;
    set[x.value] = true;
    return true;
}

/* [temp.deduct.type]/13, [temp.class.order]/1: the placeholder types of
   two non-type parameters (auto* p, auto v) deduce from one another by their
   pointers: the type of x from the type of y when y has at least as many
   (auto from auto*, not auto* from auto) */
bool semantic_analysis::placeholder_type_deduces(qualified_type x,
                                                 qualified_type y) const
{
    if (!x.unqualified() || !y.unqualified() || !contains_placeholder(x) ||
        !contains_placeholder(y))
        return true;
    auto depth = [&](qualified_type t) {
        uint32_t levels = 0;
        while (type_table[t.unqualified()].kind == type_kind::pointer) {
            t = type_table[t.unqualified()].operand;
            levels++;
        }
        return levels;
    };
    return depth(y) >= depth(x);
}

/* an element of a pack of arguments that is itself a pack expansion */
bool semantic_analysis::is_expansion_element(const template_argument &a)
{
    return a.kind == template_argument::kind_t::pack && a.count == UINT32_MAX;
}

/* [temp.deduct.type]/9: the elements of a pack argument x (the
   partial specialization's, <I1, In...>) against the elements of y, each
   in turn; an element that is the expansion of the specialization's own
   pack (count UINT32_MAX, its last) takes the rest of y's as its pack */
bool semantic_analysis::deduce_pack_argument(const template_argument &x,
                                             const template_argument &y,
                                             owned_array<template_argument> &d,
                                             owned_array<bool> &set)
{
    for (uint32_t k = 0; k < x.count; k++) {
        const template_argument e = pack_arguments[x.value + k];
        if (is_expansion_element(e)) {
            /* /5.7: a pack expansion not at the end is a non-deduced
               context: not analysed; nor one of a pattern (no position) */
            if (ordering && k + 1 == x.count && e.value == UINT32_MAX) {
                /* partial ordering of two patterns that are not the packs'
                   names: not compared, each taken to match the other's
                   (function_template_order claims no such tie) */
                if (k + 1 != y.count)
                    return false;
                const template_argument &last = pack_arguments[y.value + k];
                return is_expansion_element(last) && last.value == UINT32_MAX;
            }
            if (k + 1 != x.count || e.value == UINT32_MAX) {
                deduction_unknowns++;
                return false;
            }
            if (k > y.count)
                return false;
            owned_array<template_argument> rest;
            for (uint32_t r = k; r < y.count; r++)
                rest.append(pack_arguments[y.value + r]);
            template_argument p = make_pack({rest.data(), rest.size()});
            uint64_t at = e.value;
            if (set[at])
                return d[at] == p;
            d[at] = p;
            set[at] = true;
            return true;
        }
        if (k >= y.count ||
            !deduce_argument(e, pack_arguments[y.value + k], d, set))
            return false;
    }
    if (!ordering)
        return x.count == y.count;
    /* [temp.deduct.type]/9: "During partial ordering, if Ai was originally
       a pack expansion: if P does not contain a template argument
       corresponding to Ai then Ai is ignored" */
    for (uint32_t k = x.count; k < y.count; k++) {
        if (!is_expansion_element(pack_arguments[y.value + k]))
            return false;
        ordering->ignored_expansion = true;
    }
    return true;
}

analysis_result semantic_analysis::matching_specialization(
    SyntaxRef at, template_ref class_template,
    const template_argument *arguments, uint32_t count, uint32_t &pattern,
    owned_array<template_argument> &deduced)
{
    pattern = 0;
    deduced.clear();
    uint32_t matches = 0;
    /* the partial specializations that match, and their deduced
       arguments' place in all */
    owned_array<uint32_t> found, first_deduced;
    owned_array<template_argument> all;
    uint32_t partial_count = 0;
    auto by_primary = [](const function_template &t) { return t.primary; };
    templates_by_primary.update(function_templates, by_primary);
    for (uint32_t n = templates_by_primary.first(class_template); n;
         n = templates_by_primary.after(n))
        partial_count++;
    /* [temp.expl.spec]/1: an explicit specialization of exactly these
       arguments is the class; no partial specialization is matched (its
       arguments may need what these do not have: V8's MachineTypeOf<X>
       beside a partial specialization testing is_base_of<HeapObject, X>,
       X incomplete) */
    for (uint32_t n = templates_by_primary.first(class_template); n;
         n = templates_by_primary.after(n)) {
        const function_template s = function_templates.at_index(n - 1);
        if (s.parameter_count || s.pattern_count != count || s.unusable)
            continue;
        bool same = true;
        for (uint32_t i = 0; i < count && same; i++)
            same = template_arguments[s.first_pattern + i] == arguments[i];
        if (same) {
            pattern = n;
            return analysis_result::well_formed;
        }
    }
    /* (deduction can declare templates: taken in as the walk goes on) */
    for (uint32_t n = templates_by_primary.first(class_template); n;
         templates_by_primary.update(function_templates, by_primary),
                  n = templates_by_primary.after(n)) {
        uint32_t k = n - 1;
        const function_template s = function_templates.at_index(k);
        /* (unusable: [temp.class.spec.mfunc]/2, ignored) */
        if (s.pattern_count != count || s.unusable)
            continue;
        owned_array<template_argument> d;
        owned_array<bool> set;
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            d.append(template_argument());
            set.append(false);
        }
        uint32_t unknowns = deduction_unknowns;
        bool match = true;
        matching_partial = true;
        matching_substituted = true;
        /* [temp.class.order]/1: ordering dependent members involving a
           template template parameter is not yet implemented.  When there
           is no competing partial specialization, substitution alone can
           decide the non-deduced context ([temp.class.spec.match]/2). */
        for (uint32_t i = 0; i < s.parameter_count; i++) {
            entity_index parameter =
                template_parameter_entities[s.first_parameter + i];
            if (!template_template_parameter(parameter))
                continue;
            bool direct = false;
            for (uint32_t j = 0; j < s.pattern_count; j++) {
                const template_argument &a =
                    template_arguments[s.first_pattern + j];
                if (a.kind == template_argument::kind_t::template_name &&
                    a.template_entity == parameter)
                    direct = true;
            }
            if (partial_count > 1 || !direct)
                matching_substituted = false;
        }
        for (uint32_t i = 0; i < count && match; i++) {
            const template_argument x = template_arguments[s.first_pattern + i];
            const template_argument &y = arguments[i];
            if (x.kind == template_argument::kind_t::pack &&
                y.kind == template_argument::kind_t::pack)
                match = deduce_pack_argument(x, y, d, set);
            else
                match = deduce_argument(x, y, d, set);
        }
        matching_partial = false;
        matching_substituted = false;
        if (deduction_unknowns != unknowns)
            return not_supported_because(
                at, "temp.deduct.type",
                "a partial specialization whose deduction is unknown");
        /* [temp.deduct.type]/8: noexcept(B) of a function type in the
           pattern, value-dependent: the type keeps no B to deduce, so a
           mismatch is not known to be one */
        if (!match && value_dependent_noexcept_in(s.declaration, s.definition))
            return not_supported_because(
                at, "temp.deduct.type",
                "a mismatch involving a value-dependent noexcept "
                "specification");
        if (!match)
            continue;
        if (!s.parameter_count) {
            pattern = k + 1;
            deduced.clear();
            return analysis_result::well_formed;
        }
        /* [temp.class.spec.match]/2: a parameter the arguments do not
           determine is not deduced (clang's "can never be used") */
        for (uint32_t i = 0; i < s.parameter_count; i++)
            if (!set[i])
                return not_supported_because(
                    at, "temp.class.spec",
                    "a partial specialization with an undeduced parameter");
        bool substituted = false;
        VTRY(again, substitute_specialization(k + 1, d, arguments, count,
                                              substituted));
        if (!substituted)
            continue;
        /* [temp.class.spec.match]/2: "and the deduced template arguments
           satisfy the associated constraints of the partial
           specialization, if any" */
        bool satisfied = true;
        /* [temp.spec.partial.member]: a member's definition outside a
           constrained partial specialization repeats its template-head;
           with dependent arguments there is nothing to check for
           satisfaction, only that the constraints are equivalent */
        if (declaring_member_head && dependent_arguments(d) &&
            head_constraint(s.declaration)) {
            satisfied = same_constraints(s.declaration, declaring_member_head);
        } else {
            VTRY(c, template_constraints_satisfied(template_ref::at(k), d,
                                                   satisfied));
        }
        if (!satisfied)
            continue;
        matches++;
        found.append(k + 1);
        first_deduced.append(static_cast<uint32_t>(all.size()));
        for (const template_argument &a : d)
            all.append(a);
    }
    if (!matches)
        return analysis_result::well_formed;
    /* [temp.class.spec.match]/1.2: "If more than one matching
       specialization is found, the partial order rules ([temp.class.order])
       are used to determine whether one of the specializations is more
       specialized than the others.  If none of the specializations is more
       specialized than all of the other matching specializations, then the
       use of the class template is ambiguous and the program is
       ill-formed" (the ambiguity, or an order analysis cannot tell:
       unsupported) */
    size_t chosen = found.size();
    for (size_t i = 0; i < found.size() && chosen == found.size(); i++) {
        bool best = true;
        for (size_t j = 0; j < found.size() && best; j++) {
            if (i == j)
                continue;
            bool unknown = false;
            ordering_deduction one, other;
            bool forward =
                class_at_least_as_specialized(found[i], found[j], unknown, one);
            bool backward = class_at_least_as_specialized(found[j], found[i],
                                                          unknown, other);
            if (unknown)
                return not_supported_because(
                    at, "temp.class.order",
                    "partial specializations whose ordering is unknown");
            best = forward;
            if (!forward || !backward)
                continue;
            /* [ext:clang_trailing_pack_ordering] the one whose pack the
               other had nothing for is the less specialized */
            if (one.ignored_expansion != other.ignored_expansion)
                best = other.ignored_expansion;
            else
                /* [temp.func.order]/6.2.2: equivalent arguments, the more
                   constrained is more specialized */
                best = more_constrained_specialization(found[i], found[j]);
        }
        if (best)
            chosen = i;
    }
    if (chosen == found.size())
        return not_supported_because(
            at, "temp.class.order",
            "no most specialized partial specialization");
    pattern = found[chosen];
    deduced.clear();
    for (uint32_t i = 0;
         i <
         function_templates[template_ref::from_number(pattern)].parameter_count;
         i++)
        deduced.append(all[first_deduced[chosen] + i]);
    return analysis_result::well_formed;
}

/* a value-dependent noexcept-specifier (dependent_exception_specifications)
   inside the declaration n, in its template-arguments: one in the
   member-specification of its class-specifier definition (a member
   function's, as less<void>'s operator()) is no part of the pattern
   ([temp.class.spec.match]/2 matches the template argument list) */
bool semantic_analysis::value_dependent_noexcept_in(SyntaxRef n,
                                                    SyntaxRef definition) const
{
    if (!n)
        return false;
    token_index first = n.first_token(), end = n.end_token();
    if (definition && definition.is(syntax_kind::class_specifier) &&
        definition.size() && definition[0].end_token() < end)
        end = definition[0].end_token();
    for (SyntaxRef d : dependent_exception_specifications)
        if (d.first_token() >= first && d.first_token() < end)
            return true;
    return false;
}

} // namespace cplusplus
