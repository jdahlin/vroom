/*
 * instantiation.cpp: an instantiation as a recorded unit
 * (doc/PLAN-cxx-sema.md 3.5).
 *
 * [temp.inst]/2: "the class template specialization is implicitly
 * instantiated when the specialization is referenced in a context that
 * requires a completely-defined object type".  Each instantiation is to be
 * recorded with its key (the template and its arguments) and everything it
 * read from outside itself (lookups, overload sets, the specializations
 * visible): semantic_analysis::instantiations and instantiation_inputs.
 * vccd's instantiation cache, a later step, checks that record before it
 * reuses a result.  No template is instantiated yet.
 */
#include <array>
#include <algorithm>
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"
#include "../parser/template/declared-templates.h"
#include "frontend/cplusplus/c-headers.h"
#include "common/span.h"
#include "port/cpu.h"

namespace cplusplus
{

/*
 * [temp.inst]/5: "Unless a function template specialization is a declared
 * specialization, the function template specialization is implicitly
 * instantiated when the specialization is referenced in a context that
 * requires a function definition to exist or if the existence of the
 * definition affects the semantics of the program."  A call names a
 * specialization: its declaration is instantiated there (the
 * template's declarator analysed again in a scope where each
 * template-parameter's name is a typedef-name of its argument, which
 * declare() makes a function of the template's scope without binding its
 * name, declare_specialization).  Its definition, unless the call is in an
 * unevaluated operand or a default argument: at once for a constexpr
 * template, which a constant expression may evaluate; else after the
 * translation unit's declarations ([temp.point]/7), [impl.clang] as clang does.
 * Not yet the rules of [temp.res]/8 (two-phase lookup): the definition's names
 * are looked up again (lookup_horizon).
 */
analysis_result
semantic_analysis::instantiate(SyntaxRef at, entity_index template_entity,
                               const template_argument *arguments,
                               uint32_t count, entity_index &specialization)
{
    /* this specialization is a candidate's; what substituting its
       signature instantiates is not */
    bool candidate = collecting_candidates;
    scoped_value<bool> nested(collecting_candidates, false);
    specialization = 0;
    const entity t = entity_table[template_entity];
    if (t.kind != entity::Kind::template_entity || !t.template_record)
        return not_supported_because(at, "temp.inst",
                                     "an instantiation of an entity that is no "
                                     "template with a recorded pattern");
    const function_template ft = function_templates[t.template_record];
    if (count != ft.parameter_count)
        return not_supported_because(at, "temp.inst",
                                     "an instantiation with a different number "
                                     "of arguments than template parameters");
    bool needed = !unevaluated;
    uint32_t index = 0;
    uint32_t prior = find_instantiation(template_entity, arguments, count);
    if (prior)
        index = prior - 1;
    if (!prior) {
        /* [temp.inst]/17: the limit on the total depth of recursive
           instantiations, here of declarations ([implimits]/2), each
           level C++ stack frames of analysis */
        if (signature_depth >= 256)
            return not_supported_because(
                at, "temp.inst",
                "function template declarations instantiated 256 deep");
        scoped_value<unsigned> deeper(signature_depth, signature_depth + 1);
        index = record_instantiation(ft, arguments, count);
        /* the declaration: the declarator, where its types are the
           arguments' */
        auto d_syntax = ft.declarator;
        uint32_t d_skip = leading_gnu_attributes(ft.declarator);
        entity_index saved_scope = current_scope;
        Qualifiers saved_cv = function_cv;
        RefQualifier saved_ref = function_ref;
        owned_array<parameter_meaning> saved_parameters =
            static_cast<owned_array<parameter_meaning> &&>(function_parameters);
        size_t expressions_before = expressions.size();
        size_t uses_before = name_uses.size();
        current_scope = instantiations.at_index(index).scope;
        /* [temp.res]/10: the declaration's names that do not depend on a
           parameter are those in scope at the template's declaration, not
           at the call (or the constraint) that asks for the
           specialization */
        token_index saved_horizon = lookup_horizon;
        lookup_horizon = horizon_of(ft.declaration);
        analysed_declaration *saved_analysing = analysing;
        analysing = nullptr;
        /* (a pack expansion's pattern that names the template: its own
           packs are not the pattern's) */
        bool saved_expanding = expanding;
        expanding = false;
        specified s;
        declarator_meaning m;
        placeholder_allowed = true;
        /* (a constructor template's: no type, the decl-specifier-seq
           optional, [class.ctor]/1) */
        bool specifiers = d_syntax[d_skip].is(syntax_kind::decl_specifier_seq);
        bool constructor = t.special == entity::SpecialMember::constructor;
        SyntaxRef conversion;
        if (!is_namespace(t.enclosing))
            conversion = conversion_function_id_of(ft.declarator);
        analysis_result r = analysis_result::well_formed;
        bool lambda = ft.declarator.is(syntax_kind::lambda_expression);
        /* [temp.deduct.guide]/1: a deduction guide's function type, its
           parameters returning the class template's specialization */
        bool guide = ft.guide_of != 0;
        qualified_type lambda_type;
        /* the stage that failed, for the refusal's detail below */
        enum {
            guide_type,
            lambda_stage,
            constructor_stage,
            specifier_stage,
            conversion_stage,
            declarator_stage,
            declare_stage
        };
        unsigned stage = specifier_stage;
        /* [temp.deduct]/8: "Access checking is done as part of the
           substitution process", in the template's context: the template
           is a friend of the class that befriends it ([temp.friend]/3) */
        scoped_value<entity_index> access(access_class, template_entity);
        if (guide && ft.implicit_guide) {
            stage = guide_type;
            r = implicit_guide_type(ft, arguments, at, lambda_type);
        } else if (guide) {
            stage = guide_type;
            r = deduction_guide_type(ft.declarator, lambda_type);
        } else if (lambda) {
            stage = lambda_stage;
            r = lambda_specialization(ft.declarator, false, lambda_type, 0);
        } else if (constructor && specifiers) {
            stage = constructor_stage;
            r = constructor_specifiers(d_syntax[d_skip], s);
        } else if (specifiers) {
            scoped_value friend_ok(friend_allowed, ft.friend_class != 0);
            scoped_value explicit_ok(explicit_allowed,
                                     explicit_allowed || conversion);
            r = decl_specifier_seq(d_syntax[d_skip], s, false);
        }
        qualified_type type = s.type;
        if (r == analysis_result::well_formed && conversion) {
            stage = conversion_stage;
            r = conversion_type(conversion, type);
        }
        if (guide)
            type = lambda_type;
        if (lambda) {
            type = lambda_type;
            s.constexpr_ = t.constexpr_;
        }
        if (r == analysis_result::well_formed && !lambda && !guide) {
            function_cv = cv_none;
            function_ref = RefQualifier::none;
            stage = declarator_stage;
            /* (a member function template's cv-qualifier-seq,
               [temp.mem]) */
            member_template_declarator(2 * !is_namespace(t.enclosing));
            scoped_value<bool> own_declarator(substituting_function_declarator,
                                              true);
            if (constructor)
                r = constructor_template_declarator(
                    ft.declarator, d_syntax[d_skip + specifiers], type, m);
            else
                r = declarator(ft.declarator, d_syntax[d_skip + specifiers],
                               type, m);
            member_template_declarator(0);
        }
        entity_index e = 0;
        if (r == analysis_result::well_formed) {
            stage = declare_stage;
            /* (the instantiation this one is made for, a member's
               declarator naming this specialization in its
               trailing-return-type, is still being made afterwards) */
            const uint32_t outer = instantiating;
            instantiating = index + 1;
            r = declare_specialization(ft.declarator, m.id, type, s,
                                       m.exceptions, e);
            instantiating = outer;
            if (r == analysis_result::well_formed && constructor)
                entity_table[e].explicit_ = s.explicit_;
            if (r == analysis_result::well_formed && ft.friend_class &&
                ft.definition) {
                entity_table[e].inline_ = true;
                friend_definitions.append({.definition = ft.definition,
                                           .function = e,
                                           .granting = ft.friend_class});
            }
        }
        /* [dcl.fct.def.delete]/2: a specialization of a deleted template
           is deleted from its declaration on, a call of it ill-formed;
           its definition is the deleted definition */
        if (r == analysis_result::well_formed && ft.definition && !lambda &&
            deleted_body(ft.definition.back())) {
            entity_table[e].deleted = true;
            entity_table[e].inline_ = true;
            instantiations.at_index(index).defined = true;
        }
        /* [temp.inst]/12: "If a function template f is called in a way
           that requires a default argument to be used, the dependent names
           are looked up, the semantics constraints are checked, and the
           instantiation of any template used in the default argument is
           done as if the default argument had been an initializer used in
           a function template specialization"; here for each
           specialization, one that is not well-formed left to a call that
           uses it */
        if (r == analysis_result::well_formed && ft.default_arguments) {
            size_t unsupported_before = unsupported.size();
            /* (nor are its diagnostics the program's: a map's
               `= key_compare()` of a comparison without a default
               constructor) */
            /* (those another declaration than ft.declarator gave) */
            for (const template_default_argument &d :
                 template_default_arguments)
                if (d.template_index == t.template_record.number() &&
                    d.parameter < function_parameters.size() &&
                    !function_parameters[d.parameter].default_argument)
                    function_parameters[d.parameter].default_argument =
                        d.argument;
            /* one default that is ill-formed for these arguments (a
               lambda's `Compare comp = {}`) leaves the ones after it: a
               call that passes that argument takes them */
            analysis_result checked = analysis_result::ill_formed;
            for (size_t skip = 0; checked != analysis_result::well_formed &&
                                  skip < function_parameters.size();
                 skip++) {
                if (skip) {
                    if (!function_parameters[skip - 1].default_argument)
                        continue;
                    function_parameters[skip - 1].default_argument = {};
                    bool left = false;
                    for (const parameter_meaning &p : function_parameters)
                        if (p.default_argument)
                            left = true;
                    if (!left)
                        break;
                }
                substitution_mark default_mark = mark_substitution();
                substituting++;
                checked = default_arguments(ft.declarator, e,
                                            entity::Kind::function, true);
                substituting--;
                if (checked != analysis_result::well_formed) {
                    undo_substitution(default_mark);
                    unsupported.resize(unsupported_before);
                }
            }
            if (checked != analysis_result::well_formed)
                entity_table[e].unknown_defaults = true;
        }
        current_scope = saved_scope;
        lookup_horizon = saved_horizon;
        analysing = saved_analysing;
        expanding = saved_expanding;
        function_cv = saved_cv;
        function_ref = saved_ref;
        function_parameters =
            static_cast<owned_array<parameter_meaning> &&>(saved_parameters);
        expressions.resize(expressions_before);
        drop_instantiation_uses(uses_before);
        if (r == analysis_result::ill_formed && substituting) {
            /* [temp.deduct]/8: "If a substitution results in an invalid
               type or expression, type deduction fails." (the caller
               takes the diagnostics back) */
            instantiations.at_index(index).substitution_failed = true;
            return r;
        }
        if (r != analysis_result::well_formed)
        /* (an argument that makes the declaration ill-formed is a
           deduction failure, [temp.deduct]/8: no candidate) */
        {
            static const auto details = std::to_array<const char *const>(
                {"a deduction guide's function type is ill-formed",
                 "a lambda's specialization is ill-formed",
                 "a constructor template's specifiers are ill-formed",
                 "a function template's decl-specifier-seq is ill-formed",
                 "a conversion function template's type is ill-formed",
                 "a function template's declarator is ill-formed",
                 "declaring the specialization is ill-formed"});
            return not_supported_because(at, "temp.deduct", details[stage]);
        }
    }
    if (instantiations.at_index(index).substitution_failed) {
        if (substituting)
            return analysis_result::ill_formed;
        return not_supported_because(
            at, "temp.deduct",
            "a use of a specialization whose substitution failed before");
    }
    specialization = instantiations.at_index(index).specialization;
    if (!specialization)
        return not_supported_because(
            at, "temp.inst", "an instantiation that left no specialization");
    instantiation_record &x = instantiations.at_index(index);
    /* [ext.clang] a call of a C++ library builtin is the builtin's: its
       definition is not instantiated */
    if (needed && resolving_calls && cxx_library_builtin(specialization))
        needed = false;
    /* [dcl.spec.auto]/12: "Return type deduction for a templated function
       with a placeholder in its declared type occurs when the definition
       is instantiated even if the function body contains a return
       statement with a non-type-dependent operand"; a use of a
       specialization whose return type is not deduced yet instantiates
       its definition there, in an unevaluated operand too */
    bool deducing =
        !candidate &&
        contains_placeholder(
            type_table[entity_table[specialization].type.unqualified()]
                .operand);
    if (needed && x.pending && !quiet_member_bodies)
        x.quiet = false;
    /* [impl.clang] a constexpr specialization queued when its template had
       no definition is instantiated at a later use that sees one (clang
       does not defer constexpr functions) */
    bool late_constexpr = needed && x.pending && t.constexpr_ && ft.definition;
    if (x.defined || x.defining ||
        (!deducing && (!needed || (x.pending && !late_constexpr))))
        return analysis_result::well_formed;
    /* [temp.inst]/4: an implicitly-declared special member is not defined
       until it is odr-used; defer instantiating specializations it calls
       until pass_deferred_needs marks them needed */
    if (!deducing && needs_deferred_by &&
        entity_table[needs_deferred_by].implicit) {
        mark_needed(specialization);
        return analysis_result::well_formed;
    }
    /* (a template declared, not yet defined: its definition may come
       later, [temp.point]/7) */
    if ((!t.constexpr_ && !deducing) || !ft.definition) {
        want_definition(x, index);
        return analysis_result::well_formed;
    }
    x.quiet = quiet_member_bodies != 0;
    /* (a use, not a return type deduced for an unevaluated operand or an
       explicit instantiation's declaration) */
    if (!instantiation_depth && !x.wanted_by && needed &&
        !explicit_declaration_names)
        x.wanted_by = current_declaration;
    return instantiate_definition(at, index);
}

/* [temp.inst]/4: queue or instantiate the definition of a function template
   specialization when it is odr-used outside an unevaluated operand. */
analysis_result
semantic_analysis::need_specialization_definition(SyntaxRef at, entity_index f)
{
    if (!entity_table[f].instantiation || unevaluated)
        return analysis_result::well_formed;
    uint32_t idx = entity_table[f].instantiation.index();
    instantiation_record &rec = instantiations.at_index(idx);
    const entity tmpl = entity_table[rec.template_entity];
    const function_template ft = function_templates[tmpl.template_record];
    if (rec.pending && !quiet_member_bodies)
        rec.quiet = false;
    /* [impl.clang] a constexpr specialization queued when its template had
       no definition is instantiated at a later use that sees one (clang
       does not defer constexpr functions) */
    if (rec.pending && tmpl.constexpr_ && ft.definition && !rec.defined &&
        !rec.defining && !needs_deferred_by) {
        rec.quiet = quiet_member_bodies != 0;
        return instantiate_definition(at, idx);
    }
    if (rec.defined || rec.defining || rec.pending)
        return analysis_result::well_formed;
    if (needs_deferred_by && entity_table[needs_deferred_by].implicit) {
        mark_needed(f);
        return analysis_result::well_formed;
    }
    if (!tmpl.constexpr_ || !ft.definition) {
        want_definition(rec, idx);
        return analysis_result::well_formed;
    }
    rec.quiet = quiet_member_bodies != 0;
    if (!instantiation_depth && !rec.wanted_by && !explicit_declaration_names)
        rec.wanted_by = current_declaration;
    return instantiate_definition(at, idx);
}

/* [temp.point]/7: the definition of specialization index waits for the end
   of the translation unit; quiet while only quiet member bodies want it */
void semantic_analysis::want_definition(instantiation_record &x, uint32_t index)
{
    if (!x.requested_by && analysing)
        x.requested_by = analysing->node;
    x.pending = true;
    x.deferred = true;
    x.quiet = quiet_member_bodies != 0;
    if (!instantiation_depth && !x.wanted_by)
        x.wanted_by = current_declaration;
    pending_definitions.append(index);
}

void semantic_analysis::use_ill_formed(SyntaxRef d)
{
    /* (the declaration under analysis, a constexpr specialization's
       definition instantiated at its use: ill-formed when it ends) */
    if (analysing && (analysing->node == d ||
                      (analysing->node.first_token() <= d.first_token() &&
                       d.end_token() <= analysing->node.end_token())))
        analysing->recovered = true;
    /* (d is a member function's definition inside a class: the class's
       declaration, the one that holds it, is the use that [impl.clang] rejects) */
    for (analysed_declaration &x : declarations)
        if (x.result == analysis_result::well_formed &&
            (x.node == d || (x.node.first_token() <= d.first_token() &&
                             d.end_token() <= x.node.end_token())))
            x.result = analysis_result::ill_formed;
}

/*
 * [temp.inst]/4: a definition that only a member body analysed quietly
 * wanted (instantiated_member_body) is no use of the specialization: its
 * being ill-formed, or needing rules not written yet, is not the
 * template's.  The specialization is left as if never instantiated, so a
 * use found later instantiates it again, with its diagnostics; the result
 * goes back to the quiet body, which fails with it.
 */
analysis_result
semantic_analysis::quiet_definition_failed(SyntaxRef at, uint32_t index,
                                           analysis_result r,
                                           const unsupported_construct *cause)
{
    instantiation_record &x = instantiations.at_index(index);
    x.defined = false;
    x.quiet = false;
    entity_table[x.specialization].defined = false;
    /* (no definition: what the failed analysis made of its body is not
       its semantic tree) */
    entity_table[x.specialization].definition = 0;
    size_t kept = 0;
    for (size_t i = 0; i < definitions.size(); i++)
        if (definitions[i].entity != x.specialization)
            definitions[kept++] = definitions[i];
    definitions.resize(kept);
    /* (and code that calls it, analysed before it failed, is refused
       when lowered, as a member's body that failed) */
    size_t before = unsupported.size();
    static const char *const what =
        "a specialization whose definition failed in a quiet instantiation";
    if (cause)
        /* the refusal is recorded in unsupported and moved to body_failures below */
        (void)not_supported_caused_by(at, "temp.inst", what, *cause);
    else
        /* the refusal is recorded in unsupported and moved to body_failures below */
        (void)not_supported_because(at, "temp.inst", what);
    body_failures.append(unsupported[before]);
    unsupported.resize(before);
    entity_table.set(entity_table[x.specialization],
                     &entity_details::unsupported_body,
                     static_cast<uint32_t>(body_failures.size()));
    /* (the quiet body that wanted it fails too, and is left undefined:
       no code calls a specialization that has none) */
    return r;
}

/*
 * The definition of a specialization: the template's function-definition
 * analysed again in the specialization's scope, declare() finding the
 * function its declaration made.  The declaration under analysis, if any,
 * waits, its state kept aside.  [temp.res]/8's rules broken by the
 * definition are the template's: its declaration is ill-formed (clang
 * reports them there, with a note at the use), or unsupported if analysis
 * has no rules for something in it.
 */
bool semantic_analysis::instantiations_too_deep() const
{
    return instantiation_depth >= 1024 || port::stack_guard_low();
}

analysis_result semantic_analysis::instantiate_definition(SyntaxRef at,
                                                          uint32_t index)
{
    if (!instantiations.at_index(index).requested_by && analysing)
        instantiations.at_index(index).requested_by = analysing->node;
    /* [temp.inst]/17: "There is an implementation-defined quantity that
       specifies the limit on the total depth of recursive
       instantiations" */
    if (instantiations_too_deep())
        return not_supported_because(
            at, "temp.inst",
            "function or variable instantiations nested 1024 deep or more, "
            "or the stack nearly exhausted");
    entity_index template_entity =
        instantiations.at_index(index).template_entity;
    const function_template ft =
        function_templates[entity_table[template_entity].template_record];
    size_t unsupported_before = unsupported.size();
    uint32_t hidden_before = horizon_hidden;
    bool quiet = instantiations.at_index(index).quiet;
    /* [impl.clang] one that only bodies nobody uses ask for (a member template called
       by an unused constructor, deque's __append) is as quiet, and its
       needs wait as theirs do (not an implicit member's, whose errors
       clang reports) */
    entity_index spec = instantiations.at_index(index).specialization;
    if (!entity_table[spec].member_definition_needed) {
        deferred_needs_by_needed.update(
            deferred_needs, [](const deferred_need &d) { return d.needed; });
        for (uint32_t i = deferred_needs_by_needed.first(spec); i;
             i = deferred_needs_by_needed.after(i))
            if (!entity_table[deferred_needs[i - 1].by].implicit)
                quiet = true;
    }
    diagnostics_suppressed_if hush(diagnostics, quiet);
    /* (what a quiet definition wants is as quiet) */
    quiet_member_bodies += quiet;
    /* [temp.inst]/4: a specialization nobody uses is not instantiated, so
       what a quiet definition needs is needed once the specialization is */
    scoped_value<entity_index> deferring(needs_deferred_by, needs_deferred_by);
    defer_next_body_needs = quiet;
    /* (leave_instantiation drops the claims of the template's expressions:
       they are about one specialization, which clang makes none of) */
    instantiation_context context;
    /* [temp.deduct]/8: a definition instantiated while a candidate's
       declaration is (a return type deduced) is outside the immediate
       context of that substitution */
    scoped_value<unsigned> outside(substituting, 0);
    uint32_t dependent_before = dependent_errors;
    uint32_t independent_before = independent_errors;
    uint32_t deleted_before = deleted_references;
    enter_instantiation(context, instantiations.at_index(index).scope,
                        ft.declaration);
    expanding = false;
    instantiating = index + 1;
    instantiations.at_index(index).defining = true;
    instantiations.at_index(index).pending = false;
    /* a member function template's definition, in its class
       ([temp.mem]): its declarator's cv-qualifier-seq the member's */
    member_template_declarator(
        2 * !is_namespace(entity_table[template_entity].enclosing));
    /* (defined outside its class, [temp.mem]/1: its qualified declarator-id
       is at the scope of the template-parameters' names; so is a function
       template's defined by a namespace-qualified declarator-id) */
    if (ft.definition != ft.declarator ||
        (is_namespace(entity_table[template_entity].enclosing) &&
         ft.definition.is(syntax_kind::function_definition) &&
         out_of_class_nested(ft.definition)))
        template_member_scope = instantiations.at_index(index).scope;
    analysis_result r = analysis_result::well_formed;
    if (entity_table[template_entity].special ==
        entity::SpecialMember::constructor) {
        /* a constructor template's ([temp.mem]/1): its declarator again
           (the parameters), then its function-body */
        auto d_syntax = ft.definition;
        uint32_t d_skip = leading_gnu_attributes(ft.definition);
        bool specifiers = d_syntax[d_skip].is(syntax_kind::decl_specifier_seq);
        qualified_type type;
        declarator_meaning m;
        function_cv = cv_none;
        function_ref = RefQualifier::none;
        function_parameters.clear();
        r = constructor_template_declarator(
            ft.definition, d_syntax[d_skip + specifiers], type, m);
        last_declared = instantiations.at_index(index).specialization;
        if (r == analysis_result::well_formed)
            /* (the definition's own body: its declarator may have a
               requires-clause that the class's declaration has not) */
            r = special_member_body(
                d_syntax,
                SyntaxRef(d_syntax).function_definition().function_body());
    } else if (entity_table[instantiations.at_index(index).specialization]
                   .conversion_function) {
        auto d_syntax = ft.definition;
        uint32_t d_skip = leading_gnu_attributes(ft.definition);
        bool specifiers = d_syntax[d_skip].is(syntax_kind::decl_specifier_seq);
        function_parameters.clear();
        last_declared = instantiations.at_index(index).specialization;
        auto body =
            d_syntax[d_skip + specifiers + 1 +
                     (static_cast<bool>(trailing_constraint(ft.declaration)))]
                .function_body();
        r = analyse_any_function_body(ft.definition, body);
    } else if (ft.definition.is(syntax_kind::lambda_expression)) {
        /* a generic lambda's ([expr.prim.lambda.closure]/3) */
        qualified_type type;
        r = lambda_specialization(
            ft.definition, true, type,
            instantiations.at_index(index).specialization);
    } else {
        scoped_value saved_friend(friend_allowed, ft.friend_class != 0);
        /* (its declarator again, in the template's context, as when the
           declaration was substituted) */
        scoped_value<entity_index> access(access_class, template_entity);
        r = function_definition(ft.definition);
    }
    member_template_declarator(0);
    instantiations.at_index(index).defining = false;
    /* [temp.res]/6, /8: an error of a construct naming no template
       argument is the template's ([impl.clang] clang reports it at the definition);
       one naming an argument is the specialization's, its use's, unless
       the template has one of the first kind: clang then marks it invalid
       and instantiates nothing of it */
    bool dependent = dependent_errors > dependent_before &&
                     independent_errors == independent_before;
    leave_instantiation(context);
    instantiations.at_index(index).defined = true;
    entity_table[instantiations.at_index(index).specialization].defined = true;
    quiet_member_bodies -= quiet;
    defer_next_body_needs = false;
    if (r == analysis_result::well_formed)
        return r;
    if (quiet) {
        /* (the first refusal inside it, which the report names) */
        unsupported_construct cause;
        bool refused = unsupported.size() > unsupported_before;
        if (refused)
            cause = unsupported[unsupported_before];
        unsupported.resize(unsupported_before);
        const unsupported_construct *why = nullptr;
        if (refused)
            why = &cause;
        return quiet_definition_failed(at, index, r, why);
    }
    /* (one analysed where a substitution is tried is not diagnosed here) */
    instantiations.at_index(index).body_ill_formed =
        r == analysis_result::ill_formed && !diagnostics.suppressed;
    if (r == analysis_result::unsupported &&
        unsupported.size() > unsupported_before) {
        /* a use of the specialization is refused when lowered (as an
           instantiated member function's, instantiated_member_body),
           never a definition without what its body did: the template's
           declaration below is not the translation unit's when it is a
           member of a class.  (It stays defined for the analysis: a use
           in an unevaluated operand is as well-formed as before.) */
        entity_index f = instantiations.at_index(index).specialization;
        body_failures.append(unsupported[unsupported_before]);
        entity_table.set(entity_table[f], &entity_details::unsupported_body,
                         static_cast<uint32_t>(body_failures.size()));
    }
    explicit_instantiation_verdict(
        instantiations.at_index(index).specialization, r,
        entity_table[instantiations.at_index(index).specialization]
            .details()
            .unsupported_body,
        dependent);
    /* a generic lambda's specialization is no declaration of its own: an
       ill-formed body is the enclosing declaration's error (its use there
       instantiated it, [temp.point]; [impl.clang] reports it there) */
    if (r == analysis_result::ill_formed &&
        ft.definition.is(syntax_kind::lambda_expression))
        lambda_error_in_enclosing(ft.definition);
    if (r == analysis_result::ill_formed && dependent &&
        instantiations.at_index(index).wanted_by)
        use_ill_formed(instantiations.at_index(index).wanted_by);
    /* [impl.clang] a deleted function referred to by another template's
       declaration (a non-type parameter's type, substituted here) is
       reported there: not this pattern's error */
    if (r == analysis_result::ill_formed &&
        deleted_references > deleted_before &&
        (deleted_reference_at < ft.declaration.first_token() ||
         deleted_reference_at >= ft.declaration.end_token()))
        return r;
    for (analysed_declaration &d : declarations) {
        if (d.node != ft.declaration || d.result == analysis_result::ill_formed)
            continue;
        d.result = r;
        if (r == analysis_result::unsupported)
            d.first_unsupported = static_cast<uint32_t>(unsupported_before);
        d.has_unsupported = unsupported.size() > unsupported_before;
    }
    /* [temp.dep.candidate]: a dependent call's candidates are the
       declarations visible from the template's definition and those
       argument-dependent lookup finds from the point of instantiation; a
       definition refused after a lookup found only later declarations
       (horizon_hidden) is the use's as much as the template's
       ([impl.clang] reports the error with a note at the declaration
       that required it) */
    /* ... an explicit instantiation's too, whose errors are its own: one
       that fails is not known to be well-formed */
    SyntaxRef requester = instantiations.at_index(index).requested_by;
    if (r != analysis_result::well_formed &&
        unsupported.size() > unsupported_before && requester &&
        requester != ft.declaration &&
        requester.is(syntax_kind::explicit_instantiation))
        charge_requester(requester, unsupported_before);
    if (r == analysis_result::unsupported &&
        unsupported.size() > unsupported_before &&
        horizon_hidden != hidden_before &&
        instantiations.at_index(index).requested_by != ft.declaration)
        charge_requester(instantiations.at_index(index).requested_by,
                         unsupported_before);
    /* the use names a function all the same */
    return analysis_result::well_formed;
}

void semantic_analysis::charge_requester(SyntaxRef requester,
                                         size_t first_refusal)
{
    if (!requester)
        return;
    /* (being analysed: judged at its end) */
    if (analysing && analysing->node == requester) {
        if (!analysing->refused_instantiation) {
            analysing->refused_instantiation = true;
            analysing->refused_at = static_cast<uint32_t>(first_refusal);
        }
        return;
    }
    for (analysed_declaration &d : declarations) {
        if (d.node != requester || d.result != analysis_result::well_formed)
            continue;
        d.result = analysis_result::unsupported;
        d.first_unsupported = static_cast<uint32_t>(first_refusal);
        d.has_unsupported = true;
    }
}

void semantic_analysis::lambda_error_in_enclosing(SyntaxRef lambda)
{
    token_index at = lambda.first_token();
    analysed_declaration *innermost = nullptr;
    for (analysed_declaration &d : declarations) {
        if (!d.node || at < d.node.first_token() || at >= d.node.end_token())
            continue;
        if (!innermost ||
            d.node.end_token() - d.node.first_token() <
                innermost->node.end_token() - innermost->node.first_token())
            innermost = &d;
    }
    /* (being analysed: judged at its end, as a recovered error) */
    if (analysing && (!innermost || analysing == innermost)) {
        record_recovered_error();
        return;
    }
    if (innermost && innermost->result == analysis_result::well_formed)
        innermost->result = analysis_result::ill_formed;
}

/*
 * A specialization's pattern is chosen once at a time: choosing it can name
 * the same specialization again (a default argument or decltype in a partial
 * specialization), which would recurse without the depth growing.
 */
analysis_result semantic_analysis::specialization_matching_in_progress(
    SyntaxRef at, template_ref class_template,
    const template_argument *arguments, uint32_t count)
{
    for (const class_matching &m : class_matchings) {
        if (m.class_template != class_template || m.count != count)
            continue;
        bool same = true;
        for (uint32_t i = 0; i < count && same; i++)
            same = m.arguments[i] == arguments[i];
        if (same)
            return ill_formed(at,
                              "the class template specialization is incomplete "
                              "while its definition is chosen",
                              "temp.inst");
    }
    return analysis_result::well_formed;
}

/*
 * [temp.inst]/2: "Unless a class template specialization is a declared
 * specialization, the class template specialization is implicitly
 * instantiated when the specialization is referenced in a context that
 * requires a completely-defined object type or when the completeness of
 * the class type affects the semantics of the program."  Here at any use
 * of the template-id: the template's class-specifier analysed again, the
 * class made in the template's namespace without binding its name
 * (class_definition, class_instantiating), the template-parameters' names
 * and the injected-class-name ([class.pre]/2) bound in it.  Its member
 * functions defined in it are analysed with it (/4 would instantiate a
 * member's definition only when used).
 */
analysis_result
semantic_analysis::instantiate_class(SyntaxRef at, template_ref class_template,
                                     const template_argument *arguments,
                                     uint32_t count, entity_index &c,
                                     bool named_only)
{
    c = 0;
    const function_template ft = function_templates[class_template];
    /* [temp.inst]/2: naming a specialization in a declaration can
       leave it incomplete. For example, a function may return
       optional<ForwardDeclared> before ForwardDeclared is defined. */
    bool incomplete_argument = false;
    bool defining_argument = false;
    if (!require_complete_class) {
        for (auto &argument : common::vspan(arguments, count)) {
            if (argument.kind != template_argument::kind_t::type)
                continue;
            const struct type &arg = type_table[argument.type.unqualified()];
            if (arg.kind != type::Kind::class_type ||
                entity_table[arg.entity].kind != entity::Kind::class_type ||
                entity_table[arg.entity].details().size)
                continue;
            bool self = defining_class && arg.entity == defining_class;
            /* a specialization that is itself waiting for the class being
               defined (an iterator of it, named in its member-specification)
               is incomplete for as long as that class is */
            if (defining_class && !self && !entity_table[arg.entity].defined)
                for (const deferred_class_instantiation &d :
                     deferred_class_instantiations)
                    self |= d.specialization == arg.entity &&
                            d.owner == defining_class;
            incomplete_argument |= self || member_return_type;
            defining_argument |= self;
        }
    }
    /* [temp.inst]/2: a member function's return type needs no complete
       class: the specialization is declared and defined where a use needs
       it (complete_instantiation).  Defining each as it is named recurses
       without bound through libc++'s expression templates (valarray). */
    bool lazy_return = member_return_type && !require_complete_class &&
                       !defining_argument && !declaring_specializations;
    /* named_only: a template-id that needs no completely-defined type
       ([temp.inst]/2); the uses that do call require_complete */
    if (named_only && !require_complete_class && !defining_argument &&
        !declaring_specializations)
        lazy_return = true;
    if (lazy_return)
        incomplete_argument = true;
    if (uint32_t prior = find_instantiation(ft.entity, arguments, count)) {
        uint32_t k = prior - 1;
        const instantiation_record x = instantiations.at_index(k);
        c = x.specialization;
        if (!c || entity_table[c].kind != entity::Kind::class_type) {
            /* the definition failed earlier, perhaps where the failure was
               dropped (a substitution, a default argument): the use reports
               what went wrong there, not a refusal of its own */
            if (x.has_failure) {
                unsupported.append(x.failure);
                return analysis_result::unsupported;
            }
            return not_supported_because(
                at, "temp.inst",
                "a class specialization that was recorded without a class");
        }
        /* a specialization named before its template was defined
           ([temp.inst]/2's "declared specialization" is not one): defined
           now that the template is */
        if (entity_table[c].defined || x.defining ||
            naming_friend == entity_table[ft.entity].name)
            return analysis_result::well_formed;
        /* the pattern again: a specialization declared since it was
           named ([temp.class.spec.match]) */
        VTRY(rematched, rematch_class_pattern(at, k));
        uint32_t pattern = instantiations.at_index(k).pattern;
        SyntaxRef defined_by = ft.definition;
        if (pattern)
            defined_by = function_templates[template_ref::from_number(pattern)]
                             .definition;
        if (defined_by && !declaring_specializations && !incomplete_argument)
            return define_class_outside(at, k, c);
        /* declared before (a friend of the class being defined, whose
           argument is that class: declaring_specializations) and named
           again with the class still being defined: defined with the class,
           as a specialization named so first is */
        if (defined_by && defining_argument && !declaring_specializations) {
            bool deferred = false;
            for (const deferred_class_instantiation &d :
                 deferred_class_instantiations)
                deferred |= d.index == k;
            if (!deferred)
                deferred_class_instantiations.append(
                    deferred_class_instantiation{.owner = defining_class,
                                                 .at = at,
                                                 .index = k,
                                                 .specialization = c});
        }
        /* named again where no complete type is needed: the use that needs
           it defines it (complete_instantiation) */
        if (defined_by && lazy_return) {
            instantiations.at_index(k).lazy = true;
            if (!instantiations.at_index(k).lazy_at)
                instantiations.at_index(k).lazy_at = at;
        }
        return analysis_result::well_formed;
    }
    if (instantiations_too_deep())
        return not_supported_because(at, "temp.inst",
                                     "class instantiations nested 1024 deep "
                                     "or more, or the stack nearly exhausted "
                                     "(naming a specialization)");
    /* [temp.inst]/2, [basic.def]/5: the specialization named while its own
       pattern is being chosen (a partial specialization's argument that
       needs the same specialization) is incomplete there; looked into, it
       is a substitution failure ([impl.clang] clang has created the
       specialization before it matches the pattern: libc++'s
       __is_ostreamable, whose operator<< names it in a default argument) */
    VTRY(matching, specialization_matching_in_progress(at, class_template,
                                                       arguments, count));
    class_matching_scope matching_scope(class_matchings, class_template,
                                        arguments, count);
    instantiation_record record;
    record.template_entity = ft.entity;
    /* [temp.class.spec.match]: the definition instantiated, the
       primary's or a specialization's */
    uint32_t pattern = 0;
    owned_array<template_argument> deduced;
    /* [temp.friend]/1, [temp.inst]/2: a specialization only named (a
       friend) chooses no pattern, which may be ambiguous by the time one
       is declared; the use that defines it matches then */
    /* (the friend's own specialization, not one its arguments need) */
    record.unmatched = naming_friend == entity_table[ft.entity].name;
    if (!record.unmatched) {
        VTRY(matched, matching_specialization(at, class_template, arguments,
                                              count, pattern, deduced));
    }
    record.pattern = pattern;
    record.first_argument = static_cast<uint32_t>(template_arguments.size());
    record.argument_count = count;
    for (auto &argument : common::vspan(arguments, count))
        template_arguments.append(argument);
    record.first_deduced = static_cast<uint32_t>(template_arguments.size());
    for (const template_argument &a : deduced)
        template_arguments.append(a);
    auto index = static_cast<uint32_t>(instantiations.size());
    instantiations.append(record);
    SyntaxRef defined_by = ft.definition;
    if (pattern)
        defined_by =
            function_templates[template_ref::from_number(pattern)].definition;
    if (!defined_by || declaring_specializations || incomplete_argument) {
        /* [temp.class]/1's template, or [temp.expl.spec]/1's explicit
           specialization, declared, not yet defined: the specialization
           is an incomplete class ([basic.types]/5), which a later use
           defines.  So is one named in a specialization's head (an argument,
           not a nested-name-specifier's class), which
           needs no completely-defined type ([temp.inst]/2; libc++'s
           __desugars_to_v<__plus_tag, plus<void>, ...> before
           plus<void>'s explicit specialization, [temp.expl.spec]/7) */
        entity_index scope = entity_table[ft.entity].enclosing;
        c = entity_table.make(entity::Kind::class_type,
                              entity_table[ft.entity].name, scope);
        entity_table[c].linkage_of_name =
            entity_table[ft.entity].linkage_of_name;
        entity_table[c].type = qualified_type::make(
            type_table.of_entity(type::Kind::class_type, c), cv_none);
        entity_table[c].instantiation = instantiation_ref::at(index);
        set_instantiation_specialization(index, c);
        instantiations.at_index(index).named_before_definition = !defined_by;
        /* (declared while the specializations of a class are declared:
           the use that needs it complete defines it) */
        if ((lazy_return || declaring_specializations) && defined_by) {
            instantiations.at_index(index).lazy = true;
            instantiations.at_index(index).lazy_at = at;
        }
        if (defining_argument && defined_by && !declaring_specializations)
            deferred_class_instantiations.append(
                deferred_class_instantiation{.owner = defining_class,
                                             .at = at,
                                             .index = index,
                                             .specialization = c});
        return analysis_result::well_formed;
    }
    return define_class_outside(at, index, c);
}

analysis_result semantic_analysis::rematch_class_pattern(SyntaxRef at,
                                                         uint32_t index)
{
    const instantiation_record x = instantiations.at_index(index);
    const template_ref class_template =
        entity_table[x.template_entity].template_record;
    /* (a copy: matching can grow template_arguments) */
    owned_array<template_argument> arguments;
    for (uint32_t i = 0; i < x.argument_count; i++)
        arguments.append(template_arguments[x.first_argument + i]);
    const uint32_t count = x.argument_count;
    uint32_t pattern = 0;
    owned_array<template_argument> deduced;
    VTRY(matching, specialization_matching_in_progress(
                       at, class_template, arguments.data(), count));
    class_matching_scope matching_scope(class_matchings, class_template,
                                        arguments.data(), count);
    VTRY(matched, matching_specialization(at, class_template, arguments.data(),
                                          count, pattern, deduced));
    instantiations.at_index(index).unmatched = false;
    if (pattern != x.pattern) {
        instantiation_record &y = instantiations.at_index(index);
        y.pattern = pattern;
        y.first_deduced = static_cast<uint32_t>(template_arguments.size());
        for (const template_argument &a : deduced)
            template_arguments.append(a);
    }
    return analysis_result::well_formed;
}

void semantic_analysis::complete_instantiation(entity_index c)
{
    if (!c || entity_table[c].kind != entity::Kind::class_type)
        return;
    const entity &x = entity_table[c];
    if (x.defined || x.details().size)
        return;
    if (!x.instantiation) {
        complete_member_class(c);
        return;
    }
    uint32_t index = x.instantiation.index();
    if (instantiations.at_index(index).defining)
        return;
    /* [temp.inst]/2: one deferred while an argument of it was being defined
       (std::unique_ptr<Region> in a member of Region) is defined where it
       must be complete (llvm's SmallVector<std::unique_ptr<Region>>, whose
       default size takes sizeof(T)) */
    for (size_t i = 0; i < deferred_class_instantiations.size(); i++) {
        const deferred_class_instantiation d = deferred_class_instantiations[i];
        if (d.specialization != c || instantiations.at_index(d.index).defining)
            continue;
        entity_index done;
        /* the outcome is kept on the instantiation record */
        (void)define_class_outside(d.at, d.index, done);
        return;
    }
    if (!instantiations.at_index(index).lazy) {
        /* [temp.inst]/2: named before its template was defined (libc++'s
           streampos, in iosfwd, before <__ios/fpos.h> defines fpos), it
           was made an incomplete class: the use that needs it complete
           names it again, where the template defines it now */
        const instantiation_record record = instantiations.at_index(index);
        const template_ref class_template =
            entity_table[record.template_entity].template_record;
        /* [temp.class.spec.match]: a partial or explicit specialization
           declared since it was named may define it, the primary
           template being declared only (LLVM's
           using PluginChainFinal = PluginChain<...>; before
           PluginChain<P, Ts...>'s partial specialization) */
        auto by_primary = [](const function_template &t) { return t.primary; };
        templates_by_primary.update(function_templates, by_primary);
        bool definable = function_templates[class_template].definition ||
                         templates_by_primary.first(class_template);
        /* (a friend's, with no pattern chosen: a partial specialization
           may define it) */
        if (record.has_failure || !record.specialization ||
            (!record.unmatched &&
             (!record.named_before_definition || !definable)))
            return;
        owned_array<template_argument> again;
        for (uint32_t i = 0; i < record.argument_count; i++) {
            const template_argument &a =
                template_arguments[record.first_argument + i];
            /* (one made incomplete by an argument still being defined stays
               so: the argument's definition ends first) */
            if (a.kind == template_argument::kind_t::type) {
                const struct type &arg = type_table[a.type.unqualified()];
                if (arg.kind == type::Kind::class_type &&
                    entity_table[arg.entity].kind == entity::Kind::class_type &&
                    (!entity_table[arg.entity].details().size ||
                     !entity_table[arg.entity].defined))
                    return;
            }
            again.append(a);
        }
        entity_index done = 0;
        /* the outcome is kept on the instantiation record */
        (void)instantiate_class(current_declaration, class_template,
                                again.data(), record.argument_count, done);
        return;
    }
    instantiations.at_index(index).lazy = false;
    entity_index done = 0;
    /* [temp.expl.spec]/7, [temp.class.spec.match]: named where no complete
       type was needed, before an explicit or partial specialization that it
       matches was declared: defined by that one */
    if (rematch_class_pattern(instantiations.at_index(index).lazy_at, index) !=
        analysis_result::well_formed)
        return;
    /* the outcome is kept on the instantiation record */
    (void)define_class_outside(instantiations.at_index(index).lazy_at, index,
                               done);
}

/* whether a type template argument of the specialization is a class whose
   member-specification is being analysed */
bool semantic_analysis::argument_being_defined(
    entity_index specialization) const
{
    if (!entity_table[specialization].instantiation)
        return false;
    const instantiation_record &record = instantiations.at_index(
        entity_table[specialization].instantiation.index());
    for (uint32_t i = 0; i < record.argument_count; i++) {
        const template_argument &a =
            template_arguments[record.first_argument + i];
        if (a.kind != template_argument::kind_t::type)
            continue;
        const struct type &t = type_table[a.type.unqualified()];
        if (t.kind == type::Kind::class_type &&
            entity_table[t.entity].kind == entity::Kind::class_type &&
            entity_table[t.entity].defined &&
            !entity_table[t.entity].details().size)
            return true;
    }
    return false;
}

/* whether the class-specifier's tokens hold c's name directly before
   another identifier, as the declaration of an object of the current
   instantiation does (struct division { big quotient; };) */
bool semantic_analysis::declares_object_of(SyntaxRef specifier,
                                           entity_index c) const
{
    uint32_t name = entity_table[c].name;
    for (token_index t = specifier.first_token(); t + 1 < specifier.end_token();
         t++)
        if (tokens[t].kind == token_kind::identifier &&
            tokens.identifier(t) == name &&
            tokens[t + 1].kind == token_kind::identifier)
            return true;
    return false;
}

/* whether c is a member class of a class template specialization (at any
   depth) and the class-specifier writes c's name as a template argument
   (WP<C> state_;), a specialization that needs c complete */
bool semantic_analysis::specializes_with_member_class(SyntaxRef specifier,
                                                      entity_index c) const
{
    entity_index outer = entity_table[c].enclosing;
    while (outer && entity_table[outer].kind == entity::Kind::class_type &&
           !entity_table[outer].instantiation)
        outer = entity_table[outer].enclosing;
    if (!outer || entity_table[outer].kind != entity::Kind::class_type)
        return false;
    uint32_t name = entity_table[c].name;
    auto punctuator = [&](token_index t, preprocessing_op_or_punc a,
                          preprocessing_op_or_punc b) {
        if (tokens[t].kind != token_kind::operator_or_punctuator)
            return false;
        preprocessing_op_or_punc op =
            preprocessing_op_or_punc_primary(tokens[t].op_or_punc);
        return op == a || op == b;
    };
    for (token_index t = specifier.first_token() + 1;
         t + 1 < specifier.end_token(); t++)
        if (tokens[t].kind == token_kind::identifier &&
            tokens.identifier(t) == name &&
            punctuator(t - 1, preprocessing_op_or_punc::LESS,
                       preprocessing_op_or_punc::COMMA) &&
            punctuator(t + 1, preprocessing_op_or_punc::GREATER,
                       preprocessing_op_or_punc::COMMA))
            return true;
    return false;
}

void semantic_analysis::define_deferred_member_classes(
    entity_index specialization)
{
    owned_array<entity_index> members;
    for (const deferred_member_class &d : deferred_member_classes)
        if (entity_table[d.member].enclosing == specialization)
            members.append(d.member);
    for (entity_index member : members)
        define_deferred_member_class(member);
}

/*
 * [temp.inst]/2: the definition of a member class that was only declared
 * with its specialization, where it must be complete: analysed in the
 * specialization's scope, once no argument is being defined any more, or
 * where a non-static data member of it requires it (CRTP's base<D> holding
 * its own member class).  A
 * failure leaves the class incomplete, the use's to report.
 */
bool semantic_analysis::define_deferred_member_class(entity_index c,
                                                     bool required)
{
    size_t at = 0;
    while (at < deferred_member_classes.size() &&
           deferred_member_classes[at].member != c)
        at++;
    if (at == deferred_member_classes.size())
        return false;
    const deferred_member_class d = deferred_member_classes[at];
    entity_index outer = entity_table[c].enclosing;
    if (!required && argument_being_defined(outer))
        return true;
    deferred_member_classes[at] =
        deferred_member_classes[deferred_member_classes.size() - 1];
    deferred_member_classes.resize(deferred_member_classes.size() - 1);
    instantiation_context context;
    enter_instantiation(context, outer, d.declaration);
    /* [temp.deduct]/8: defining a member class specialization is outside the
       immediate context of any enclosing substitution or instantiation */
    {
        scoped_value outside(substituting, 0u);
        instantiating = 0;
        class_instantiating = 0;
        scoped_value postpone(postpone_member_bodies);
        if (templated_class(outer) || !entity_table[outer].defined)
            postpone_member_bodies = true;
        type_index type = 0;
        /* a failure leaves the class incomplete, for its use to report */
        (void)class_specifier(ClassSpecifier(d.specifier), type);
    }
    leave_instantiation(context);
    /* [temp.mem]/1, [temp.inst]/2: attach any out-of-class member template
       definitions of this member class that were skipped while it was
       deferred. */
    if (entity_table[c].defined && entity_table[outer].instantiation) {
        uint32_t outer_index = entity_table[outer].instantiation.index();
        const instantiation_record outer_rec =
            instantiations.at_index(outer_index);
        for (uint32_t m = 0; m < template_member_definitions.size(); m++) {
            const template_member_definition o = template_member_definitions[m];
            if (o.template_entity != outer_rec.template_entity ||
                o.pattern != outer_rec.pattern || !o.inner || o.member_class ||
                o.definition.is(syntax_kind::simple_declaration))
                continue;
            SyntaxRef nested = out_of_class_nested(o.definition);
            if (nested && nested.size() == 4 && nested[2].is_identifier() &&
                tokens.identifier(nested[2].token()) == entity_table[c].name)
                (void)define_member_template(m, outer_index, false);
        }
    }
    return true;
}

/*
 * [temp.inst]/2: a member class of a class template specialization that the
 * template declares and defines outside it (template<class T> struct
 * S<T>::M { ... };) is instantiated where it must be complete, which may be
 * within the instantiation of S<T> itself (a member's static_assert naming
 * std::atomic<M>), before the members defined outside are (V8's
 * SegmentedTable::FreelistHead).
 */
void semantic_analysis::complete_member_class(entity_index c)
{
    if (!c || entity_table[c].defined)
        return;
    if (define_deferred_member_class(c, true))
        return;
    entity_index outer = entity_table[c].enclosing;
    if (!outer || entity_table[outer].kind != entity::Kind::class_type ||
        !entity_table[outer].instantiation)
        return;
    uint32_t index = entity_table[outer].instantiation.index();
    const instantiation_record record = instantiations.at_index(index);
    if (record.specialization != outer)
        return;
    for (uint32_t m = 0; m < template_member_definitions.size(); m++) {
        const template_member_definition o = template_member_definitions[m];
        if (o.template_entity != record.template_entity ||
            o.pattern != record.pattern || o.inner ||
            !o.definition.is(syntax_kind::simple_declaration))
            continue;
        token_index name = 0;
        if (!out_of_class_class_member(sole_decl_specifier(o.definition),
                                       name) ||
            tokens.identifier(name) != entity_table[c].name)
            continue;
        /* (a failure is the use's to report: the class stays incomplete) */
        /* the outcome is kept on the member and its refusals */
        (void)define_template_member(m, index, false);
        return;
    }
}

/*
 * [meta.unary.prop]/1, [meta.rel]/5: a trait's class shall be complete,
 * which requires its specialization's definition ([temp.inst]/2) here, also
 * one deferred to the end of the class it was named in (an argument of it,
 * struct O { static_assert(!__is_base_of(B, up<O>)); };).
 */
void semantic_analysis::complete_for_trait(entity_index c)
{
    /* (in a partial specialization's arguments, matched or declared, a
       class named stays incomplete: not one a trait looks into, as a
       nested-name-specifier's class; V8's
       v_traits<T, enable_if_t<is_base_of_v<InternalTag, T>>> on
       Union<...> named before union.h defines Union) */
    scoped_value<uint32_t> looked_into(declaring_specializations, 0u);
    require_complete(c);
    if (!c || entity_table[c].kind != entity::Kind::class_type ||
        entity_table[c].defined || entity_table[c].details().size)
        return;
    if (!entity_table[c].instantiation) {
        define_deferred_member_class(c, true);
        return;
    }
    for (size_t i = 0; i < deferred_class_instantiations.size(); i++) {
        const deferred_class_instantiation d = deferred_class_instantiations[i];
        if (d.specialization != c || instantiations.at_index(d.index).defining)
            continue;
        entity_index done = 0;
        /* the outcome is kept on the instantiation record */
        (void)define_class_outside(d.at, d.index, done);
        return;
    }
}

bool semantic_analysis::require_complete(entity_index c) const
{
    if (!c || entity_table[c].kind != entity::Kind::class_type)
        return true;
    lazy().complete_instantiation(c);
    const entity &x = entity_table[c];
    return x.details().size || x.defined;
}

bool semantic_analysis::require_complete(qualified_type t) const
{
    entity_index c = element_class(referenced_type(t));
    if (!c)
        return true;
    return require_complete(c);
}

/* [temp.deduct]/8: "Only invalid types and expressions in the immediate
   context of the function type, its template parameter types, and its
   explicit-specifier can result in a deduction failure": a class
   instantiated while a candidate's declaration is is not in it */
analysis_result semantic_analysis::define_class_outside(SyntaxRef at,
                                                        uint32_t index,
                                                        entity_index &c)
{
    unsigned saved = substituting;
    analysis_result r = with_value(substituting, 0, [&] {
        return define_class_instantiation(at, index, c);
    });
    /* (one only refused has no error of its own to keep: the substitution's
       failures stay the substitution's) */
    if (saved && r == analysis_result::ill_formed)
        definition_failures++;
    return r;
}

/* [temp.class.spec.match]: the pattern of a class specialization that a
   friend declaration only named, chosen when it is defined */
analysis_result semantic_analysis::choose_pattern(SyntaxRef at, uint32_t index)
{
    const instantiation_record x = instantiations.at_index(index);
    template_ref class_template = class_template_of(x.template_entity);
    owned_array<template_argument> arguments;
    for (uint32_t i = 0; i < x.argument_count; i++)
        arguments.append(template_arguments[x.first_argument + i]);
    uint32_t pattern = 0;
    owned_array<template_argument> deduced;
    VTRY(matched, matching_specialization(at, class_template, arguments.data(),
                                          x.argument_count, pattern, deduced));
    instantiation_record &y = instantiations.at_index(index);
    y.unmatched = false;
    y.pattern = pattern;
    y.first_deduced = static_cast<uint32_t>(template_arguments.size());
    for (const template_argument &a : deduced)
        template_arguments.append(a);
    return analysis_result::well_formed;
}

/*
 * The class of instantiations[index], defined: its template's (or partial
 * specialization's) class-specifier analysed again, then the member
 * functions defined outside the class template ([temp.mem.func]/1) with
 * the class's arguments.
 */
analysis_result semantic_analysis::define_class_instantiation(SyntaxRef at,
                                                              uint32_t index,
                                                              entity_index &c)
{
    c = 0;
    /* (within a pack expansion's pattern: the class's names are not its) */
    struct expanding_restore {
        bool &flag;
        bool saved;
        ~expanding_restore()
        {
            flag = saved;
        }
    } restore_expanding = {.flag = expanding, .saved = expanding};
    expanding = false;
    if (instantiations_too_deep())
        return not_supported_because(at, "temp.inst",
                                     "class instantiations nested 1024 deep "
                                     "or more, or the stack nearly exhausted "
                                     "(defining a specialization)");
    if (instantiations.at_index(index).unmatched) {
        VTRY(chosen, choose_pattern(at, index));
    }
    const instantiation_record record = instantiations.at_index(index);
    const function_template ft =
        function_templates[entity_table[record.template_entity]
                               .template_record];
    function_template definition = ft;
    if (record.pattern)
        definition =
            function_templates[template_ref::from_number(record.pattern)];
    instantiations.at_index(index).defining = true;
    size_t unsupported_before = unsupported.size();
    instantiation_context context;
    enter_instantiation(context, entity_table[ft.entity].enclosing,
                        definition.declaration);
    declaration_access = Access::public_;
    instantiating = 0;
    class_instantiating = index + 1;
    postpone_member_bodies = context.defining_class != 0;
    type_index type = 0;
    analysis_result r = class_specifier(definition.definition, type);
    postpone_member_bodies = false;
    leave_instantiation(context);
    instantiations.at_index(index).defining = false;
    c = instantiations.at_index(index).specialization;
    if (r == analysis_result::well_formed && c &&
        entity_table[c].kind == entity::Kind::class_type)
        for (uint32_t m = 0; m < template_member_definitions.size(); m++)
            if (template_member_definitions[m].template_entity ==
                    record.template_entity &&
                template_member_definitions[m].pattern == record.pattern)
                /* the outcome is kept on the member and its refusals */
                (void)defer_or_define_member(m, index);
    /* a class being defined named the specialization: its members so far
       again after the specialization's, as after a nested class
       (class_definition) */
    if (context.defining_class)
        make_members_contiguous(context.defining_class);
    if (r == analysis_result::well_formed && c)
        return r;
    /* the class's rules broken, or not known: [temp.inst]/1 makes the
       instantiation, not the template, ill-formed ([impl.clang] clang reports
       it at the use, "in instantiation of"); the use cannot go on without the
       class and is not judged */
    if (unsupported.size() > unsupported_before) {
        instantiations.at_index(index).failure =
            unsupported[unsupported_before];
        instantiations.at_index(index).has_failure = true;
    }
    c = 0;
    /* [temp.inst]: no rule was missing, so the class the template and its
       arguments make is ill-formed */
    if (r == analysis_result::ill_formed &&
        !instantiations.at_index(index).has_failure) {
        instantiations.at_index(index).class_ill_formed = true;
        return ill_formed(
            at,
            "the implicit instantiation of this specialization is ill-formed",
            "temp.inst");
    }
    analysis_result refused = not_supported(at, "temp.inst");
    if (instantiations.at_index(index).has_failure)
        instantiation_detail(instantiations.at_index(index).failure);
    else {
        const char *why = "no specialization was made";
        last_unsupported_detail(why, strlen(why));
    }
    return refused;
}

/* [temp.inst]/2-4: an out-of-class definition of a member of a class
   template's specialization is defined when a member it may define is needed
   (postponed_bodies, instantiate_pending); a member template's, a nested
   class's and one in a specialization defined within another class now */
analysis_result semantic_analysis::defer_or_define_member(uint32_t m,
                                                          uint32_t index,
                                                          bool recorded)
{
    const template_member_definition o = template_member_definitions[m];
    bool now = o.inner || !instantiations.at_index(index).specialization;
    token_index class_name = 0;
    /* [temp.inst]/3: an unscoped member enumeration is defined with the
       class ("the implicit instantiation of the definitions of ...
       unscoped member enumerations"), a scoped one where its scope is
       named (define_member_enumeration) */
    token_index enum_name = {};
    if (!now && o.definition.is(syntax_kind::simple_declaration) &&
        out_of_class_member_enum(sole_decl_specifier(o.definition),
                                 enum_name)) {
        entity_index me =
            entity_table.find(instantiations.at_index(index).specialization,
                              tokens.identifier(enum_name));
        auto member = as_enumeration(me);
        if (!member || !member->scoped())
            now = true;
    }
    if (!now && o.definition.is(syntax_kind::simple_declaration) &&
        out_of_class_class_member(sole_decl_specifier(o.definition),
                                  class_name)) {
        /* (one already needed complete within the class's instantiation:
           complete_member_class) */
        entity_index mc =
            entity_table.find(instantiations.at_index(index).specialization,
                              tokens.identifier(class_name));
        if (mc && entity_table[mc].kind == entity::Kind::class_type &&
            entity_table[mc].defined)
            return analysis_result::well_formed;
        now = true;
    }
    /* [temp.inst]/3: a constexpr or const static data member is usable in
       constant expressions: defined with the class; [temp.expl.spec]/7:
       an explicitly specialized static data member is never instantiated from
       the template */
    if (!now && o.definition.is(syntax_kind::simple_declaration)) {
        token_index name = member_definition_name(o);
        entity_index v = 0;
        if (name)
            v = entity_table.find(instantiations.at_index(index).specialization,
                                  tokens.identifier(name));
        if (v && entity_table[v].kind == entity::Kind::variable &&
            entity_table[v].details().explicitly_instantiated ==
                entity_details::InstantiationKind::specialization)
            return analysis_result::well_formed;
        /* ([expr.const]/4: potentially-constant is constexpr, or const of
           integral or enumeration type: a const array of a class is
           not, and waits for its use, when its nested class is complete
           (libc++abi's AbstractManglingParser<Derived, ...>::Ops[] with
           Derived being defined) */
        if (v && entity_table[v].kind == entity::Kind::variable &&
            (entity_table[v].constexpr_ ||
             (cv_of(type_table, entity_table[v].type).has(cv_const) &&
              (is_integral(entity_table[v].type) ||
               type_table[entity_table[v].type.unqualified()].kind ==
                   type::Kind::enumeration))))
            now = true;
    }
    if (now) {
        return define_template_member(m, index, recorded);
    }
    postponed_body b = {};
    b.c = instantiations.at_index(index).specialization;
    b.member_definition = m + 1;
    b.instantiation = index;
    postponed_bodies.append(b);
    return analysis_result::well_formed;
}

token_index
semantic_analysis::member_definition_name(const template_member_definition &o)
{
    token_index name = 0;
    if (o.definition.is(syntax_kind::simple_declaration)) {
        out_of_class_variable_member(o.definition, name);
        if (!name)
            out_of_class_member_enum(sole_decl_specifier(o.definition), name);
    } else
        out_of_class_member(o.definition, name);
    return name;
}

/* [temp.inst]/3: a scoped member enumeration of a class template's
   specialization, e, whose definition waits: defined where its scope is
   named (E::x) */
bool semantic_analysis::implicitly_instantiated_class(entity_index c) const
{
    uint32_t record = entity_table[c].instantiation.number();
    return record &&
           instantiations[instantiation_ref::from_number(record)]
                   .specialization == c &&
           !explicitly_specialized_class(c);
}

analysis_result semantic_analysis::define_member_enumeration(entity_index e)
{
    if (!e || entity_table[e].kind != entity::Kind::enumeration)
        return analysis_result::well_formed;
    /* (one whose deferred definition was analysed: its verdict) */
    for (const DeferredMemberEnum &done : deferred_member_enums)
        if (done.enumeration == e && done.done)
            return done.outcome;
    if (entity_table[e].defined)
        return analysis_result::well_formed;
    /* a scoped one its class instantiation declared only: its
       enumerator-list as there, unless explicitly specialized since
       ([temp.expl.spec]/1.7) */
    for (size_t i = 0; i < deferred_member_enums.size(); i++) {
        if (deferred_member_enums[i].enumeration != e)
            continue;
        DeferredMemberEnum d = deferred_member_enums[i];
        deferred_member_enums[i].done = true;
        for (entity_index specialized : explicitly_specialized_enumerations)
            if (specialized == e)
                return analysis_result::well_formed;
        instantiation_context context;
        enter_instantiation(context, d.scope, d.declaration);
        defining_class = d.defining_class;
        declaration_access = d.access;
        scoped_value<uint32_t> record(class_instantiating,
                                      d.class_instantiating);
        scoped_value<bool> now(defining_deferred_enum, true);
        type_index type{};
        analysis_result r = enum_specifier(d.specifier, type);
        leave_instantiation(context);
        /* (by index: the analysis may have deferred more) */
        deferred_member_enums[i].outcome = r;
        /* [impl.clang] the error is the template's declaration's, as a
           member function body's */
        if (r == analysis_result::ill_formed)
            use_ill_formed(d.specifier);
        return r;
    }
    entity_index c = entity_table[e].enclosing;
    if (!c || entity_table[c].kind != entity::Kind::class_type ||
        !entity_table[c].instantiation)
        return analysis_result::well_formed;
    size_t count = postponed_bodies.size();
    for (size_t i = 0; i < count; i++) {
        const postponed_body b = postponed_bodies[i];
        if (!b.c || b.c != c || !b.member_definition)
            continue;
        token_index name = {};
        const template_member_definition o =
            template_member_definitions[b.member_definition - 1];
        if (!o.definition.is(syntax_kind::simple_declaration) ||
            !out_of_class_member_enum(sole_decl_specifier(o.definition),
                                      name) ||
            tokens.identifier(name) != entity_table[e].name)
            continue;
        postponed_bodies[i].c = {};
        /* the outcome is kept on the member and its refusals */
        (void)define_template_member(b.member_definition - 1, b.instantiation,
                                     true);
        return analysis_result::well_formed;
    }
    return analysis_result::well_formed;
}

/* [temp.inst]/4: the definition of a static data member of a class
   template's specialization is instantiated where it is needed, among them
   where the completeness of its type matters ([basic.types]/6: an array of
   unknown bound declared in the class may get its bound from the
   definition): a member e of such a type, its waiting definition made now */
void semantic_analysis::complete_static_member_array(entity_index e)
{
    if (!e || entity_table[e].kind != entity::Kind::variable ||
        entity_table[e].nonstatic_member)
        return;
    const struct type &array = type_table[entity_table[e].type.unqualified()];
    if (array.kind != type::Kind::array || array.bound_known)
        return;
    entity_index c = entity_table[e].enclosing;
    if (!c || entity_table[c].kind != entity::Kind::class_type ||
        !entity_table[c].instantiation)
        return;
    size_t count = postponed_bodies.size();
    for (size_t i = 0; i < count; i++) {
        const postponed_body b = postponed_bodies[i];
        if (!b.c || b.c != c || !b.member_definition)
            continue;
        const template_member_definition o =
            template_member_definitions[b.member_definition - 1];
        if (!o.definition.is(syntax_kind::simple_declaration))
            continue;
        token_index name = member_definition_name(o);
        if (!name || tokens.identifier(name) != entity_table[e].name)
            continue;
        postponed_bodies[i].c = {};
        /* the outcome is kept on the member and its refusals */
        (void)define_template_member(b.member_definition - 1, b.instantiation,
                                     true);
        return;
    }
}

/* [temp.explicit]/10: an explicit instantiation of a member names it: the
   definitions waiting for it are made now; [temp.expl.spec]/7: an explicit
   specialization of it replaces them (define false) */
void semantic_analysis::define_waiting_members(entity_index scope,
                                               token_index name, bool define,
                                               uint32_t operator_id)
{
    size_t count = postponed_bodies.size();
    for (size_t i = 0; i < count; i++) {
        const postponed_body b = postponed_bodies[i];
        if (!b.c || !b.member_definition)
            continue;
        /* (a member of a member class, X<T>::Y::f, is Y's) */
        if (member_definition_owner(
                template_member_definitions[b.member_definition - 1],
                instantiations.at_index(b.instantiation).specialization) !=
            scope)
            continue;
        token_index n = member_definition_name(
            template_member_definitions[b.member_definition - 1]);
        /* [over.oper]/1: an operator function is named by its operator
           (operator_id), which the definition's tokens give */
        if (operator_id) {
            if (member_definition_lookup_id(
                    template_member_definitions[b.member_definition - 1], n) !=
                operator_id)
                continue;
        } else if (!n || tokens.identifier(n) != tokens.identifier(name)) {
            /* (only the definitions of that member: one whose name is not a
               token, a conversion's, is no member so named) */
            continue;
        }
        postponed_bodies[i].c = 0;
        if (define)
            /* the outcome is kept on the member and its refusals */
            (void)define_template_member(b.member_definition - 1,
                                         b.instantiation, true);
    }
}

/* the name a member definition's member is looked up by in the
   specialization: its identifier, or for an operator function the
   operator's name ([over.oper]/1: operator @ names the function; the
   definition's name token is then the keyword operator, which for a
   conversion function names it as its declaration did) */
uint32_t semantic_analysis::member_definition_lookup_id(
    const template_member_definition &o, token_index name)
{
    token_index op = 0;
    if (name &&
        syntax_parser.keyword_of(tokens[name]) == standard_keyword::operator_ &&
        name + 1 < o.definition.end_token() &&
        tokens[name + 1].kind == token_kind::operator_or_punctuator) {
        op = name;
    } else if (name) {
        /* (a conversion function is entered under the keyword's name) */
        return tokens.identifier(name);
    } else if (o.definition.is(syntax_kind::function_definition)) {
        SyntaxRef nested = out_of_class_nested(o.definition, none_value);
        if (nested && nested.end_token() + 1 < o.definition.end_token() &&
            syntax_parser.keyword_of(tokens[nested.end_token()]) ==
                standard_keyword::operator_)
            op = nested.end_token();
    }
    if (!op || op + 1 >= o.definition.end_token() ||
        tokens[op + 1].kind != token_kind::operator_or_punctuator)
        return 0;
    return operator_name(
        preprocessing_op_or_punc_primary(tokens[op + 1].op_or_punc));
}

/* the number of parameters an out-of-class function definition's
   declarator declares, or -1 when it is not read here ((void), a pack, a
   declarator not of the plain form): [dcl.fct]/4, its parameter-
   declaration-clause */
static int clause_parameters(SyntaxElement c)
{
    int count = 0;
    for (uint32_t i = 0; i < c.size(); i++) {
        SyntaxElement k = c[i];
        if (k.is_token()) {
            if (k.is(preprocessing_op_or_punc::ELLIPSIS))
                return -1;
            continue;
        }
        if (k.is(syntax_kind::parameter_declaration)) {
            count++;
            continue;
        }
        if (k.is(syntax_kind::parameter_declaration_list) ||
            k.is(syntax_kind::parameter_declaration_clause)) {
            int inner = clause_parameters(k);
            if (inner < 0)
                return -1;
            count += inner;
        }
    }
    return count;
}

int semantic_analysis::definition_parameter_count(SyntaxRef definition) const
{
    if (!definition.is(syntax_kind::function_definition) ||
        !out_of_class_nested(definition, none_value))
        return -1;
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    if (parts.size() < 2)
        return -1;
    DeclaratorParts d(parts[static_cast<uint32_t>(parts.size() - 2)]);
    if (!d.noptr || !d.direct)
        return -1;
    SyntaxRef n = d.noptr;
    for (uint32_t i = 0; i < n.size(); i++) {
        SyntaxElement c = n[i];
        if (!c.is(syntax_kind::parameters_and_qualifiers))
            continue;
        /* a parameter pack declares as many parameters as the
           specialization's pack has: any count */
        for (token_index k = c.first_token(); k < c.end_token(); k++)
            if (tokens[k].kind == token_kind::operator_or_punctuator &&
                is_operator(tokens[k], preprocessing_op_or_punc::ELLIPSIS))
                return -1;
        int count = clause_parameters(c);
        /* (void): no parameter, [dcl.fct]/4 */
        if (count == 1)
            for (uint32_t k = 0; k < c.size(); k++)
                if (!c[k].is_token() &&
                    c[k].first_token() + 1 == c[k].end_token() &&
                    tokens[c[k].first_token()].kind == token_kind::keyword &&
                    this->syntax_parser.keyword_of(
                        tokens[c[k].first_token()]) == standard_keyword::void_)
                    return -1;
        return count;
    }
    return -1;
}

/* whether a member the definition may define is needed: one named so in the
   specialization with its definition needed, or explicitly instantiated */
bool semantic_analysis::member_definition_wanted(const postponed_body &b)
{
    const template_member_definition o =
        template_member_definitions[b.member_definition - 1];
    token_index name = member_definition_name(o);
    uint32_t lookup_id = member_definition_lookup_id(o, name);
    if (!lookup_id)
        return true;
    entity_index scope =
        instantiations.at_index(b.instantiation).specialization;
    /* [temp.mem]/1, [basic.lookup.qual]/1: of S<T>::C::f the member is C's,
       C looked up in the specialization (not S's own member of that name) */
    if (SyntaxRef nested = out_of_class_nested(o.definition, none_value);
        nested && nested.size() == 4) {
        if (!nested[2].is_identifier())
            return true;
        lookup_result found = lookup_qualified(
            scope, tokens.identifier(nested[2].token()), lookup_filter::any);
        if (found.ambiguous || !found.entity ||
            entity_table[found.entity].kind != entity::Kind::class_type)
            return true;
        scope = found.entity;
    }
    /* (a virtual function is needed by the vtable, [temp.inst]/11; an
       explicit instantiation of the class defines its members, /10) */
    if (entity_table[scope].details().explicitly_instantiated ==
        entity_details::InstantiationKind::definition)
        return true;
    /* [temp.explicit]/11: an explicit instantiation declaration names a
       class whose vtable another unit emits: its virtual functions are not
       needed by one [impl.clang] */
    bool vtable_elsewhere =
        entity_table[scope].details().explicitly_instantiated ==
        entity_details::InstantiationKind::declaration;
    if (name && lookup_id == entity_table[scope].name) {
        if (entity_index d = entity_table[scope].details().destructor)
            if (entity_table[d].member_definition_needed ||
                (entity_table[d].virtual_ && !vtable_elsewhere) ||
                explicitly_instantiated(d) ==
                    entity_details::InstantiationKind::definition)
                return true;
        for (entity_index constructor : constructors_of(scope))
            if (entity_table[constructor].member_definition_needed ||
                explicitly_instantiated(constructor) ==
                    entity_details::InstantiationKind::definition)
                return true;
        return false;
    }
    entity_index first = entity_table.find(scope, lookup_id);
    /* (a constructor, destructor or operator is found by no such name here:
       defined with the unit) */
    if (!first || (entity_table[first].kind != entity::Kind::function &&
                   entity_table[first].kind != entity::Kind::variable))
        return true;
    /* (the overloads it may define: those with as many parameters, a
       definition declaring one function, [dcl.meaning]/1) */
    int written = definition_parameter_count(o.definition);
    for (entity_index overload : overloads_of(first)) {
        if (written >= 0 &&
            entity_table[overload].kind == entity::Kind::function &&
            type_table[entity_table[overload].type.unqualified()].kind ==
                type::Kind::function &&
            !type_table[entity_table[overload].type.unqualified()].variadic &&
            type_table[entity_table[overload].type.unqualified()]
                    .parameter_count != static_cast<uint32_t>(written))
            continue;
        if (entity_table[overload].member_definition_needed ||
            (entity_table[overload].virtual_ && !vtable_elsewhere) ||
            explicitly_instantiated(overload) ==
                entity_details::InstantiationKind::definition)
            return true;
    }
    return false;
}

void semantic_analysis::explicit_instantiation_record(entity_index e,
                                                      SyntaxRef declaration)
{
    explicit_instantiation_unit x;
    x.entity = e;
    x.declaration = declaration;
    explicit_instantiations.append(x);
}

/* (ill-formed outranks not analysed: the first of each is kept) */
void semantic_analysis::explicit_instantiation_verdict(entity_index e,
                                                       analysis_result r,
                                                       uint32_t failure,
                                                       bool argument_dependent)
{
    if (r == analysis_result::well_formed)
        return;
    for (explicit_instantiation_unit &x : explicit_instantiations) {
        if (x.entity != e || x.verdict == analysis_result::ill_formed)
            continue;
        if (r == analysis_result::ill_formed) {
            x.verdict = r;
            x.argument_dependent = argument_dependent;
            continue;
        }
        if (x.verdict == analysis_result::well_formed) {
            x.verdict = r;
            x.failure = failure;
        }
    }
}

/*
 * Whether the explicit instantiation's declaration takes the verdict of
 * the definitions it instantiated.  An ill-formed member body of a class
 * makes it ill-formed (clang's error is at the member, its note "in
 * instantiation ... requested here" at the explicit instantiation).  A
 * function's ill-formed body is the template's: instantiate_definition
 * gave the template's declaration its verdict, as clang reports an error
 * it finds before instantiation (a non-dependent one, [temp.res]/8) there
 * and no note; the analysis cannot tell the two kinds apart yet, and
 * taking it here makes declarations clang accepts ill-formed
 * (+33 we reject: CXX/drs/cwg2xx.cpp:753's pseudo-destructor, ...).  A
 * body the analysis does not
 * follow leaves the explicit instantiation not known to be well-formed;
 * taking every such body costs +464 unsupported against 163 agreeing
 * declarations, bodies refused for rules not written yet (over.match.oper,
 * temp.dep, temp.names, expr.type.conv, ...), so it is taken only for a
 * coroutine's, whose promise's members are looked up in the instantiated
 * body only ([dcl.fct.def.coroutine]/5, /6), until fewer bodies are
 * refused. [impl.clang]
 */
bool semantic_analysis::explicit_instantiation_takes_verdict(
    const explicit_instantiation_unit &x) const
{
    if (x.verdict == analysis_result::ill_formed)
        return x.argument_dependent;
    if (x.verdict != analysis_result::unsupported || !x.failure)
        return false;
    const char *rule = body_failures[x.failure - 1].subclause;
    return !strncmp(rule, "stmt.return.coroutine", 21) ||
           !strncmp(rule, "expr.await", 10) ||
           !strncmp(rule, "expr.yield", 10) ||
           !strncmp(rule, "dcl.fct.def.coroutine", 21);
}

/* [class.dtor]/15: a static data member defined here is destroyed at the
   program's end.  Asked for here, not at its declaration: its class may be
   completed only later (a specialization over the class that has the
   member).  Whether its destructor became needed */
bool semantic_analysis::static_member_destructor_needed(qualified_type type)
{
    while (type_table[type.unqualified()].kind == type::Kind::array)
        type = type_table[type.unqualified()].operand;
    const auto &object = type_table[type.unqualified()];
    if (object.kind != type::Kind::class_type)
        return false;
    entity_index destructor = entity_table[object.entity].details().destructor;
    if (!destructor || entity_table[destructor].member_definition_needed)
        return false;
    entity_table[destructor].member_definition_needed = true;
    return true;
}

/* [class.dtor]/12, [basic.def.odr]/8: the deallocation function a virtual
   destructor's class chose is odr-used where the destructor is defined:
   here by the deleting destructor, which the class's virtual table names.
   Whether it became needed */
bool semantic_analysis::deleting_destructor_needs(entity_index c)
{
    const dynamic_class *d = dynamic_of(c);
    if (!d || !d->deallocation ||
        entity_table[d->deallocation].member_definition_needed ||
        !virtual_table_needed(c))
        return false;
    entity_table[d->deallocation].member_definition_needed = true;
    return true;
}

/* [basic.def.odr]/11, [temp.inst]/4: a function whose definition the
   translation unit emits (one defined, its body analysed, and not an
   explicit instantiation declaration's specialization, [temp.explicit]/11;
   an inline function, an implicitly declared special member among them,
   is emitted only where it is used, [basic.def.odr]/11)
   odr-uses what its body uses: it is needed, so that the needs its body
   deferred (an instantiated body nothing was known to use,
   defer_needs_of_instantiated_body) are passed on.  Whether any became
   needed */
bool semantic_analysis::emitted_functions_needed()
{
    bool marked = false;
    /* OPTIMIZATION: the functions and variables made since the last call
       join the candidates; a function marked needed leaves them (each
       round of instantiate_pending walked every entity) */
    for (uint32_t i = emitted_scanned; i < entity_table.size(); i++) {
        entity::Kind k = entity_table[entity_index{i}].kind;
        if (k == entity::Kind::function || k == entity::Kind::variable)
            emitted_candidates.append(entity_index{i});
    }
    if (emitted_scanned < entity_table.size())
        emitted_scanned = static_cast<uint32_t>(entity_table.size());
    size_t kept = 0;
    for (size_t c = 0; c < emitted_candidates.size(); c++) {
        entity_index f = emitted_candidates[c];
        /* (the walk waits on memory: entities are large) */
        if (c + 16 < emitted_candidates.size())
            port::prefetch(&entity_table[emitted_candidates[c + 16]]);
        entity &x = entity_table[f];
        if (x.kind != entity::Kind::function || !x.member_definition_needed)
            emitted_candidates[kept++] = f;
        if (x.kind == entity::Kind::variable && x.defined &&
            !x.nonstatic_member && !x.automatic && x.enclosing &&
            entity_table[x.enclosing].kind == entity::Kind::class_type) {
            marked = static_member_destructor_needed(x.type) || marked;
            continue;
        }
        if (x.kind == entity::Kind::function && x.virtual_ &&
            x.special == entity::SpecialMember::destructor)
            marked = deleting_destructor_needs(x.enclosing) || marked;
        if (x.kind != entity::Kind::function || !x.defined ||
            x.member_definition_needed || x.member_body_deferred ||
            x.details().unsupported_body || x.deleted || x.implicit ||
            (x.inline_ && explicitly_instantiated(f) !=
                              entity_details::InstantiationKind::definition))
            continue;
        if (explicitly_instantiated(f) ==
            entity_details::InstantiationKind::declaration)
            continue;
        x.member_definition_needed = true;
        marked = true;
    }
    emitted_candidates.resize(kept);
    return marked;
}

/* [temp.point]/7, [basic.lookup.argdep]/4: "the lookup includes
   declarations visible at the point of instantiation": an instantiation made
   at the prefix's end does not see the translation unit's, so what it
   searched is kept */
void semantic_analysis::note_search(entity_index scope, uint32_t name) const
{
    uint64_t key = (uint64_t{scope.index()} << 32) | name;
    size_t low = 0, high = early_searched.size();
    while (low < high) {
        size_t mid = (low + high) / 2;
        if (early_searched[mid] < key)
            low = mid + 1;
        else
            high = mid;
    }
    if (low < early_searched.size() && early_searched[low] == key)
        return;
    early_searched.append(key);
    std::rotate(early_searched.begin() + low, early_searched.end() - 1,
                early_searched.end());
}

/* the declarations a namespace binds a name to, as one number */
uint64_t semantic_analysis::bound_signature(uint64_t key) const
{
    entity_index scope{static_cast<uint32_t>(key >> 32)};
    uint64_t signature = 0;
    for (entity_index e :
         overloads_of(entity_table.find(scope, static_cast<uint32_t>(key))))
        signature = signature * 1099511628211ULL + e.index() + 1;
    return signature;
}

void semantic_analysis::instantiate_so_far(bool all)
{
    all_instantiable_early = all;
    record_searches = all;
    instantiate_pending(false);
    all_instantiable_early = false;
    record_searches = false;
    for (uint64_t key : early_searched)
        early_found.append(bound_signature(key));
}

bool semantic_analysis::early_instantiation_changed() const
{
    if (later_partial_specialization)
        return true;
    for (size_t i = 0; i < early_found.size(); i++)
        if (bound_signature(early_searched[i]) != early_found[i])
            return true;
    for (size_t i = prefix_entities; i < entity_table.size(); i++) {
        const entity &x = entity_table[entity_index{static_cast<uint32_t>(i)}];
        /* an inline namespace joins its enclosing one's search */
        if (x.kind == entity::Kind::namespace_entity && x.inline_ &&
            x.enclosing && x.enclosing.index() < prefix_entities)
            return true;
    }
    return false;
}

/* [temp.point]/7: the definitions of the specializations used, after the
   translation unit's declarations (each may use more) */
void semantic_analysis::instantiate_pending(bool at_end)
{
    size_t next_definition = 0;
    bool progress;
    do {
        progress = emitted_functions_needed();
        progress = pass_deferred_needs() || progress;
        /* by index: a body's definition appends to postponed_bodies */
        for (size_t i = 0; i < postponed_bodies.size(); i++) {
            const postponed_body b = postponed_bodies[i];
            if (!at_end && b.c && !instantiable_early(b.declaration))
                continue;
            if (b.c && b.implicit) {
                postponed_bodies[i].c = {};
                instantiation_context context;
                enter_instantiation(context, b.scope, b.declaration);
                (void)implicit_definitions(b.c, b.body);
                leave_instantiation(context);
                progress = true;
                continue;
            }
            if (b.c && b.free_function) {
                if (!entity_table[b.function].member_definition_needed)
                    continue;
                postponed_bodies[i].c = {};
                entity_table[b.function].member_body_deferred = false;
                instantiation_context context;
                enter_instantiation(context, b.scope, b.declaration);
                for (uint32_t k = 0; k < b.parameter_count; k++)
                    function_parameters.append(
                        postponed_parameters[b.first_parameter + k]);
                last_declared = b.function;
                entity_table[b.function].defined = true;
                size_t unsupported_before = unsupported.size();
                analysis_result r = analyse_any_function_body(
                    b.body, b.body.function_definition().function_body());
                (void)defer_unsupported_body(b.body, b.function,
                                             unsupported_before, r);
                leave_instantiation(context);
                progress = true;
                continue;
            }
            if (b.c && b.member_definition) {
                if (b.function) {
                    if (!entity_table[b.function].member_definition_needed &&
                        !analysing_everything &&
                        explicitly_instantiated(b.function) !=
                            entity_details::InstantiationKind::definition)
                        continue;
                } else if (!analysing_everything &&
                           !member_definition_wanted(b)) {
                    continue;
                }
                postponed_bodies[i].c = 0;
                /* the outcome is kept on the member and its refusals */
                (void)define_template_member(b.member_definition - 1,
                                             b.instantiation, true);
                progress = true;
                continue;
            }
            /* (a virtual function's body waits for no use of its own: its
               class's virtual table needs it, [temp.inst]/11) */
            if (!b.c || (b.function && !entity_table[b.function].virtual_ &&
                         !analysing_everything &&
                         !entity_table[b.function].member_definition_needed &&
                         explicitly_instantiated(b.function) !=
                             entity_details::InstantiationKind::definition))
                continue;
            postponed_bodies[i].c = 0;
            if (b.function)
                entity_table[b.function].member_body_deferred = false;
            instantiation_context context;
            enter_instantiation(context, b.scope, b.declaration);
            /* [temp.explicit]/10: an explicit instantiation definition
               of the class instantiates the members defined at that
               point: one ill-formed for these arguments makes the
               explicit instantiation ill-formed, not the template */
            entity_index explicit_class = b.c;
            while (explicit_class &&
                   entity_table[explicit_class].kind ==
                       entity::Kind::class_type &&
                   entity_table[explicit_class]
                           .details()
                           .explicitly_instantiated !=
                       entity_details::InstantiationKind::definition)
                explicit_class = entity_table[explicit_class].enclosing;
            bool explicit_ =
                explicit_class &&
                entity_table[explicit_class].kind == entity::Kind::class_type;
            uint32_t failure = 0;
            uint32_t dependent_before = dependent_errors;
            uint32_t independent_before = independent_errors;
            analysis_result r = instantiated_member_body(
                b.c, b.body, b.function != 0 || explicit_, failure);
            /* (as instantiate_definition's) */
            bool dependent = dependent_errors > dependent_before &&
                             independent_errors == independent_before;
            leave_instantiation(context);
            if (explicit_)
                explicit_instantiation_verdict(explicit_class, r, failure,
                                               dependent);
            else if (r == analysis_result::ill_formed && dependent &&
                     b.function &&
                     entity_table[b.function].details().member_needed_by)
                use_ill_formed(
                    entity_table[b.function].details().member_needed_by);
            progress = true;
        }
        for (; next_definition < pending_definitions.size();
             next_definition++) {
            uint32_t index = pending_definitions[next_definition];
            if (!instantiations.at_index(index).pending)
                continue;
            entity_index t = instantiations.at_index(index).template_entity;
            const function_template ft =
                function_templates[entity_table[t].template_record];
            if (!at_end && !instantiable_early(ft.declaration))
                continue;
            if (!ft.definition) {
                instantiations.at_index(index).pending = false;
                continue;
            }
            /* the outcome is kept on the instantiation record */
            (void)instantiate_definition(ft.declaration, index);
            progress = true;
        }
    } while (progress);
    if (!at_end)
        return;
    /* [temp.explicit]/10, /12: an explicit instantiation definition
       instantiated the definitions it names, and takes their verdict */
    for (const explicit_instantiation_unit &x : explicit_instantiations) {
        if (!explicit_instantiation_takes_verdict(x))
            continue;
        for (analysed_declaration &d : declarations) {
            if (d.node != x.declaration ||
                d.result == analysis_result::ill_formed)
                continue;
            if (x.verdict == analysis_result::ill_formed) {
                d.result = analysis_result::ill_formed;
                continue;
            }
            unsupported.append(body_failures[x.failure - 1]);
            d.result = analysis_result::unsupported;
            d.first_unsupported = static_cast<uint32_t>(unsupported.size() - 1);
            d.has_unsupported = true;
        }
    }
    explicit_instantiations.clear();
    postponed_bodies.clear();
    postponed_bodies_by_key.clear();
    pending_definitions.clear();
}

/* the template parameters of function template record bound to the arguments
   of instantiation index in specialization e's scope: a definition may rename
   a declaration's */
void semantic_analysis::bind_specialization_parameters(entity_index e,
                                                       uint32_t record,
                                                       uint32_t index)
{
    const function_template ft =
        function_templates[template_ref::from_number(record)];
    const instantiation_record x = instantiations.at_index(index);
    for (uint32_t i = 0; i < ft.parameter_count && i < x.argument_count; i++)
        bind_template_argument(
            e, template_parameter_entities[ft.first_parameter + i],
            template_arguments[x.first_argument + i]);
}

/*
 * declare()'s part when the declarator is a specialization's
 * (instantiate): a function of the template's scope, with the template's
 * linkage ([basic.link]/3-5), its name not bound (a lookup of it finds the
 * template).  [basic.def.odr]/13 lets every translation unit that uses it
 * define it, as an inline function's: it is emitted where used, weak.
 * The template-parameters' names are bound in the function, so that its
 * body finds them (its parameter scope's enclosing scope is the function).
 */
analysis_result semantic_analysis::declare_specialization(
    SyntaxRef declaration, token_index id, qualified_type type,
    const specified &s, exception_specification exceptions,
    entity_index &declared_entity)
{
    uint32_t index = instantiating - 1;
    instantiating = 0;
    instantiation_record &record = instantiations.at_index(index);
    if (record.specialization) {
        /* the definition of a specialization whose declaration was
           instantiated before */
        declared_entity = record.specialization;
        bind_specialization_parameters(
            declared_entity,
            entity_table[record.template_entity].template_record.number(),
            index);
        return analysis_result::well_formed;
    }
    /* (a copy: making the entity can move the table) */
    const entity t = entity_table[record.template_entity];
    /* (a member function template is inline, [class.mfct]/1; the
       definition's declarator may leave out the inline of an earlier
       declaration, [dcl.inline]/5) */
    bool inline_ = s.inline_ || !is_namespace(t.enclosing);
    if ((inline_ && !t.inline_) || s.constexpr_ != t.constexpr_)
        return not_supported_because(
            declaration, "temp.inst",
            "a member function template definition whose inline or constexpr "
            "differs from its declaration");
    entity_index e =
        entity_table.make(entity::Kind::function, t.name, t.enclosing);
    entity_table[e].type = type;
    /* [temp.inst]/15: the specification its declarator's substitution
       gave */
    entity_table[e].exceptions =
        resolved_exceptions(exceptions, type, s.gnu_flags);
    entity_table[e].linkage_of_name = t.linkage_of_name;
    if (type_without_external_linkage(type, false, true))
        entity_table[e].linkage_of_name = entity::Linkage::internal;
    entity_table[e].inline_ = true;
    /* (vague linkage, [temp.inst]: inline in its own right only when
       the template is, [dcl.inline]) */
    entity_table[e].inline_for_linkage =
        (!t.inline_ || t.inline_for_linkage) && !t.constexpr_;
    entity_table[e].constexpr_ = t.constexpr_;
    entity_table[e].immediate = t.immediate;
    entity_table[e].operator_function = t.operator_function;
    entity_table[e].conversion_function = t.conversion_function;
    entity_table.set(entity_table[e], &entity_details::implemented,
                     t.details().implemented);
    entity_table[e].instantiation = instantiation_ref::at(index);
    /* a member function template's specialization: a member function of
       its class ([temp.mem]) */
    entity_table[e].nonstatic_member = t.nonstatic_member;
    entity_table[e].explicit_object = t.explicit_object;
    entity_table[e].member_cv = t.member_cv;
    entity_table[e].member_ref = t.member_ref;
    entity_table[e].access = t.access;
    entity_table[e].special = t.special;
    /* [dcl.fct.spec]/2: a dependent condition is the specialization's own */
    entity_table[e].explicit_ = t.explicit_;
    if (t.explicit_dependent)
        entity_table[e].explicit_ = s.explicit_;
    entity_table.add_declaration(e, declaration);
    const function_template ft = function_templates[t.template_record];
    entity_table[e].gnu_flags = ft.gnu_flags;
    if (ft.enable_if)
        entity_table.set(entity_table[e], &entity_details::enable_if,
                         ft.enable_if);
    entity_table[e].abi_tag = ft.abi_tag;
    for (uint32_t i = 0; i < ft.parameter_count; i++) {
        uint32_t name =
            entity_table[template_parameter_entities[ft.first_parameter + i]]
                .name;
        entity_table.bind(e, name, entity_table.find(current_scope, name));
    }
    record.specialization = e;
    declared_name d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = e;
    /* (clang's specialization is declared where its template is defined,
       which a template declared before is not yet: no name to claim) */
    d.id = id;
    if (!ft.definition)
        d.id = 0;
    d.kind = entity::Kind::function;
    d.type = type;
    d.claimable = false;
    declared_names.append(d);
    declared_entity = e;
    return analysis_result::well_formed;
}

/*
 * declare()'s part for the variable of a variable template's
 * specialization (instantiate_variable): of the template's namespace, its
 * name not bound there, inline ([temp.inst]/7's implicit instantiation,
 * which clang emits linkonce_odr where used).
 */
analysis_result semantic_analysis::declare_variable_specialization(
    SyntaxRef declaration, qualified_type type, const specified &s,
    entity_index &declared_entity)
{
    uint32_t index = variable_instantiating - 1;
    variable_instantiating = 0;
    /* (a copy: making the entity can move the table) */
    const entity t =
        entity_table[instantiations.at_index(index).template_entity];
    bool explicit_ = instantiations.at_index(index).explicit_specialization;
    if ((s.constexpr_ != t.constexpr_ && !explicit_) || s.extern_ || s.typedef_)
        return not_supported_because(
            declaration, "temp.inst",
            "a variable template definition declared extern or typedef, or "
            "differing in constexpr");
    entity_index e =
        entity_table.make(entity::Kind::variable, t.name, t.enclosing);
    entity_table[e].type = type;
    entity_table[e].linkage_of_name = t.linkage_of_name;
    if (s.static_ || type_without_external_linkage(type))
        entity_table[e].linkage_of_name = entity::Linkage::internal;
    /* ([temp.expl.spec]/12: an explicit specialization's as declared) */
    /* ([dcl.constexpr]/1: a static data member declared constexpr is
       inline) */
    bool constexpr_member =
        s.constexpr_ && t.enclosing &&
        entity_table[t.enclosing].kind == entity::Kind::class_type;
    entity_table[e].inline_ = !explicit_ || s.inline_ || constexpr_member;
    entity_table[e].constexpr_ = s.constexpr_;
    /* [temp.inst]/3: a specialization of a variable template whose
       declaration is no definition (a static data member template not
       defined) is an implicit instantiation of no definition: an external
       reference */
    entity_table[e].defined = explicit_ || t.defined;
    if (!entity_table[e].defined)
        entity_table[e].inline_ = false;
    entity_table[e].instantiation = instantiation_ref::at(index);
    entity_table.add_declaration(e, declaration);
    set_instantiation_specialization(index, e);
    declared_name d;
    d.declaration = declaration;
    d.outermost = current_declaration;
    d.entity = e;
    d.id = 0;
    d.kind = entity::Kind::variable;
    d.type = type;
    d.claimable = false;
    declared_names.append(d);
    declared_entity = e;
    return analysis_result::well_formed;
}

bool semantic_analysis::enumerator_value(entity_index e,
                                         uint64_t &magnitude) const
{
    const entity &x = entity_table[e];
    magnitude = x.value;
    fundamental_type underlying = fundamental_of(x.type);
    const struct type &record = type_table[x.type.unqualified()];
    if (record.kind == type::Kind::enumeration)
        underlying = as_enumeration(x.type)->underlying();
    if (!fundamental_type_is_signed(tokens.files.behavior, underlying) ||
        static_cast<int64_t>(x.value) >= 0)
        return false;
    magnitude = 0 - x.value;
    return true;
}

bool semantic_analysis::specialization_value(entity_index e, uint32_t i,
                                             uint64_t &magnitude,
                                             bool &negative,
                                             uint32_t &parameter,
                                             uint32_t element) const
{
    const template_argument &a =
        specialization_template_argument(e, i, element);
    magnitude = a.value;
    negative = false;
    parameter = 0;
    if (a.kind != template_argument::kind_t::value)
        return false;
    /* (a value-dependent expression: not mangled yet) */
    if (a.template_entity &&
        entity_table[a.template_entity].kind == entity::Kind::dependent_value)
        return false;
    if (a.template_entity) {
        parameter = static_cast<uint32_t>(a.value) + 1;
        return true;
    }
    if (fundamental_type_is_signed(tokens.files.behavior,
                                   fundamental_of(a.type)) &&
        static_cast<int64_t>(a.value) < 0) {
        negative = true;
        magnitude = 0 - a.value;
    }
    return true;
}

bool semantic_analysis::specialization_dependent_value(entity_index e,
                                                       uint32_t i,
                                                       uint32_t element) const
{
    const template_argument &a =
        specialization_template_argument(e, i, element);
    return a.kind == template_argument::kind_t::value && a.template_entity &&
           entity_table[a.template_entity].kind ==
               entity::Kind::dependent_value;
}

bool semantic_analysis::dependent_parameter_type(entity_index t, uint32_t i,
                                                 qualified_type &type) const
{
    for (uint32_t k = template_record(t).number(); k;
         k = templates_by_entity.after(k)) {
        const function_template &ft =
            function_templates[template_ref::from_number(k)];
        if (i >= ft.parameter_count)
            continue;
        const entity &p =
            entity_table[template_parameter_entities[ft.first_parameter + i]];
        /* [impl.clang]: a parameter declared with a placeholder
           (template <auto V>) is mangled as one of a dependent type,
           "Tn" "Da" ([dcl.type.auto.deduct]/2) */
        bool placeholder =
            type_table[p.type.unqualified()].kind == type::Kind::placeholder;
        if (p.kind != entity::Kind::none ||
            !(placeholder || depends_on_template_parameter(p.type)))
            return false;
        type = p.type;
        return true;
    }
    return false;
}

SyntaxRef semantic_analysis::parameter_type_constraint(entity_index t,
                                                       uint32_t i) const
{
    for (uint32_t k = template_record(t).number(); k;
         k = templates_by_entity.after(k)) {
        const function_template &ft =
            function_templates[template_ref::from_number(k)];
        if (i >= ft.parameter_count)
            continue;
        template_parameter_parts x;
        if (!template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], x))
            return 0;
        return x.constraint;
    }
    return 0;
}

