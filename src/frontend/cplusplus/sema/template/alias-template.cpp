/*
 * alias-template.cpp: [temp.alias] Alias templates: an alias template's
 * declaration and the type a specialization of it designates.
 * Split from declared-templates.cpp, which has [temp.pre]'s declarations of
 * templates and what the kinds share.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "../../parser/template/declared-templates.h"

namespace cplusplus
{

/*
 * [temp.alias]/1: "A template-declaration in which the declaration is an
 * alias-declaration declares the identifier to be an alias template.  An
 * alias template is a name for a family of types."  One at namespace
 * scope, not declared before: its defining-type-id is analysed with the
 * template-parameters' types, then per template-id (alias_template_type).
 */
analysis_result
semantic_analysis::alias_template_definition(SyntaxRef n,
                                             AliasDeclaration alias)
{
    entity_index outer = current_scope;
    owned_array<SyntaxRef> parameters;
    VTRY(r, template_head_parameters(n, parameters, true, true, false, true));
    uint32_t name = tokens.identifier(alias.identifier().token());
    if (entity_index prior = entity_table.find(outer, name)) {
        /* a redeclaration of the same tokens (libc++'s __swap_result_t in
           two headers), [ext.clang] as clang accepts it; [temp.alias] has no
           rule for one that differs */
        template_ref same = alias_template_of(prior);
        if (!same || !same_tokens(function_templates[same].declaration, n))
            return not_supported_because(
                n, "temp.alias",
                "a redeclaration of a name as a different alias template");
        entity_table.add_declaration(function_templates[same].entity, n);
        return analysis_result::well_formed;
    }
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, name, index,
                                         scope, first));
    /* [temp.param]/14's rule is a class template's: a default after which
       one is missing is left to clang */
    if (default_missing_after_one(parameters))
        return not_supported_because(n, "temp.param",
                                     "an alias template parameter with no "
                                     "default after a defaulted one");
    size_t unsupported_before = unsupported.size();
    r = with_value(current_scope, scope,
                   [&] { return alias_type(alias).result(); });
    /* a type analysis cannot follow with the parameters unbound (T...
       where the template named takes a parameter before its pack,
       typename Q<T>::template X<U> of a dependent Q): it is analysed with
       each use's arguments (alias_template_type), as it is anyway, and
       judged there.  Not where it names a template that has no declaration
       here and a declaration was not parsed: nothing is claimed about it. */
    if (r == analysis_result::unsupported &&
        !(declaration_not_parsed_seen &&
          unsupported.size() > unsupported_before &&
          !strcmp(unsupported[unsupported_before].subclause, "temp.names"))) {
        unsupported.resize(unsupported_before);
        r = analysis_result::well_formed;
    }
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
    function_template record = new_template(
        name, outer, n, index, first, static_cast<uint32_t>(parameters.size()));
    entity_table[record.entity].defined = true;
    record.definition = alias;
    record.is_alias = true;
    bind_declared(alias.identifier().token(), record.entity);
    hold_template_name(record, name, outer);
    return analysis_result::well_formed;
}

/*
 * [over.match.class.deduct]/3: "When resolving a placeholder for a deduced
 * class type where the template-name names an alias template A, the
 * guides of A are derived from those of the class template that A names"
 * ([dcl.type.class.deduct]/2).  Only the alias whose defining-type-id is a
 * template-id C<P1, ..., Pn> of a class template with the alias's own
 * template-parameters in order is handled (libc++'s __exception_guard):
 * its guides are C's, the deduced type C's specialization, which is what
 * the alias names for those arguments.
 */