bool semantic_analysis::specialization_template_name(entity_index e, uint32_t i,
                                                     entity_index &named,
                                                     uint32_t &parameter,
                                                     uint32_t element) const
{
    const template_argument &a =
        specialization_template_argument(e, i, element);
    named = 0;
    parameter = 0;
    if (a.kind != template_argument::kind_t::template_name)
        return false;
    named = entity_index_in(a.value);
    if (a.template_entity) {
        named = a.template_entity;
        parameter = static_cast<uint32_t>(a.value) + 1;
    }
    return true;
}

bool semantic_analysis::specialization_address(entity_index e, uint32_t i,
                                               entity_index &object,
                                               bool &reference,
                                               uint32_t element) const
{
    const template_argument &a =
        specialization_template_argument(e, i, element);
    object = 0;
    reference = false;
    if (a.kind != template_argument::kind_t::value || a.template_entity ||
        !a.value || !address_parameter_type(a.type))
        return false;
    object = entity_index_in(a.value);
    reference =
        type_table[a.type.unqualified()].kind == type::Kind::lvalue_reference;
    return true;
}

/*
 * The analysis's state around one instantiation ([temp.inst]): what the
 * template's declaration is analysed in (scope, declaration's tokens as the
 * lookup horizon, no class being defined, no function, no condition or
 * unevaluated operand) and, on leaving, the state of the use again, the
 * claims of the template's expressions dropped.  The caller sets which
 * instantiation is being made (instantiating, class_instantiating,
 * variable_instantiating) and anything else between the two.
 */
void semantic_analysis::enter_instantiation(instantiation_context &c,
                                            entity_index scope,
                                            SyntaxRef declaration)
{
    c.scope = current_scope;
    c.defining_class = defining_class;
    c.explicit_declaration_names = explicit_declaration_names;
    c.last_declared = last_declared;
    c.member_scope = template_member_scope;
    c.declaration = current_declaration;
    c.horizon = lookup_horizon;
    c.callee = overloaded_callee;
    c.function_cv = function_cv;
    c.function_ref = function_ref;
    c.instantiating = instantiating;
    c.class_instantiating = class_instantiating;
    c.variable_instantiating = variable_instantiating;
    c.unevaluated = unevaluated;
    c.unevaluated_operator = unevaluated_operator;
    c.default_argument_unevaluated = default_argument_unevaluated;
    c.default_argument_substituting = default_argument_substituting;
    default_argument_unevaluated = 0;
    default_argument_substituting = 0;
    c.access = declaration_access;
    c.in_condition = in_condition;
    c.claimable = declarations_claimable;
    c.expanding = expanding;
    c.function = std::move(function_state);
    function_state = function_context();
    c.parameters =
        static_cast<owned_array<parameter_meaning> &&>(function_parameters);
    c.expressions_before = expressions.size();
    c.uses_before = name_uses.size();
    c.argument_named = argument_named;
    /* [temp.inst]/2: an explicit instantiation directive defines the
       specialization it names; what the definitions instantiated for it
       only name is not defined */
    c.explicit_instantiating = explicit_instantiating;
    explicit_instantiating = false;
    c.require_complete = require_complete_class;
    /* a lambda in the instantiated definition is not the member's
       (lambda_expression_analysed) */
    c.initialized_member = initialized_member;
    initialized_member = entity_index();
    /* [expr.prim.lambda.closure]/1: each lambda-expression of the
       instantiated definition is its own, not the one of the declaration
       or deduction whose initializer asked for it: a closure kept for that
       one is not reused (Map<K, V>::keys()'s lambda in Map<int, Summary> and
       Map<int, long> named from one initializer) */
    c.closure_reuse = closure_reuse;
    closure_reuse = entity_index();
    /* the skip is the defined member's body's: not one this instantiates
       (a member's = default definition has none of its own) */
    c.skip_unneeded_member_body = skip_unneeded_member_body;
    skip_unneeded_member_body = false;
    require_complete_class = 0;
    c.dependent_errors = dependent_errors;
    c.independent_errors = independent_errors;
    /* [temp.pre]/6: "A template ... shall not have C language linkage":
       what an instantiation declares has the linkage of the template's
       definition, not of the linkage-specification the use is in (libc++'s
       __wrap_iter friend operator templates instantiated in the body of
       an extern "C" function, LLVM's optMain) */
    c.c_language = c_language;
    c.linkage_without_braces = linkage_without_braces;
    c.linkage_direct_specifiers = linkage_direct_specifiers;
    c_language = false;
    linkage_without_braces = false;
    linkage_direct_specifiers = false;
    argument_named = false;
    current_scope = scope;
    current_declaration = declaration;
    lookup_horizon = horizon_of(declaration);
    defining_class = 0;
    /* [temp.spec]/6 exempts the names of the explicit declaration itself,
       not those of the declarations it instantiates */
    explicit_declaration_names = false;
    in_condition = false;
    overloaded_callee = 0;
    declarations_claimable = false;
    unevaluated = 0;
    /* [expr.prim.lambda.closure]/1: a lambda in the instantiated body is in
       the function's own evaluated context, not the operand that asked */
    unevaluated_operator = 0;
    instantiation_depth++;
}