template_ref semantic_analysis::forwarded_class_template(template_ref alias)
{
    const function_template ft = function_templates[alias];
    SyntaxRef declaration = ft.definition;
    if (!ft.is_alias || !declaration || declaration.size() < 5)
        return 0;
    /* a constrained alias adds its constraints to each guide
       ([over.match.class.deduct]/3.3): not forwarded */
    if (template_head_constrained(ft.declaration) ||
        head_constraint(ft.declaration))
        return 0;
    SyntaxRef id = 0;
    for (uint32_t i = 0; i < declaration.size(); i++)
        if (declaration[i].is(syntax_kind::defining_type_id))
            id = declaration[i];
    if (!id || id.size() != 1 || id[0].is_token())
        return 0;
    SyntaxRef specifiers = id[0];
    if (specifiers.size() != 1 ||
        !specifiers[0].is(syntax_kind::simple_template_id))
        return 0;
    SyntaxRef target = specifiers[0];
    if (target.size() < 3 || target[0].is(syntax_kind::nested_name_specifier))
        return 0;
    owned_array<SyntaxElement> written;
    owned_array<bool> expansion;
    for (uint32_t i = 2; i + 1 < target.size(); i++) {
        if (target[i].is(preprocessing_op_or_punc::ELLIPSIS))
            return 0;
        if (target[i].is(syntax_kind::template_argument_list)) {
            if (!expansion_list(target[i], written, expansion))
                return 0;
        } else {
            written.append(target[i]);
            expansion.append(false);
        }
    }
    if (written.size() != ft.parameter_count)
        return 0;
    for (uint32_t i = 0; i < written.size(); i++) {
        if (expansion[i])
            return 0;
        SyntaxElement a = written[i];
        token_index at = a.first_token();
        if (a.end_token() != at + 1 ||
            tokens[at].kind != token_kind::identifier ||
            tokens.identifier(at) !=
                entity_table[template_parameter_entities[ft.first_parameter +
                                                         i]]
                    .name)
            return 0;
    }
    scoped_value<entity_index> declared_in(current_scope,
                                           entity_table[ft.entity].enclosing);
    lookup_result x;
    entity_index named = 0;
    if (!template_id_name(target, x, named) || x.ambiguous)
        return 0;
    return class_template_of(named);
}

template_ref semantic_analysis::class_template_for_deduction(entity_index e)
{
    deduction_through_alias = false;
    template_ref ct = class_template_of(e);
    if (ct)
        return ct;
    template_ref alias = alias_template_of(e);
    if (!alias)
        return 0;
    ct = forwarded_class_template(alias);
    deduction_through_alias = static_cast<bool>(ct);
    return ct;
}

/*
 * [temp.alias]/2: "When a template-id refers to the specialization of an
 * alias template, it is equivalent to the associated type obtained by
 * substitution of its template-arguments for the template-parameters in
 * the defining-type-id of the alias template."  The defining-type-id
 * analysed again where each template-parameter's name is its argument
 * (a dependent argument's type a template's own, which deduction then
 * sees through).
 */
analysis_result semantic_analysis::alias_template_type(
    SyntaxRef id, template_ref at, type_index &type, optional<Qualifiers &> cv)
{
    owned_array<template_argument> arguments;
    VTRY(r, template_id_arguments(id, at, arguments));
    return alias_template_specialization(id, at, arguments, type, cv);
}

bool semantic_analysis::alias_template_defaulted(SyntaxRef at,
                                                 entity_index named,
                                                 type_index &type,
                                                 analysis_result &result)
{
    template_ref alias = alias_template_of(named);
    if (!alias)
        return false;
    const function_template ft = function_templates[alias];
    owned_array<template_argument> values;
    owned_array<bool> set;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        template_parameter_parts form;
        if (!template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], form) ||
            !form.has_default || form.pack)
            return false;
        values.append(template_argument());
        set.append(false);
    }
    result = default_template_arguments(at, alias, values, set);
    if (result != analysis_result::well_formed)
        return true;
    result = alias_template_specialization(at, alias, values, type);
    return true;
}

/* the simple-template-id an alias-declaration's defining-type-id is
   (using A = [ns::] X<args>;), 0 for another type-id */
static SyntaxRef alias_template_id(SyntaxRef alias)
{
    SyntaxElement e;
    for (uint32_t i = 0; i < alias.size(); i++)
        if (alias[i].is(syntax_kind::defining_type_id))
            e = alias[i];
    while (e && e.is_node()) {
        SyntaxRef n = e;
        if (n.is(syntax_kind::simple_template_id))
            return n;
        if (n.size() == 1)
            e = n[0];
        else if (n.is(syntax_kind::simple_type_specifier) && n.size() == 2 &&
                 n[0].is(syntax_kind::nested_name_specifier))
            e = n[1];
        else
            return {};
    }
    return {};
}