void semantic_analysis::leave_instantiation(instantiation_context &c)
{
    instantiation_depth--;
    /* [temp.inst]/1 (an error of an instantiation the enclosing construct asked for with
       a template argument of its own is that construct's dependent one) */
    if (c.argument_named) {
        dependent_errors += independent_errors - c.independent_errors;
        independent_errors = c.independent_errors;
    }
    argument_named = c.argument_named;
    c_language = c.c_language;
    linkage_without_braces = c.linkage_without_braces;
    linkage_direct_specifiers = c.linkage_direct_specifiers;
    explicit_instantiating = c.explicit_instantiating;
    require_complete_class = c.require_complete;
    initialized_member = c.initialized_member;
    closure_reuse = c.closure_reuse;
    skip_unneeded_member_body = c.skip_unneeded_member_body;
    current_scope = c.scope;
    defining_class = c.defining_class;
    explicit_declaration_names = c.explicit_declaration_names;
    last_declared = c.last_declared;
    template_member_scope = c.member_scope;
    current_declaration = c.declaration;
    lookup_horizon = c.horizon;
    overloaded_callee = c.callee;
    function_cv = c.function_cv;
    function_ref = c.function_ref;
    instantiating = c.instantiating;
    class_instantiating = c.class_instantiating;
    variable_instantiating = c.variable_instantiating;
    unevaluated = c.unevaluated;
    unevaluated_operator = c.unevaluated_operator;
    default_argument_unevaluated = c.default_argument_unevaluated;
    default_argument_substituting = c.default_argument_substituting;
    declaration_access = c.access;
    in_condition = c.in_condition;
    declarations_claimable = c.claimable;
    expanding = c.expanding;
    function_state = std::move(c.function);
    function_parameters =
        static_cast<owned_array<parameter_meaning> &&>(c.parameters);
    expressions.resize(c.expressions_before);
    drop_instantiation_uses(c.uses_before);
}

void semantic_analysis::instantiations_specializing(
    entity_index f, owned_array<uint32_t> &out) const
{
    out.clear();
    instantiations_by_specialization.update(
        instantiations,
        [](const instantiation_record &x) { return x.specialization; });
    late_specializations_by_entity.update(
        late_specializations,
        [](const late_specialization &l) { return l.specialization; });
    for (uint32_t i = instantiations_by_specialization.first(f); i;
         i = instantiations_by_specialization.after(i))
        out.append(i - 1);
    for (uint32_t i = late_specializations_by_entity.first(f); i;
         i = late_specializations_by_entity.after(i))
        out.append(late_specializations[i - 1].index);
    std::sort(out.begin(), out.begin() + out.size());
    size_t kept = 0;
    for (size_t i = 0; i < out.size(); i++)
        if ((!kept || out[kept - 1] != out[i]) &&
            instantiations.at_index(out[i]).specialization == f)
            out[kept++] = out[i];
    out.resize(kept);
}

} // namespace cplusplus