/* [impl.clang] whether a, an argument of k's template-id, is one clang
   keeps substituted in an alias template's specialization of dependent
   arguments: an expression, not a type-id, that names one of the
   alias's parameters other than by that name alone, parenthesized or not
   (which is its argument): I<N + 1> is I<3 + 1>, Impl<sizeof...(R) != 0>
   names R */
bool semantic_analysis::kept_alias_argument(const KeptAliasArguments &k,
                                            SyntaxElement a)
{
    if (!a || a.is_token() || a.is(syntax_kind::type_id))
        return false;
    SyntaxElement inner = a;
    while (inner.is(syntax_kind::primary_expression) && inner.size() == 3 &&
           inner[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS) &&
           inner[2].is(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        inner = inner[1];
    if (inner.is_token())
        return false;
    for (token_index t = a.first_token(); t < a.end_token(); t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        uint32_t name = tokens.identifier(t);
        for (uint32_t i = 0; i < k.parameter_count; i++)
            if (entity_table[template_parameter_entities[k.first_parameter + i]]
                    .name == name)
                return true;
    }
    return false;
}

/* the arguments of k's template-id, each passed to f until it returns
   true; whether one did */
template <class F> static bool any_alias_argument(SyntaxRef id, F f)
{
    for (uint32_t i = 1; i < id.size(); i++) {
        SyntaxElement c = id[i];
        if (!c.is(syntax_kind::template_argument_list)) {
            if (f(c))
                return true;
            continue;
        }
        SyntaxRef list = c;
        for (uint32_t j = 0; j < list.size(); j++)
            if (f(list[j]))
                return true;
    }
    return false;
}

/* whether written, the template argument being analysed, is one of
   alias_arguments_kept's template-id that is kept (kept_alias_argument) */
bool semantic_analysis::alias_argument_kept(SyntaxElement written)
{
    const KeptAliasArguments k = alias_arguments_kept;
    if (!k.template_id || !written || written.is_token())
        return false;
    return any_alias_argument(k.template_id, [&](SyntaxElement a) {
        return !a.is_token() && a.first_token() == written.first_token() &&
               a.end_token() == written.end_token() &&
               kept_alias_argument(k, written);
    });
}

/* whether any argument of k's template-id is kept (kept_alias_argument) */
bool semantic_analysis::alias_keeps_arguments(const KeptAliasArguments &k)
{
    return any_alias_argument(k.template_id, [&](SyntaxElement a) {
        return kept_alias_argument(k, a);
    });
}

void semantic_analysis::set_alias_mangled_expansion(entity_index e,
                                                    qualified_type t)
{
    for (AliasMangledExpansion &x : alias_mangled_expansions)
        if (x.specialization == e) {
            x.type = t;
            return;
        }
    alias_mangled_expansions.append({.specialization = e, .type = t});
}

qualified_type
semantic_analysis::alias_mangled_expansion_of(entity_index e) const
{
    for (const AliasMangledExpansion &x : alias_mangled_expansions)
        if (x.specialization == e)
            return x.type;
    return {};
}

/* the type alias template function_templates[at] denotes with
   arguments (one per parameter, a pack's as one) */
analysis_result semantic_analysis::alias_template_specialization(
    SyntaxRef id, template_ref at,
    const owned_array<template_argument> &arguments, type_index &type,
    optional<Qualifiers &> cv)
{
    const function_template ft = function_templates[at];
    analysis_result r = analysis_result::well_formed;
    /* an enclosing template's own pack expanded into the alias's pack
       (Numbers... unbound): its elements are not known.  Forwarded whole
       to a pack parameter (libc++'s __invoke_result_t<_Args...>), the
       parameter's name is bound to the enclosing pack itself, so that the
       alias denotes what its type-id with that pack written there would
       ([temp.alias]/2); anything else (__invoke_result_t<_Fn, _Args...>)
       is the dependent template-id itself ([temp.dep.type]/9), analysed
       again with the elements when the enclosing template is
       instantiated ([temp.variadic]/5) */
    owned_array<entity_index> forwarded;
    /* the dependent template-id, whose type-id with the patterns of the
       expansions in its place is only mangled */
    bool opaque = false;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        const template_argument &a = arguments[i];
        entity_index whole = 0;
        if (a.kind == template_argument::kind_t::pack)
            for (uint32_t k = 0; k < a.count; k++) {
                const template_argument &x = pack_arguments[a.value + k];
                if (x.count != UINT32_MAX)
                    continue;
                entity_index parameter =
                    template_parameter_entities[ft.first_parameter + i];
                bool same_non_type =
                    entity_table[x.template_entity].kind ==
                        entity::Kind::none &&
                    entity_table[parameter].kind == entity::Kind::none &&
                    (entity_table[x.template_entity].type ==
                         entity_table[parameter].type ||
                     contains_placeholder(entity_table[parameter].type));
                bool pattern = entity_table[x.template_entity].kind ==
                               entity::Kind::dependent_written;
                if (pattern && a.count == 1 &&
                    template_parameter_is_pack(ft.first_parameter + i))
                    opaque = true;
                else if (a.count != 1 ||
                         !template_parameter_is_pack(ft.first_parameter + i) ||
                         (entity_table[x.template_entity].kind !=
                              entity::Kind::typedef_name &&
                          entity_table[x.template_entity].kind !=
                              entity::Kind::template_entity &&
                          !same_non_type)) {
                    type = dependent_specialization(ft.entity, arguments);
                    return analysis_result::well_formed;
                }
                whole = x.template_entity;
            }
        forwarded.append(whole);
    }
    /* [temp.alias]/2: "when a template-id refers to the specialization of
       an alias template, it is equivalent to the associated type", which
       [temp.names]/7 requires to satisfy the template's associated
       constraints ([temp.constr.decl]/3); of dependent arguments, they
       cannot be checked yet, and the type is the defining-type-id with the
       arguments substituted, itself dependent (clang mangles it so) */
    if (!dependent_arguments(arguments)) {
        bool satisfied = true;
        VTRY_SET(r, template_constraints_satisfied(at, arguments, satisfied));
        /* [impl.clang] clang reports the unsatisfied constraint at the use;
           while a candidate is substituted, a deduction failure */
        if (!satisfied && substituting)
            return analysis_result::ill_formed;
        if (!satisfied)
            return ill_formed(
                id, "an alias template-id whose constraints are not satisfied",
                "temp.names");
    }
    entity_index scope =
        argument_scope(ft.first_parameter, ft.parameter_count, arguments.data(),
                       entity_table[ft.entity].enclosing,
                       {forwarded.data(), forwarded.size()});
    entity_index saved_scope = current_scope;
    size_t entities_before = entity_table.size();
    size_t refusals_before = unsupported.size();
    Analysed<TypedefMeaning> expansion = [&] {
        scoped_value in_scope(current_scope, scope);
        scoped_value horizon(lookup_horizon, horizon_of(ft.declaration));
        scoped_value not_expanding(expanding, false);
        scoped_value<alias_locus> locus(
            substituted_alias, {.scope = scope,
                                .owner = entity_table[ft.entity].enclosing,
                                .first = ft.declaration.first_token()});
        scoped_value<KeptAliasArguments> keep(alias_arguments_kept, {});
        diagnostics_suppressed_if hush(diagnostics, opaque);
        return alias_type(AliasDeclaration(ft.definition));
    }();
    r = expansion.result();
    qualified_type t;
    if (r == analysis_result::well_formed)
        t = expansion.value().type;
    /* [impl.clang] what clang mangles of the specialization of dependent
       arguments: the type-id with the value arguments that name the
       alias's parameters kept (alias_argument_kept), where they are */
    qualified_type mangled;
    KeptAliasArguments kept;
    if (r == analysis_result::well_formed && !opaque && !partial_arguments &&
        dependent_arguments(arguments) &&
        !depends_on_template_parameter(
            qualified_type::make(t.unqualified(), cv_none))) {
        kept.template_id = alias_template_id(ft.definition);
        kept.first_parameter = ft.first_parameter;
        kept.parameter_count = ft.parameter_count;
    }
    if (kept.template_id && alias_keeps_arguments(kept)) {
        size_t refusals = unsupported.size();
        scoped_value in_scope(current_scope, scope);
        scoped_value horizon(lookup_horizon, horizon_of(ft.declaration));
        scoped_value not_expanding(expanding, false);
        scoped_value<alias_locus> locus(
            substituted_alias, {.scope = scope,
                                .owner = entity_table[ft.entity].enclosing,
                                .first = ft.declaration.first_token()});
        scoped_value<KeptAliasArguments> keep(alias_arguments_kept, kept);
        diagnostics_suppressed_if hush(diagnostics, true);
        Analysed<TypedefMeaning> again =
            alias_type(AliasDeclaration(ft.definition));
        if (again.result() == analysis_result::well_formed)
            mangled = again.value().type;
        if (mangled.unqualified() == t.unqualified())
            mangled = qualified_type();
        unsupported.resize(refusals);
    }
    if (opaque) {
        /* [temp.alias]/2: equivalent to the associated type, which
           [impl.clang] clang mangles; where it is not formed here, the
           template-id alone */
        unsupported.resize(refusals_before);
        type = dependent_specialization(ft.entity, arguments);
        if (r == analysis_result::well_formed && !t.cv())
            entity_table.set(entity_table[type_table[type].entity],
                             &entity_details::alias_expansion, t);
        return analysis_result::well_formed;
    }
    /* [impl.clang] a closure type created by substituting an alias template
       belongs to the function that substituted it; a closure type the
       alias only names (an argument, as __decay_t<_Poll>) keeps its
       scope */
    if (r == analysis_result::well_formed &&
        type_table[t.unqualified()].kind == type::Kind::class_type) {
        entity_index c = type_table[t.unqualified()].entity;
        if (entity_table[c].details().lambda && c.index() >= entities_before) {
            entity_index fn = saved_scope;
            while (fn && entity_table[fn].kind != entity::Kind::function)
                fn = entity_table[fn].enclosing;
            if (fn)
                entity_table[c].enclosing = saved_scope;
        }
    }
    /* an argument that makes the type ill-formed: [impl.clang] clang reports it
       at the alias template, with a note at the use; while a candidate is
       substituted, [temp.alias]/3's deduction failure */
    if (r == analysis_result::ill_formed && substituting)
        return r;
    if (r == analysis_result::ill_formed)
        return not_supported_because(id, "temp.alias",
                                     "an alias template whose type-id is "
                                     "ill-formed for these arguments");
    if (r != analysis_result::well_formed)
        return r;
    /* [ext:gnu_attributes] (a template-id has no typedef-name to keep it) */
    if (expansion.value().alignment)
        return not_supported_because(
            id, "ext.gnu", "an alias template with an alignment of its own");
    /* a cv-qualified type (alias<const T>) to a caller that takes its cv;
       the others refuse it rather than drop the cv */
    if (t.cv() && !cv)
        return not_supported_because(
            id, "temp.alias",
            "a cv-qualified alias template specialization in this context");
    /* [temp.alias]/4 (CWG 1558): "when a template-id refers to the
       specialization of an alias template ... any substitution failure in
       the template arguments of the template-id is a substitution failure
       of the instantiation": dependent arguments the type does not keep
       (void_t<typename T::type> is void) are substituted again with each
       instantiation, which a non-dependent type does not record; a
       partial specialization's are (substitute_specialization) */
    if (!partial_arguments &&
        !depends_on_template_parameter(
            qualified_type::make(t.unqualified(), cv_none))) {
        if (dependent_arguments(arguments)) {
            /* the template-id itself, dependent: substituted again with
               each instantiation, where a failure is the deduction's */
            type = dependent_specialization(ft.entity, arguments);
            /* (the type it denotes, which [impl.clang] clang mangles) */
            entity_table.set(entity_table[type_table[type].entity],
                             &entity_details::alias_expansion,
                             qualified_type::make(t.unqualified(), cv_none));
            if (mangled.unqualified())
                set_alias_mangled_expansion(
                    type_table[type].entity,
                    qualified_type::make(mangled.unqualified(), cv_none));
            if (cv)
                cv.value() = t.cv();
            return analysis_result::well_formed;
        }
    }
    type = t.unqualified();
    if (cv)
        cv.value() = t.cv();
    return analysis_result::well_formed;
}

} // namespace cplusplus
