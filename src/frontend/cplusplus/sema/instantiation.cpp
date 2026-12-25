/*
 * instantiation.cpp: an instantiation as a recorded unit.
 *
 * [temp.inst]/2: "the class template specialization is implicitly
 * instantiated when the specialization is referenced in a context that
 * requires a completely-defined object type".  Each instantiation is to be
 * recorded with its key (the template and its arguments) and everything it
 * read from outside itself (lookups, overload sets, the specializations
 * visible): semantic_analysis::instantiations and instantiation_inputs.
 * An instantiation cache, a later step, checks that record before it
 * reuses a result.  No template is instantiated yet.
 */
#include <algorithm>
#include "common/hash.h"
#include "common/keep-extremum.h"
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
AnalysisResult
SemanticAnalysis::instantiate(SyntaxRef at, sema::TemplateName template_entity,
                              const TemplateArgument *arguments, uint32_t count,
                              Optional<sema::Declared> &specialization)
{
    /* this specialization is a candidate's; what substituting its
       signature instantiates is not */
    bool candidate = collecting_candidates;
    ScopedValue<bool> nested(collecting_candidates, false);
    /* (a member declarator analysed again, whose noexcept-specifier or
       default argument names this specialization, is not this
       declaration: its trailing return type is applied) */
    ScopedValue<bool> own_declaration(reanalysing_member_declarator, false);
    specialization = {};
    const Entity t = entity_table[template_entity];
    if (t.kind != Entity::Kind::TemplateEntity || !t.template_record)
        return not_supported_because(at, "temp.inst",
                                     "an instantiation of an entity that is no "
                                     "template with a recorded pattern");
    const FunctionTemplate ft = function_templates[t.template_record];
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
        ScopedValue<unsigned> deeper(signature_depth, signature_depth + 1);
        index = record_instantiation(ft, arguments, count);
        /* the declaration: the declarator, where its types are the
           arguments' */
        auto d_syntax = ft.declarator;
        /* (a member template's attributes: clang::reinitializes is without
           effect there) */
        ScopedValue member_attributes(
            in_member_declaration,
            !is_namespace(
                declared_or_none(entity_table[template_entity].enclosing)));
        uint32_t d_skip = leading_gnu_attributes(ft.declarator);
        sema::Scope saved_scope = current_scope;
        Qualifiers saved_cv = function_cv;
        RefQualifier saved_ref = function_ref;
        OwnedArray<ParameterMeaning> saved_parameters =
            static_cast<OwnedArray<ParameterMeaning> &&>(function_parameters);
        size_t expressions_before = expressions.size();
        size_t uses_before = name_uses.size();
        current_scope = instantiations.at_index(index).scope.value();
        if (instantiations.at_index(index).declaration_scope)
            current_scope = scope_at(
                index_of(instantiations.at_index(index).declaration_scope));
        /* [temp.res]/10: the declaration's names that do not depend on a
           parameter are those in scope at the template's declaration, not
           at the call (or the constraint) that asks for the
           specialization */
        TokenIndex saved_horizon = lookup_horizon;
        lookup_horizon = horizon_of(ft.declaration);
        Optional<AnalysedDeclaration &> saved_analysing = analysing;
        analysing = none_value;
        /* (a pack expansion's pattern that names the template: its own
           packs are not the pattern's) */
        bool saved_expanding = expanding;
        expanding = false;
        Specified s;
        DeclaratorMeaning m;
        placeholder_allowed = true;
        /* (a constructor template's: no type, the decl-specifier-seq
           optional, [class.ctor]/1) */
        bool specifiers = first_element(d_syntax.elements(d_skip))
                              .is(SyntaxKind::DeclSpecifierSeq);
        bool constructor = t.special == Entity::SpecialMember::Constructor;
        SyntaxRef conversion;
        if (!is_namespace(declared_or_none(t.enclosing)))
            conversion = conversion_function_id_of(ft.declarator);
        AnalysisResult r = AnalysisResult::WellFormed;
        bool lambda = ft.declarator.is(SyntaxKind::LambdaExpression);
        /* [temp.deduct.guide]/1: a deduction guide's function type, its
           parameters returning the class template's specialization */
        bool guide = ft.guide_of != 0;
        QualifiedType lambda_type;
        /* the stage that failed, for the refusal's detail below */
        enum {
            GuideType,
            LambdaStage,
            ConstructorStage,
            SpecifierStage,
            ConversionStage,
            DeclaratorStage,
            DeclareStage
        };
        unsigned stage = SpecifierStage;
        /* [temp.deduct]/8: "Access checking is done as part of the
           substitution process", in the template's context: the template
           is a friend of the class that befriends it ([temp.friend]/3) */
        ScopedValue<Optional<sema::Scope>> access(
            access_class, optional_scope(template_entity));
        ScopedValue own_access(unrelated_access_context, false);
        if (guide && ft.implicit_guide) {
            stage = GuideType;
            r = implicit_guide_type(ft, arguments, at, lambda_type);
        } else if (guide) {
            stage = GuideType;
            r = deduction_guide_type(ft.declarator, lambda_type);
        } else if (lambda) {
            stage = LambdaStage;
            r = lambda_specialization(ft.declarator, false, lambda_type, {});
        } else if (constructor && specifiers) {
            stage = ConstructorStage;
            r = constructor_specifiers(first_element(d_syntax.elements(d_skip)),
                                       s);
        } else if (specifiers) {
            ScopedValue friend_ok(friend_allowed, ft.friend_class.has_value());
            ScopedValue explicit_ok(explicit_allowed,
                                    explicit_allowed || conversion);
            r = decl_specifier_seq(first_element(d_syntax.elements(d_skip)), s,
                                   false);
        }
        QualifiedType type = s.type;
        if (r == AnalysisResult::WellFormed && conversion) {
            stage = ConversionStage;
            r = conversion_type(conversion, type);
        }
        if (guide)
            type = lambda_type;
        if (lambda) {
            type = lambda_type;
            s.constexpr_ = t.constexpr_;
        }
        if (r == AnalysisResult::WellFormed && !lambda && !guide) {
            function_cv = cv_none;
            function_ref = RefQualifier::None;
            stage = DeclaratorStage;
            /* (a member function template's cv-qualifier-seq,
               [temp.mem]) */
            member_template_declarator(
                2 * !is_namespace(declared_or_none(t.enclosing)));
            ScopedValue<bool> own_declarator(substituting_function_declarator,
                                             true);
            if (constructor)
                r = constructor_template_declarator(
                    ft.declarator,
                    first_element(d_syntax.elements(d_skip + specifiers)), type,
                    m);
            else
                r = declarator(
                    ft.declarator,
                    first_element(d_syntax.elements(d_skip + specifiers)), type,
                    m);
            member_template_declarator(0);
        }
        Optional<sema::Declared> e;
        if (r == AnalysisResult::WellFormed) {
            stage = DeclareStage;
            /* (the instantiation this one is made for, a member's
               declarator naming this specialization in its
               trailing-return-type, is still being made afterwards) */
            const uint32_t outer = instantiating;
            instantiating = index + 1;
            r = declare_specialization(ft.declarator, m.id, type, s,
                                       m.exceptions, e);
            instantiating = outer;
            if (r == AnalysisResult::WellFormed && constructor)
                entity_table[e].explicit_ = s.explicit_;
            if (r == AnalysisResult::WellFormed && ft.friend_class &&
                ft.friend_defined_in_class && ft.definition) {
                entity_table[e].inline_ = true;
                friend_definitions.append(
                    {.definition = ft.definition,
                     .function = function_of(index_of(e)),
                     .granting = ft.friend_class.value()});
            }
        }
        /* [dcl.fct.def.delete]/2: a specialization of a deleted template
           is deleted from its declaration on, a call of it ill-formed;
           its definition is the deleted definition */
        if (r == AnalysisResult::WellFormed && ft.definition && !lambda &&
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
        if (r == AnalysisResult::WellFormed && ft.default_arguments) {
            size_t unsupported_before = unsupported.size();
            /* (nor are its diagnostics the program's: a map's
               `= key_compare()` of a comparison without a default
               constructor) */
            /* (those another declaration than ft.declarator gave) */
            for (const TemplateDefaultArgument &d : template_default_arguments)
                if (d.template_index == t.template_record.number() &&
                    d.parameter < function_parameters.size() &&
                    !function_parameters[d.parameter].default_argument)
                    function_parameters[d.parameter].default_argument =
                        d.argument;
            /* one default that is ill-formed for these arguments (a
               lambda's `Compare comp = {}`) leaves the ones after it: a
               call that passes that argument takes them */
            AnalysisResult checked = AnalysisResult::IllFormed;
            for (size_t skip = 0; checked != AnalysisResult::WellFormed &&
                                  skip < function_parameters.size();
                 skip++) {
                if (skip) {
                    if (!function_parameters[skip - 1].default_argument)
                        continue;
                    function_parameters[skip - 1].default_argument = {};
                    bool left = false;
                    for (const ParameterMeaning &p : function_parameters)
                        if (p.default_argument)
                            left = true;
                    if (!left)
                        break;
                }
                SubstitutionMark default_mark = mark_substitution();
                substituting++;
                checked = default_arguments(ft.declarator, e.value(),
                                            Entity::Kind::Function, true);
                substituting--;
                if (checked != AnalysisResult::WellFormed) {
                    undo_substitution(default_mark);
                    unsupported.resize(unsupported_before);
                }
            }
            if (checked != AnalysisResult::WellFormed)
                entity_table[e].unknown_defaults = true;
            /* [temp.inst]/12: the only default there is ill-formed: a call
               that needs it is */
            size_t with_default = 0;
            for (const ParameterMeaning &p : function_parameters)
                if (p.default_argument)
                    with_default++;
            /* (an argument's class not complete yet may be for a later
               call that needs the default) */
            bool incomplete = false;
            for (uint32_t i = 0; i < count; i++) {
                if (arguments[i].kind != TemplateArgument::KindT::Type)
                    continue;
                const struct Type given =
                    type_table[arguments[i].type.unqualified()];
                if (given.kind == Type::Kind::ClassType &&
                    !entity_table[given.entity].details().size)
                    incomplete = true;
            }
            if (checked == AnalysisResult::IllFormed && with_default == 1 &&
                !incomplete)
                entity_table[e].defaults_ill_formed = true;
        }
        current_scope = saved_scope;
        lookup_horizon = saved_horizon;
        analysing = saved_analysing;
        expanding = saved_expanding;
        function_cv = saved_cv;
        function_ref = saved_ref;
        function_parameters =
            static_cast<OwnedArray<ParameterMeaning> &&>(saved_parameters);
        expressions.resize(expressions_before);
        name_uses.resize(uses_before);
        if (r == AnalysisResult::IllFormed && substituting) {
            /* [temp.deduct]/8: "If a substitution results in an invalid
               type or expression, type deduction fails." (the caller
               takes the diagnostics back) */
            instantiations.at_index(index).substitution_failed = true;
            failed_stage = static_cast<uint8_t>(stage);
            instantiations.at_index(index).failed_stage = failed_stage;
            instantiations.at_index(index).enable_if_failed = enable_if_failed;
            return r;
        }
        /* [temp.explicit]/1: an explicit instantiation whose
           specialization's declaration is ill-formed is, with the error
           reported (a call's deduction fails instead, below) */
        if (r == AnalysisResult::IllFormed && explicitly_instantiating &&
            !diagnostics.suppressed)
            return r;
        if (r != AnalysisResult::WellFormed)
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
            if (r == AnalysisResult::IllFormed)
                return ill_formed(at, details[stage], "temp.deduct");
            return not_supported_because(at, "temp.deduct", details[stage]);
        }
    }
    if (instantiations.at_index(index).substitution_failed) {
        if (substituting) {
            failed_stage = instantiations.at_index(index).failed_stage;
            enable_if_failed = instantiations.at_index(index).enable_if_failed;
            return AnalysisResult::IllFormed;
        }
        return not_supported_because(
            at, "temp.deduct",
            "a use of a specialization whose substitution failed before");
    }
    specialization =
        declared_or_none(instantiations.at_index(index).specialization);
    if (!specialization) {
        /* [temp.deduct]/8: the specialization's own declaration, whose
           substitution asks for it again (nlohmann's from_json_fn through
           a decltype of its return type): no function to call, so the
           substitution fails */
        if (substituting)
            return AnalysisResult::IllFormed;
        return not_supported_because(
            at, "temp.inst", "an instantiation that left no specialization");
    }
    InstantiationRecord &x = instantiations.at_index(index);
    /* [ext.clang] a call of a C++ library builtin is the builtin's: its
       definition is not instantiated */
    if (needed && resolving_calls &&
        cxx_library_builtin(function_or_variable_of(index_of(specialization))))
        needed = false;
    /* [dcl.spec.auto]/12: "Return type deduction for a templated function
       with a placeholder in its declared type occurs when the definition
       is instantiated even if the function body contains a return
       statement with a non-type-dependent operand"; a use of a
       specialization whose return type is not deduced yet instantiates
       its definition there, in an unevaluated operand too */
    bool deducing =
        !candidate &&
        contains_placeholder(signature(index_of(specialization)).result());
    if (needed && x.pending && !quiet_member_bodies)
        x.quiet = false;
    /* [impl.clang] a constexpr specialization queued when its template had
       no definition is instantiated at a later use that sees one (clang
       does not defer constexpr functions) */
    bool late_constexpr = needed && x.pending && t.constexpr_ && ft.definition;
    if (x.defined || x.defining ||
        (!deducing && (!needed || (x.pending && !late_constexpr))))
        return AnalysisResult::WellFormed;
    /* [temp.inst]/4: an implicitly-declared special member is not defined
       until it is odr-used; defer instantiating specializations it calls
       until pass_deferred_needs marks them needed */
    if (!deducing && needs_deferred_by &&
        entity_table[needs_deferred_by.value()].implicit) {
        mark_needed(function_or_variable_of(index_of(specialization)));
        return AnalysisResult::WellFormed;
    }
    /* (a template declared, not yet defined: its definition may come
       later, [temp.point]/7) */
    if ((!t.constexpr_ && !deducing) || !ft.definition) {
        want_definition(x, index);
        return AnalysisResult::WellFormed;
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
AnalysisResult
SemanticAnalysis::need_specialization_definition(SyntaxRef at, sema::Function f)
{
    if (!entity_table[f].instantiation || unevaluated)
        return AnalysisResult::WellFormed;
    uint32_t idx = entity_table[f].instantiation.index();
    InstantiationRecord &rec = instantiations.at_index(idx);
    const Entity tmpl = entity_table[rec.template_entity];
    const FunctionTemplate ft = function_templates[tmpl.template_record];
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
        return AnalysisResult::WellFormed;
    if (needs_deferred_by && entity_table[needs_deferred_by.value()].implicit) {
        mark_needed(f);
        return AnalysisResult::WellFormed;
    }
    if (!tmpl.constexpr_ || !ft.definition) {
        want_definition(rec, idx);
        return AnalysisResult::WellFormed;
    }
    rec.quiet = quiet_member_bodies != 0;
    if (!instantiation_depth && !rec.wanted_by && !explicit_declaration_names)
        rec.wanted_by = current_declaration;
    return instantiate_definition(at, idx);
}

/* [temp.point]/7: the definition of specialization index waits for the end
   of the translation unit; quiet while only quiet member bodies want it */
void SemanticAnalysis::want_definition(InstantiationRecord &x, uint32_t index)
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

void SemanticAnalysis::use_ill_formed(SyntaxRef d)
{
    /* (the declaration under analysis, a constexpr specialization's
       definition instantiated at its use: ill-formed when it ends) */
    if (analysing && (analysing->node == d ||
                      (analysing->node.first_token() <= d.first_token() &&
                       d.end_token() <= analysing->node.end_token())))
        analysing->recovered = true;
    /* (d is a member function's definition inside a class: the class's
       declaration, the one that holds it, is the use that [impl.clang] rejects) */
    for (AnalysedDeclaration &x : declarations)
        if (x.result == AnalysisResult::WellFormed &&
            (x.node == d || (x.node.first_token() <= d.first_token() &&
                             d.end_token() <= x.node.end_token())))
            x.result = AnalysisResult::IllFormed;
}

/*
 * [temp.inst]/4: a definition that only a member body analysed quietly
 * wanted (instantiated_member_body) is no use of the specialization: its
 * being ill-formed, or needing rules not written yet, is not the
 * template's.  The specialization is left as if never instantiated, so a
 * use found later instantiates it again, with its diagnostics; the result
 * goes back to the quiet body, which fails with it.
 */
AnalysisResult SemanticAnalysis::quiet_definition_failed(
    SyntaxRef at, uint32_t index, AnalysisResult r,
    Optional<const UnsupportedConstruct &> cause)
{
    InstantiationRecord &x = instantiations.at_index(index);
    x.defined = false;
    x.quiet = false;
    entity_table[x.specialization].defined = false;
    /* (no definition: what the failed analysis made of its body is not
       its semantic tree) */
    entity_table[x.specialization].definition = {};
    size_t kept = 0;
    for (auto &definition : definitions)
        if (definition.entity != x.specialization)
            definitions[kept++] = definition;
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
                     &EntityDetails::unsupported_body, body_failures.size());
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
bool SemanticAnalysis::instantiations_too_deep() const
{
    return instantiation_depth >= 1024 || port::stack_guard_low();
}

AnalysisResult SemanticAnalysis::instantiate_definition(SyntaxRef at,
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
    sema::Declared template_entity =
        instantiations.at_index(index).template_entity.value();
    const FunctionTemplate ft =
        function_templates[entity_table[template_entity].template_record];
    size_t unsupported_before = unsupported.size();
    uint32_t hidden_before = horizon_hidden;
    bool quiet = instantiations.at_index(index).quiet;
    /* [impl.clang] one that only bodies nobody uses ask for (a member template called
       by an unused constructor, deque's __append) is as quiet, and its
       needs wait as theirs do (not an implicit member's, whose errors
       clang reports) */
    sema::Declared spec =
        declared_of(instantiations.at_index(index).specialization);
    if (!entity_table[spec].member_definition_needed) {
        deferred_needs_by_needed.update(
            deferred_needs, [](const DeferredNeed &d) { return d.needed; });
        for (uint32_t i = deferred_needs_by_needed.first(spec.index()); i;
             i = deferred_needs_by_needed.after(i))
            if (!entity_table[deferred_needs[i - 1].by].implicit)
                quiet = true;
    }
    DiagnosticsSuppressedIf hush(diagnostics, quiet);
    /* (what a quiet definition wants is as quiet) */
    quiet_member_bodies += quiet;
    /* [temp.inst]/4: a specialization nobody uses is not instantiated, so
       what a quiet definition needs is needed once the specialization is */
    ScopedValue<Optional<sema::FunctionOrVariable>> deferring(
        needs_deferred_by, needs_deferred_by);
    defer_next_body_needs = quiet;
    /* (leave_instantiation drops the claims of the template's expressions:
       they are about one specialization, which clang makes none of) */
    InstantiationContext context;
    /* [temp.deduct]/8: a definition instantiated while a candidate's
       declaration is (a return type deduced) is outside the immediate
       context of that substitution */
    ScopedValue<unsigned> outside(substituting, 0);
    uint32_t dependent_before = dependent_errors;
    uint32_t independent_before = independent_errors;
    uint32_t deleted_before = deleted_references;
    enter_instantiation(context, instantiations.at_index(index).scope.value(),
                        ft.declaration);
    expanding = false;
    instantiating = index + 1;
    instantiations.at_index(index).defining = true;
    instantiations.at_index(index).pending = false;
    /* a member function template's definition, in its class
       ([temp.mem]): its declarator's cv-qualifier-seq the member's */
    member_template_declarator(
        2 * !is_namespace(
                declared_or_none(entity_table[template_entity].enclosing)));
    /* (defined outside its class, [temp.mem]/1: its qualified declarator-id
       is at the scope of the template-parameters' names; so is a function
       template's defined by a namespace-qualified declarator-id) */
    if (ft.definition != ft.declarator ||
        (is_namespace(
             declared_or_none(entity_table[template_entity].enclosing)) &&
         ft.definition.is(SyntaxKind::FunctionDefinition) &&
         out_of_class_nested(ft.definition)))
        template_member_scope = instantiations.at_index(index).scope.value();
    AnalysisResult r = AnalysisResult::WellFormed;
    if (entity_table[template_entity].special ==
        Entity::SpecialMember::Constructor) {
        /* a constructor template's ([temp.mem]/1): its declarator again
           (the parameters), then its function-body */
        auto d_syntax = ft.definition;
        uint32_t d_skip = leading_gnu_attributes(ft.definition);
        bool specifiers = first_element(d_syntax.elements(d_skip))
                              .is(SyntaxKind::DeclSpecifierSeq);
        QualifiedType type;
        DeclaratorMeaning m;
        function_cv = cv_none;
        function_ref = RefQualifier::None;
        function_parameters.clear();
        r = constructor_template_declarator(
            ft.definition,
            first_element(d_syntax.elements(d_skip + specifiers)), type, m);
        last_declared =
            declared_or_none(instantiations.at_index(index).specialization);
        if (r == AnalysisResult::WellFormed)
            /* (the definition's own body: its declarator may have a
               requires-clause that the class's declaration has not) */
            r = special_member_body(
                d_syntax,
                SyntaxRef(d_syntax).function_definition().function_body());
    } else if (entity_table[instantiations.at_index(index).specialization]
                   .conversion_function) {
        auto d_syntax = ft.definition;
        uint32_t d_skip = leading_gnu_attributes(ft.definition);
        bool specifiers = first_element(d_syntax.elements(d_skip))
                              .is(SyntaxKind::DeclSpecifierSeq);
        function_parameters.clear();
        last_declared =
            declared_or_none(instantiations.at_index(index).specialization);
        auto body =
            first_element(
                d_syntax.elements(
                    d_skip + specifiers + 1 +
                    (static_cast<bool>(trailing_constraint(ft.declaration)))))
                .function_body();
        r = analyse_any_function_body(ft.definition, body);
    } else if (ft.definition.is(SyntaxKind::LambdaExpression)) {
        /* a generic lambda's ([expr.prim.lambda.closure]/3) */
        QualifiedType type;
        r = lambda_specialization(
            ft.definition, true, type,
            function_or_none(instantiations.at_index(index).specialization));
    } else {
        ScopedValue saved_friend(friend_allowed, ft.friend_class.has_value());
        /* (its declarator again, in the template's context, as when the
           declaration was substituted) */
        ScopedValue<Optional<sema::Scope>> access(
            access_class, optional_scope(template_entity));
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
    if (r == AnalysisResult::WellFormed)
        return r;
    if (quiet) {
        /* (the first refusal inside it, which the report names) */
        UnsupportedConstruct cause;
        bool refused = unsupported.size() > unsupported_before;
        if (refused)
            cause = unsupported[unsupported_before];
        unsupported.resize(unsupported_before);
        Optional<const UnsupportedConstruct &> why;
        if (refused)
            why = cause;
        return quiet_definition_failed(at, index, r, why);
    }
    /* (one analysed where a substitution is tried is not diagnosed here) */
    instantiations.at_index(index).body_ill_formed =
        r == AnalysisResult::IllFormed && !diagnostics.suppressed;
    if (r == AnalysisResult::Unsupported &&
        unsupported.size() > unsupported_before) {
        /* a use of the specialization is refused when lowered (as an
           instantiated member function's, instantiated_member_body),
           never a definition without what its body did: the template's
           declaration below is not the translation unit's when it is a
           member of a class.  (It stays defined for the analysis: a use
           in an unevaluated operand is as well-formed as before.) */
        sema::Declared f =
            declared_of(instantiations.at_index(index).specialization);
        body_failures.append(unsupported[unsupported_before]);
        entity_table.set(entity_table[f], &EntityDetails::unsupported_body,
                         body_failures.size());
    }
    explicit_instantiation_verdict(
        declared_of(instantiations.at_index(index).specialization), r,
        entity_table[instantiations.at_index(index).specialization]
            .details()
            .unsupported_body,
        dependent);
    /* a generic lambda's specialization is no declaration of its own: an
       ill-formed body is the enclosing declaration's error (its use there
       instantiated it, [temp.point]; [impl.clang] reports it there) */
    if (r == AnalysisResult::IllFormed &&
        ft.definition.is(SyntaxKind::LambdaExpression))
        lambda_error_in_enclosing(ft.definition);
    /* [impl.clang] a template whose definition was reported ill-formed is
       not reported again where it is instantiated */
    bool pattern_reported = false;
    for (const AnalysedDeclaration &d : declarations)
        if (d.node == ft.declaration && d.result == AnalysisResult::IllFormed)
            pattern_reported = true;
    if (r == AnalysisResult::IllFormed && dependent && !pattern_reported &&
        instantiations.at_index(index).wanted_by)
        use_ill_formed(instantiations.at_index(index).wanted_by);
    /* [impl.clang] a deleted function referred to by another template's
       declaration (a non-type parameter's type, substituted here) is
       reported there: not this pattern's error */
    if (r == AnalysisResult::IllFormed && deleted_references > deleted_before &&
        (deleted_reference_at < ft.declaration.first_token() ||
         deleted_reference_at >= ft.declaration.end_token()))
        return r;
    for (AnalysedDeclaration &d : declarations) {
        if (d.node != ft.declaration || d.result == AnalysisResult::IllFormed)
            continue;
        d.result = r;
        if (r == AnalysisResult::Unsupported)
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
    if (r != AnalysisResult::WellFormed &&
        unsupported.size() > unsupported_before && requester &&
        requester != ft.declaration &&
        requester.is(SyntaxKind::ExplicitInstantiation))
        charge_requester(requester, unsupported_before);
    if (r == AnalysisResult::Unsupported &&
        unsupported.size() > unsupported_before &&
        horizon_hidden != hidden_before &&
        instantiations.at_index(index).requested_by != ft.declaration)
        charge_requester(instantiations.at_index(index).requested_by,
                         unsupported_before);
    /* the use names a function all the same */
    return AnalysisResult::WellFormed;
}

void SemanticAnalysis::charge_requester(SyntaxRef requester,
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
    for (AnalysedDeclaration &d : declarations) {
        if (d.node != requester || d.result != AnalysisResult::WellFormed)
            continue;
        d.result = AnalysisResult::Unsupported;
        d.first_unsupported = static_cast<uint32_t>(first_refusal);
        d.has_unsupported = true;
    }
}

void SemanticAnalysis::lambda_error_in_enclosing(SyntaxRef lambda)
{
    TokenIndex at = lambda.first_token();
    Optional<AnalysedDeclaration &> innermost;
    for (AnalysedDeclaration &d : declarations) {
        if (!d.node || at < d.node.first_token() || at >= d.node.end_token())
            continue;
        if (!innermost ||
            d.node.end_token() - d.node.first_token() <
                innermost->node.end_token() - innermost->node.first_token())
            innermost = d;
    }
    /* (being analysed: judged at its end, as a recovered error) */
    if (analysing && (!innermost || analysing == innermost)) {
        record_recovered_error();
        return;
    }
    if (innermost && innermost->result == AnalysisResult::WellFormed)
        innermost->result = AnalysisResult::IllFormed;
}

/*
 * A specialization's pattern is chosen once at a time: choosing it can name
 * the same specialization again (a default argument or decltype in a partial
 * specialization), which would recurse without the depth growing.
 */
AnalysisResult SemanticAnalysis::specialization_matching_in_progress(
    SyntaxRef at, TemplateRef class_template, const TemplateArgument *arguments,
    uint32_t count)
{
    for (const ClassMatching &m : class_matchings) {
        if (m.class_template != class_template || m.arguments.size() != count)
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
    return AnalysisResult::WellFormed;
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
AnalysisResult SemanticAnalysis::instantiate_class(
    SyntaxRef at, TemplateRef class_template, const TemplateArgument *arguments,
    uint32_t count, Optional<sema::Declared> &c, bool named_only)
{
    c = {};
    const FunctionTemplate ft = function_templates[class_template];
    /* [temp.inst]/2: naming a specialization in a declaration can
       leave it incomplete. For example, a function may return
       optional<ForwardDeclared> before ForwardDeclared is defined. */
    bool incomplete_argument = false;
    bool defining_argument = false;
    if (!require_complete_class) {
        for (const auto &argument : common::vspan(arguments, count)) {
            if (argument.kind != TemplateArgument::KindT::Type)
                continue;
            const struct Type &arg = type_table[argument.type.unqualified()];
            if (arg.kind != Type::Kind::ClassType ||
                entity_table[arg.entity].kind != Entity::Kind::ClassType ||
                entity_table[arg.entity].details().size)
                continue;
            bool self =
                defining_class && arg.entity == scope_of(defining_class);
            /* a specialization that is itself waiting for the class being
               defined (an iterator of it, named in its member-specification)
               is incomplete for as long as that class is */
            if (defining_class && !self && !entity_table[arg.entity].defined)
                for (const DeferredClassInstantiation &d :
                     deferred_class_instantiations)
                    self |= d.specialization == declared_or_none(arg.entity) &&
                            d.owner &&
                            d.owner.value() == scope_of(defining_class);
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
    if (uint32_t prior = find_instantiation(template_name_or_none(ft.entity),
                                            arguments, count)) {
        uint32_t k = prior - 1;
        const InstantiationRecord x = instantiations.at_index(k);
        c = declared_or_none(x.specialization);
        if (!c || entity_table[c].kind != Entity::Kind::ClassType) {
            /* the definition failed earlier, perhaps where the failure was
               dropped (a substitution, a default argument): the use reports
               what went wrong there, not a refusal of its own */
            if (x.has_failure &&
                !(x.class_ill_formed && x.failed_in == current_declaration &&
                  !substituting)) {
                unsupported.append(x.failure);
                return AnalysisResult::Unsupported;
            }
            /* ([temp.inst]/1: its definition was ill-formed with every
               construct analysed, reported where it was first needed) */
            /* (in a later declaration clang judges nothing: the class is
               invalid, which this analysis does not follow) */
            if (x.class_ill_formed && !substituting)
                return ill_formed(at,
                                  "the implicit instantiation of this "
                                  "specialization is ill-formed",
                                  "temp.inst");
            return not_supported_because(
                at, "temp.inst",
                "a class specialization that was recorded without a class");
        }
        /* a specialization named before its template was defined
           ([temp.inst]/2's "declared specialization" is not one): defined
           now that the template is */
        if (entity_table[c].defined || x.defining ||
            naming_friend == entity_table[ft.entity].name)
            return AnalysisResult::WellFormed;
        /* the pattern again: a specialization declared since it was
           named ([temp.class.spec.match]) */
        if (!lazy_return || !ft.definition ||
            explicit_specialization(class_template, {arguments, count})) {
            VTRY(rematched, rematch_class_pattern(at, k));
        }
        uint32_t pattern = instantiations.at_index(k).pattern;
        SyntaxRef defined_by = ft.definition;
        if (pattern)
            defined_by = function_templates[TemplateRef::from_number(pattern)]
                             .definition;
        if (defined_by && !declaring_specializations && !incomplete_argument)
            return define_class_outside(at, k, c);
        /* declared before (a friend of the class being defined, whose
           argument is that class: declaring_specializations) and named
           again with the class still being defined: defined with the class,
           as a specialization named so first is */
        if (defined_by && defining_argument && !declaring_specializations) {
            bool deferred = false;
            for (const DeferredClassInstantiation &d :
                 deferred_class_instantiations)
                deferred |= d.index == k;
            if (!deferred)
                deferred_class_instantiations.append(DeferredClassInstantiation{
                    .owner = scope_of(defining_class),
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
        return AnalysisResult::WellFormed;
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
    ClassMatchingScope matching_scope(class_matchings, class_template,
                                      {arguments, count});
    InstantiationRecord record;
    record.template_entity = declared_or_none(ft.entity);
    /* [temp.class.spec.match]: the definition instantiated, the
       primary's or a specialization's */
    uint32_t pattern = 0;
    OwnedArray<TemplateArgument> deduced;
    /* [temp.friend]/1, [temp.inst]/2: a specialization only named (a
       friend) chooses no pattern, which may be ambiguous by the time one
       is declared; the use that defines it matches then */
    /* (the friend's own specialization, not one its arguments need) */
    /* Nor does one named where no complete type is needed: a partial
       specialization's constraints may need a class complete that is being
       defined (libstdc++'s __iterator_traits<pair<const K, basic_json> *>,
       the base in __is_base_of, with nlohmann::ordered_json).  An
       explicit specialization is the class already */
    record.unmatched =
        naming_friend == entity_table[ft.entity].name ||
        (lazy_return && ft.definition &&
         !explicit_specialization(class_template, {arguments, count}));
    if (!record.unmatched) {
        VTRY(matched, matching_specialization(at, class_template, arguments,
                                              count, pattern, deduced));
    }
    record.pattern = pattern;
    record.first_argument = template_arguments.size();
    record.argument_count = count;
    for (const auto &argument : common::vspan(arguments, count))
        template_arguments.append(argument);
    record.first_deduced = template_arguments.size();
    for (const TemplateArgument &a : deduced)
        template_arguments.append(a);
    auto index = instantiations.size();
    new_specialization(record);
    SyntaxRef defined_by = ft.definition;
    if (pattern)
        defined_by =
            function_templates[TemplateRef::from_number(pattern)].definition;
    if (!defined_by || declaring_specializations || incomplete_argument) {
        /* [temp.class]/1's template, or [temp.expl.spec]/1's explicit
           specialization, declared, not yet defined: the specialization
           is an incomplete class ([basic.types]/5), which a later use
           defines.  So is one named in a specialization's head (an argument,
           not a nested-name-specifier's class), which
           needs no completely-defined type ([temp.inst]/2; libc++'s
           __desugars_to_v<__plus_tag, plus<void>, ...> before
           plus<void>'s explicit specialization, [temp.expl.spec]/7) */
        sema::Scope scope = declaring_scope(ft.entity);
        c = new_class(entity_table[ft.entity].name, scope);
        entity_table[c].linkage_of_name =
            entity_table[ft.entity].linkage_of_name;
        entity_table[c].type = QualifiedType::make(
            type_table.of_entity(Type::Kind::ClassType, index_of(c)), cv_none);
        entity_table[c].instantiation = InstantiationRef::at(index);
        set_instantiation_specialization(index, c.value());
        instantiations.at_index(index).named_before_definition = !defined_by;
        /* (declared while the specializations of a class are declared:
           the use that needs it complete defines it) */
        if ((lazy_return || declaring_specializations) && defined_by) {
            instantiations.at_index(index).lazy = true;
            instantiations.at_index(index).lazy_at = at;
        }
        if (defining_argument && defined_by && !declaring_specializations)
            deferred_class_instantiations.append(
                DeferredClassInstantiation{.owner = scope_of(defining_class),
                                           .at = at,
                                           .index = index,
                                           .specialization = c});
        return AnalysisResult::WellFormed;
    }
    return define_class_outside(at, index, c);
}

AnalysisResult SemanticAnalysis::rematch_class_pattern(SyntaxRef at,
                                                       uint32_t index)
{
    const InstantiationRecord x = instantiations.at_index(index);
    const TemplateRef class_template =
        entity_table[x.template_entity].template_record;
    /* (a copy: matching can grow template_arguments) */
    OwnedArray<TemplateArgument> arguments;
    for (const auto &argument :
         template_arguments.run(x.first_argument, x.argument_count))
        arguments.append(argument);
    const uint32_t count = x.argument_count;
    uint32_t pattern = 0;
    OwnedArray<TemplateArgument> deduced;
    VTRY(matching, specialization_matching_in_progress(
                       at, class_template, arguments.data(), count));
    ClassMatchingScope matching_scope(class_matchings, class_template,
                                      {arguments.data(), count});
    VTRY(matched, matching_specialization(at, class_template, arguments.data(),
                                          count, pattern, deduced));
    instantiations.at_index(index).unmatched = false;
    if (pattern != x.pattern) {
        InstantiationRecord &y = instantiations.at_index(index);
        y.pattern = pattern;
        y.first_deduced = template_arguments.size();
        for (const TemplateArgument &a : deduced)
            template_arguments.append(a);
    }
    return AnalysisResult::WellFormed;
}

void SemanticAnalysis::complete_instantiation(sema::Class c)
{
    const Entities &entities = entity_table;
    if (!c.index() || entities[c].kind != Entity::Kind::ClassType)
        return;
    const Entity &x = entities[c];
    if (x.defined || entities[c].details().size)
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
    size_t scanned = 0;
    while (scanned < deferred_class_instantiations.size()) {
        size_t current = scanned++;
        const DeferredClassInstantiation d =
            deferred_class_instantiations[current];
        if (d.specialization != c || instantiations.at_index(d.index).defining)
            continue;
        Optional<sema::Declared> done;
        /* the outcome is kept on the instantiation record */
        (void)define_class_outside(d.at, d.index, done);
        return;
    }
    if (!instantiations.at_index(index).lazy) {
        /* [temp.inst]/2: named before its template was defined (libc++'s
           streampos, in iosfwd, before <__ios/fpos.h> defines fpos), it
           was made an incomplete class: the use that needs it complete
           names it again, where the template defines it now */
        const InstantiationRecord record = instantiations.at_index(index);
        const TemplateRef class_template =
            entities[record.template_entity].template_record;
        /* [temp.class.spec.match]: a partial or explicit specialization
           declared since it was named may define it, the primary
           template being declared only (LLVM's
           using PluginChainFinal = PluginChain<...>; before
           PluginChain<P, Ts...>'s partial specialization) */
        auto by_primary = [](const FunctionTemplate &t) { return t.primary; };
        templates_by_primary.update(function_templates, by_primary);
        bool definable = function_templates[class_template].definition ||
                         templates_by_primary.first(class_template);
        /* (a friend's, with no pattern chosen: a partial specialization
           may define it) */
        if (record.has_failure || !record.specialization ||
            (!record.unmatched &&
             (!record.named_before_definition || !definable)))
            return;
        /* (one made incomplete by an argument still being defined stays
           so: the argument's definition ends first.  An argument that is
           merely incomplete does not hold it back, [temp.inst]/2: V8's
           OffHeapCompressedObjectSlot<V8HeapCompressionScheme>) */
        if (argument_being_defined(c))
            return;
        OwnedArray<TemplateArgument> again;
        for (const auto &argument : template_arguments.run(
                 record.first_argument, record.argument_count))
            again.append(argument);
        Optional<sema::Declared> done;
        /* the outcome is kept on the instantiation record */
        (void)instantiate_class(current_declaration, class_template,
                                again.data(), record.argument_count, done);
        return;
    }
    instantiations.at_index(index).lazy = false;
    Optional<sema::Declared> done;
    /* [temp.expl.spec]/7, [temp.class.spec.match]: named where no complete
       type was needed, before an explicit or partial specialization that it
       matches was declared: defined by that one */
    if (rematch_class_pattern(instantiations.at_index(index).lazy_at, index) !=
        AnalysisResult::WellFormed)
        return;
    /* the outcome is kept on the instantiation record */
    (void)define_class_outside(instantiations.at_index(index).lazy_at, index,
                               done);
}

/* whether a type template argument of the specialization is a class whose
   member-specification is being analysed */
bool SemanticAnalysis::argument_being_defined(sema::Class specialization) const
{
    if (!specialization.instantiated())
        return false;
    const InstantiationRecord &record = instantiations.at_index(
        entity_table[specialization].instantiation.index());
    for (const TemplateArgument &a :
         template_arguments.run(record.first_argument, record.argument_count)) {
        if (a.kind != TemplateArgument::KindT::Type)
            continue;
        const struct Type &t = type_table[a.type.unqualified()];
        if (t.kind == Type::Kind::ClassType &&
            entity_table[t.entity].kind == Entity::Kind::ClassType &&
            entity_table[t.entity].defined &&
            !entity_table[t.entity].details().size)
            return true;
    }
    return false;
}

/* whether c is a member class of a class template specialization (at any
   depth) and the class-specifier writes c's name as a template argument
   (WP<C> state_;), a specialization that needs c complete */
bool SemanticAnalysis::specializes_with_member_class(SyntaxRef specifier,
                                                     sema::Class c) const
{
    sema::Scope outer = c.enclosing();
    while (outer.class_scope() && !entity_table[outer].instantiation)
        outer = outer.parent();
    if (outer.is_global() ||
        entity_table[outer].kind != Entity::Kind::ClassType)
        return false;
    uint32_t name = c.name();
    auto punctuator = [&](TokenIndex t, PreprocessingOpOrPunc a,
                          PreprocessingOpOrPunc b) {
        if (tokens[t].kind != TokenKind::OperatorOrPunctuator)
            return false;
        PreprocessingOpOrPunc op =
            preprocessing_op_or_punc_primary(tokens[t].op_or_punc);
        return op == a || op == b;
    };
    for (TokenIndex t = specifier.first_token() + 1;
         t + 1 < specifier.end_token(); t++)
        if (tokens[t].kind == TokenKind::Identifier &&
            tokens.identifier(t) == name &&
            punctuator(t - 1, PreprocessingOpOrPunc::Less,
                       PreprocessingOpOrPunc::Comma) &&
            punctuator(t + 1, PreprocessingOpOrPunc::Greater,
                       PreprocessingOpOrPunc::Comma))
            return true;
    return false;
}

/*
 * [temp.inst]/2: the definition of a member class that was only declared
 * with its specialization, where it must be complete: analysed in the
 * specialization's scope, once no argument is being defined any more, or
 * where a non-static data member of it requires it (CRTP's base<D> holding
 * its own member class).  A
 * failure leaves the class incomplete, the use's to report.
 */
bool SemanticAnalysis::define_deferred_member_class(sema::Class c,
                                                    bool required)
{
    size_t at = 0;
    while (at < deferred_member_classes.size() &&
           deferred_member_classes[at].member != c)
        at++;
    if (at == deferred_member_classes.size())
        return false;
    const DeferredMemberClass d = deferred_member_classes[at];
    const sema::Class outer = c.enclosing().to_class();
    if (!required && argument_being_defined(outer))
        return true;
    deferred_member_classes[at] =
        deferred_member_classes[deferred_member_classes.size() - 1];
    deferred_member_classes.resize(deferred_member_classes.size() - 1);
    InstantiationContext context;
    enter_instantiation(context, outer, d.declaration);
    /* [temp.deduct]/8: defining a member class specialization is outside the
       immediate context of any enclosing substitution or instantiation */
    {
        ScopedValue outside(substituting, 0u);
        instantiating = 0;
        class_instantiating = 0;
        ScopedValue postpone(postpone_member_bodies);
        if (templated_class(outer) || !outer.defined())
            postpone_member_bodies = true;
        TypeIndex type = 0;
        ScopedValue<Optional<sema::Declared>> defining_member(
            deferred_member_defining, declared_or_none(c));
        /* a failure leaves the class incomplete, for its use to report */
        size_t refusals = unsupported.size();
        AnalysisResult defined =
            class_specifier(ClassSpecifier(d.specifier), type);
        if (defined == AnalysisResult::IllFormed &&
            unsupported.size() == refusals)
            ill_formed_member_classes.append(c);
    }
    leave_instantiation(context);
    /* [temp.mem]/1, [temp.inst]/2: attach any out-of-class member template
       definitions of this member class that were skipped while it was
       deferred. */
    if (c.defined() && outer.instantiated()) {
        uint32_t outer_index = entity_table[outer].instantiation.index();
        const InstantiationRecord outer_rec =
            instantiations.at_index(outer_index);
        for (uint32_t m = 0; m < template_member_definitions.size(); m++) {
            const TemplateMemberDefinition o = template_member_definitions[m];
            if (index_of(o.template_entity) !=
                    index_of(outer_rec.template_entity) ||
                o.pattern != outer_rec.pattern || !o.inner || o.member_class ||
                o.definition.is(SyntaxKind::SimpleDeclaration))
                continue;
            SyntaxRef nested = out_of_class_nested(o.definition);
            SyntaxElement member;
            if (nested && nested.size() == 4)
                member = first_element(nested.elements(2));
            if (member && member.is_identifier() &&
                tokens.identifier(member.token()) == c.name())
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
void SemanticAnalysis::complete_member_class(sema::Class c)
{
    if (!c.index() || entity_table[c].defined)
        return;
    if (define_deferred_member_class(c, true))
        return;
    sema::Scope outer = declaring_scope(c);
    if (outer.is_global() ||
        entity_table[outer].kind != Entity::Kind::ClassType)
        return;
    /* (X<T>::Y::Z: Y a member class of the specialization, at any depth,
       X<T>::Y::W::Z) */
    while (outer.class_scope() && !entity_table[outer].instantiation)
        outer = outer.parent();
    if (outer.is_global() ||
        entity_table[outer].kind != Entity::Kind::ClassType ||
        !entity_table[outer].instantiation)
        return;
    uint32_t index = entity_table[outer].instantiation.index();
    const InstantiationRecord record = instantiations.at_index(index);
    if (record.specialization != outer)
        return;
    for (uint32_t m = 0; m < template_member_definitions.size(); m++) {
        const TemplateMemberDefinition o = template_member_definitions[m];
        if (index_of(o.template_entity) != index_of(record.template_entity) ||
            o.pattern != record.pattern)
            continue;
        TokenIndex name = 0;
        Optional<sema::Class> holder =
            member_class_definition(o, outer.to_class(), name);
        if (!holder || tokens.identifier(name) != entity_table[c].name ||
            holder.value() != entity_table[c].enclosing)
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
void SemanticAnalysis::complete_for_trait(sema::Class c)
{
    /* (in a partial specialization's arguments, matched or declared, a
       class named stays incomplete: not one a trait looks into, as a
       nested-name-specifier's class; V8's
       v_traits<T, enable_if_t<is_base_of_v<InternalTag, T>>> on
       Union<...> named before union.h defines Union) */
    ScopedValue<uint32_t> looked_into(declaring_specializations, 0u);
    require_complete(c);
    if (!c.index() || entity_table[c].kind != Entity::Kind::ClassType ||
        entity_table[c].defined || entity_table[c].details().size)
        return;
    if (!entity_table[c].instantiation) {
        define_deferred_member_class(c, true);
        return;
    }
    size_t scanned = 0;
    while (scanned < deferred_class_instantiations.size()) {
        size_t current = scanned++;
        const DeferredClassInstantiation d =
            deferred_class_instantiations[current];
        if (d.specialization != c || instantiations.at_index(d.index).defining)
            continue;
        Optional<sema::Declared> done;
        /* the outcome is kept on the instantiation record */
        (void)define_class_outside(d.at, d.index, done);
        return;
    }
}

bool SemanticAnalysis::require_complete(
    Optional<sema::Declared> c_declared) const
{
    if (!c_declared)
        return true;
    sema::Declared c = c_declared.value();
    if (entity_table[c].kind != Entity::Kind::ClassType)
        return true;
    lazy().complete_instantiation(class_of(c));
    /* -fcxx-prefix-checked: complete only where the file includes the
       definition */
    if (c.index().index() < prefix_entities && tokens.pp.hides() &&
        !instantiation_depth && !finishing && !querying &&
        c.index().index() < class_definitions.size() && class_definitions[c] &&
        tokens.pp.hidden(class_definitions[c]))
        note_hidden(c);
    const Entity &x = entity_table[c];
    return entity_table[c].details().size || x.defined;
}

bool SemanticAnalysis::require_complete(QualifiedType t) const
{
    Optional<sema::Class> c = element_class(referenced_type(t));
    if (!c)
        return true;
    return require_complete(c.value());
}

/* [temp.deduct]/8: "Only invalid types and expressions in the immediate
   context of the function type, its template parameter types, and its
   explicit-specifier can result in a deduction failure": a class
   instantiated while a candidate's declaration is is not in it */
AnalysisResult
SemanticAnalysis::define_class_outside(SyntaxRef at, uint32_t index,
                                       Optional<sema::Declared> &c)
{
    unsigned saved = substituting;
    AnalysisResult r = with_value(substituting, 0, [&] {
        return define_class_instantiation(at, index, c);
    });
    /* (one only refused has no error of its own to keep: the substitution's
       failures stay the substitution's) */
    if (saved && r == AnalysisResult::IllFormed)
        definition_failures++;
    return r;
}

/* [temp.class.spec.match]: the pattern of a class specialization that a
   friend declaration only named, chosen when it is defined */
AnalysisResult SemanticAnalysis::choose_pattern(SyntaxRef at, uint32_t index)
{
    const InstantiationRecord x = instantiations.at_index(index);
    TemplateRef class_template =
        class_template_of(declared_or_none(index_of(x.template_entity)));
    OwnedArray<TemplateArgument> arguments;
    for (const auto &argument :
         template_arguments.run(x.first_argument, x.argument_count))
        arguments.append(argument);
    uint32_t pattern = 0;
    OwnedArray<TemplateArgument> deduced;
    VTRY(matched, matching_specialization(at, class_template, arguments.data(),
                                          x.argument_count, pattern, deduced));
    InstantiationRecord &y = instantiations.at_index(index);
    y.unmatched = false;
    y.pattern = pattern;
    y.first_deduced = template_arguments.size();
    for (const TemplateArgument &a : deduced)
        template_arguments.append(a);
    return AnalysisResult::WellFormed;
}

/*
 * The class of instantiations[index], defined: its template's (or partial
 * specialization's) class-specifier analysed again, then the member
 * functions defined outside the class template ([temp.mem.func]/1) with
 * the class's arguments.
 */
AnalysisResult
SemanticAnalysis::define_class_instantiation(SyntaxRef at, uint32_t index,
                                             Optional<sema::Declared> &c)
{
    c = {};
    /* (within a pack expansion's pattern: the class's names are not its) */
    struct ExpandingRestore {
        bool &flag;
        bool saved;
        ~ExpandingRestore()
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
    const InstantiationRecord record = instantiations.at_index(index);
    const FunctionTemplate ft =
        function_templates[entity_table[record.template_entity]
                               .template_record];
    FunctionTemplate definition = ft;
    if (record.pattern)
        definition =
            function_templates[TemplateRef::from_number(record.pattern)];
    instantiations.at_index(index).defining = true;
    size_t unsupported_before = unsupported.size();
    InstantiationContext context;
    enter_instantiation(context, declaring_scope(ft.entity),
                        definition.declaration);
    declaration_access = Access::Public;
    instantiating = 0;
    class_instantiating = index + 1;
    postpone_member_bodies = context.defining_class != 0;
    TypeIndex type = 0;
    uint32_t dependent_before = dependent_errors;
    uint32_t independent_before = independent_errors;
    AnalysisResult r = class_specifier(definition.definition, type);
    /* [temp.res]/8, [impl.clang]: errors that no template argument
       takes part in are the template definition's own, reported where they
       are; they do not make the specialization ill-formed */
    if (r == AnalysisResult::IllFormed && !substituting &&
        dependent_errors == dependent_before &&
        independent_errors != independent_before)
        r = AnalysisResult::WellFormed;
    postpone_member_bodies = false;
    leave_instantiation(context);
    instantiations.at_index(index).defining = false;
    c = declared_or_none(instantiations.at_index(index).specialization);
    if (r == AnalysisResult::WellFormed && c &&
        entity_table[c].kind == Entity::Kind::ClassType)
        for (uint32_t m = 0; m < template_member_definitions.size(); m++)
            if (index_of(template_member_definitions[m].template_entity) ==
                    index_of(record.template_entity) &&
                template_member_definitions[m].pattern == record.pattern)
                /* the outcome is kept on the member and its refusals */
                (void)defer_or_define_member(m, index);
    /* a class being defined named the specialization: its members so far
       again after the specialization's, as after a nested class
       (class_definition) */
    if (context.defining_class)
        make_members_contiguous(class_of(context.defining_class));
    if (r == AnalysisResult::WellFormed && c)
        return r;
    /* the class's rules broken, or not known: [temp.inst]/1 makes the
       instantiation, not the template, ill-formed ([impl.clang] clang reports
       it at the use, "in instantiation of"); the use cannot go on without the
       class and is not judged */
    /* (a refusal that follows an error the instantiation reported, a
       later member's, is no failure of it: class_specifier) */
    for (size_t k = unsupported_before; k < unsupported.size(); k++)
        if (!unsupported[k].follows_ill_formed_member ||
            r != AnalysisResult::IllFormed) {
            instantiations.at_index(index).failure = unsupported[k];
            instantiations.at_index(index).has_failure = true;
            break;
        }
    c = {};
    /* [temp.inst]: no rule was missing, so the class the template and its
       arguments make is ill-formed */
    if (r == AnalysisResult::IllFormed &&
        !instantiations.at_index(index).has_failure) {
        instantiations.at_index(index).class_ill_formed = true;
        instantiations.at_index(index).failed_in = current_declaration;
        failed_instantiation_uses.append(current_declaration);
        return ill_formed(
            at,
            "the implicit instantiation of this specialization is ill-formed",
            "temp.inst");
    }
    AnalysisResult refused = not_supported(at, "temp.inst");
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
AnalysisResult SemanticAnalysis::defer_or_define_member(uint32_t m,
                                                        uint32_t index,
                                                        bool recorded)
{
    const TemplateMemberDefinition o = template_member_definitions[m];
    bool now = o.inner || !instantiations.at_index(index).specialization;
    TokenIndex class_name = 0;
    /* [temp.inst]/3: an unscoped member enumeration is defined with the
       class ("the implicit instantiation of the definitions of ...
       unscoped member enumerations"), a scoped one where its scope is
       named (define_member_enumeration) */
    TokenIndex enum_name = {};
    if (!now && o.definition.is(SyntaxKind::SimpleDeclaration) &&
        out_of_class_member_enum(sole_decl_specifier(o.definition),
                                 enum_name)) {
        auto member = as_enumeration(declared_or_none(
            entity_table.find(instantiations.at_index(index).specialization,
                              tokens.identifier(enum_name))));
        if (!member || !member->scoped())
            now = true;
    }
    sema::Scope holder;
    bool held = false;
    if (!now) {
        holder = scope_of(member_class_definition(
            o, class_of(instantiations.at_index(index).specialization),
            class_name));
        held = !holder.is_global();
    }
    if (held) {
        /* (one already needed complete within the class's instantiation:
           complete_member_class) */
        Optional<sema::Declared> mc =
            find_declared(holder, tokens.identifier(class_name));
        if (mc && entity_table[mc.value()].kind == Entity::Kind::ClassType &&
            entity_table[mc.value()].defined)
            return AnalysisResult::WellFormed;
        now = true;
    }
    /* [temp.inst]/3: a constexpr or const static data member is usable in
       constant expressions: defined with the class; [temp.expl.spec]/7:
       an explicitly specialized static data member is never instantiated from
       the template */
    if (!now && o.definition.is(SyntaxKind::SimpleDeclaration)) {
        TokenIndex name = o.name;
        Optional<sema::Declared> found;
        if (name)
            found = find_declared(instantiations.at_index(index).specialization,
                                  tokens.identifier(name));
        if (found &&
            entity_table[found.value()].kind == Entity::Kind::Variable &&
            entity_table[found.value()].details().explicitly_instantiated ==
                EntityDetails::InstantiationKind::Specialization)
            return AnalysisResult::WellFormed;
        /* ([expr.const]/4: potentially-constant is constexpr, or const of
           integral or enumeration type: a const array of a class is
           not, and waits for its use, when its nested class is complete
           (libc++abi's AbstractManglingParser<Derived, ...>::Ops[] with
           Derived being defined) */
        if (found &&
            entity_table[found.value()].kind == Entity::Kind::Variable &&
            (entity_table[found.value()].constexpr_ ||
             (cv_of(type_table, entity_table[found.value()].type)
                  .has(cv_const) &&
              (is_integral(entity_table[found.value()].type) ||
               type_table[entity_table[found.value()].type.unqualified()]
                       .kind == Type::Kind::Enumeration))))
            now = true;
    }
    if (now) {
        return define_template_member(m, index, recorded);
    }
    PostponedBody b = {};
    b.c = declared_or_none(instantiations.at_index(index).specialization);
    b.member_definition = m + 1;
    b.instantiation = index;
    b.after_explicit_instantiation =
        entity_table[b.c].details().explicitly_instantiated ==
        EntityDetails::InstantiationKind::Definition;
    postponed_bodies.append(b);
    return AnalysisResult::WellFormed;
}

TokenIndex
SemanticAnalysis::member_definition_name(const TemplateMemberDefinition &o)
{
    TokenIndex name = 0;
    if (o.definition.is(SyntaxKind::SimpleDeclaration)) {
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
bool SemanticAnalysis::implicitly_instantiated_class(sema::Class c) const
{
    uint32_t record = entity_table[c].instantiation.number();
    return record &&
           instantiations[InstantiationRef::from_number(record)]
                   .specialization == c &&
           !explicitly_specialized_class(c);
}

AnalysisResult SemanticAnalysis::define_member_enumeration(sema::Declared e)
{
    if (entity_table[e].kind != Entity::Kind::Enumeration)
        return AnalysisResult::WellFormed;
    /* (one whose deferred definition was analysed: its verdict) */
    for (const DeferredMemberEnum &done : deferred_member_enums)
        if (done.enumeration == e && done.done)
            return done.outcome;
    if (entity_table[e].defined)
        return AnalysisResult::WellFormed;
    /* a scoped one its class instantiation declared only: its
       enumerator-list as there, unless explicitly specialized since
       ([temp.expl.spec]/1.7) */
    size_t scanned = 0;
    while (scanned < deferred_member_enums.size()) {
        size_t current = scanned++;
        if (deferred_member_enums[current].enumeration != e)
            continue;
        DeferredMemberEnum d = deferred_member_enums[current];
        deferred_member_enums[current].done = true;
        for (sema::Declared specialized : explicitly_specialized_enumerations)
            if (specialized == e)
                return AnalysisResult::WellFormed;
        InstantiationContext context;
        enter_instantiation(context, scope_at(d.scope), d.declaration);
        defining_class = class_or_none(d.defining_class);
        declaration_access = d.access;
        ScopedValue<uint32_t> record(class_instantiating,
                                     d.class_instantiating);
        ScopedValue<bool> now(defining_deferred_enum, true);
        TypeIndex type{};
        AnalysisResult r = enum_specifier(d.specifier, type);
        leave_instantiation(context);
        /* (by index: the analysis may have deferred more) */
        deferred_member_enums[current].outcome = r;
        /* [impl.clang] the error is the template's declaration's, as a
           member function body's */
        if (r == AnalysisResult::IllFormed)
            use_ill_formed(d.specifier);
        return r;
    }
    sema::Scope c = scope_at(entity_table[e].enclosing);
    if (c.is_global() || entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].instantiation)
        return AnalysisResult::WellFormed;
    size_t count = postponed_bodies.size();
    for (size_t i = 0; i < count; i++) {
        const PostponedBody b = postponed_bodies[i];
        if (!b.c || index_of(b.c) != c || !b.member_definition)
            continue;
        TokenIndex name = {};
        const TemplateMemberDefinition o =
            template_member_definitions[b.member_definition - 1];
        if (!o.definition.is(SyntaxKind::SimpleDeclaration) ||
            !out_of_class_member_enum(sole_decl_specifier(o.definition),
                                      name) ||
            tokens.identifier(name) != entity_table[e].name)
            continue;
        postponed_bodies[i].c = {};
        /* the outcome is kept on the member and its refusals */
        (void)define_template_member(b.member_definition - 1, b.instantiation,
                                     true);
        return AnalysisResult::WellFormed;
    }
    return AnalysisResult::WellFormed;
}

/* (an inline member: any other's initializer is part of its declaration.
   [impl.clang] one of a placeholder type gets its type with the class, and
   a constexpr one of no literal type is an error there) */
bool SemanticAnalysis::defer_static_initializer(SyntaxRef declarator,
                                                sema::Variable e,
                                                SyntaxElement initializer,
                                                const Specified &s)
{
    const bool is_inline =
        s.inline_ || (s.constexpr_ && tokens.files.behavior.edition >=
                                          StandardEdition::Cplusplus17);
    if (!is_inline || !instantiation_depth || explicitly_instantiating ||
        contains_placeholder(e.type()) ||
        placeholder_class_template(e.type()) ||
        (s.constexpr_ && literal_type(e.type()) == Constness::NotConstant))
        return false;
    /* (nor a member of an explicit specialization, analysed at its first use
       but an ordinary class, or of a class nested in one) */
    for (sema::Scope scope = entity_table[e].enclosing; !scope.is_global();
         scope = entity_table[scope].enclosing)
        if (entity_table[scope].kind == Entity::Kind::ClassType &&
            is_explicit_specialization(scope.to_class()))
            return false;
    Entity &x = entity_table[e];
    x.initializer_deferred = true;
    x.value = deferred_static_initializers.size();
    x.usable = Constness::Unknown;
    x.constexpr_ = s.constexpr_;
    x.inline_ = true;
    x.defined = true;
    deferred_static_initializers.append(
        {.scope = current_scope,
         .defining_class = scope_of(defining_class),
         .declarator = declarator,
         .declaration = current_declaration,
         .initializer = initializer,
         .class_instantiating = class_instantiating,
         .access = declaration_access});
    return true;
}

/* [temp.inst]/4: e is named: the initializer that waits is analysed, as the
   class instantiation saw it */
AnalysisResult SemanticAnalysis::define_static_member(sema::Declared e)
{
    if (!entity_table[e].initializer_deferred)
        return AnalysisResult::WellFormed;
    entity_table[e].initializer_deferred = false;
    const DeferredStaticInitializer d =
        deferred_static_initializers[entity_table[e].value];
    entity_table[e].value = 0;
    /* [temp.expl.spec]/7: a member explicitly specialized since */
    if (entity_table[e].details().explicitly_instantiated ==
        EntityDetails::InstantiationKind::Specialization)
        return AnalysisResult::WellFormed;
    Specified s;
    s.constexpr_ = entity_table[e].constexpr_;
    s.inline_ = !s.constexpr_;
    InstantiationContext context;
    enter_instantiation(context, scope_at(d.scope), d.declaration);
    defining_class = class_or_none(d.defining_class);
    declaration_access = d.access;
    ScopedValue<uint32_t> record(class_instantiating, d.class_instantiating);
    AnalysisResult r{};
    {
        /* ([temp.deduct]/8: an error here is not in the immediate context of
           a substitution that names e) */
        ScopedValue<unsigned> heard(diagnostics.suppressed, 0u);
        ScopedValue<unsigned> outside(substituting, 0u);
        r = static_member_initializer(d.declarator, variable_of(e.index()),
                                      d.initializer, s);
    }
    leave_instantiation(context);
    /* [impl.clang] the error is the template's declaration's */
    if (r == AnalysisResult::IllFormed) {
        definition_failures++;
        use_ill_formed(d.declarator);
    }
    return r;
}

/* [temp.inst]/3: "the initialization (and any associated side effects) of a
   static data member does not occur unless the static data member is itself
   used in a way that requires the definition of the static data member to
   exist": an unevaluated operand does not, but for an array whose bound the
   initializer gives; a constant evaluation in one that reads the member
   defines it (evaluate_constant) */
AnalysisResult SemanticAnalysis::define_named_static_member(sema::Declared e)
{
    if (!entity_table[e].initializer_deferred)
        return AnalysisResult::WellFormed;
    const struct Type &t = type_table[entity_table[e].type.unqualified()];
    const bool bound_needed = t.kind == Type::Kind::Array && !t.bound_known;
    /* (a default argument is analysed as an unevaluated operand, once) */
    const bool in_default = default_argument_function && evaluated_in_default();
    if (unevaluated && !in_default && !bound_needed)
        return AnalysisResult::WellFormed;
    return define_static_member(e);
}

/* [temp.inst]/4: the definition of a static data member of a class
   template's specialization is instantiated where it is needed, among them
   where the completeness of its type matters ([basic.types]/6: an array of
   unknown bound declared in the class may get its bound from the
   definition): a member e of such a type, its waiting definition made now */
void SemanticAnalysis::complete_static_member_array(sema::Declared e)
{
    if (entity_table[e].kind != Entity::Kind::Variable ||
        entity_table[e].nonstatic_member)
        return;
    const struct Type &array = type_table[entity_table[e].type.unqualified()];
    if (array.kind != Type::Kind::Array || array.bound_known)
        return;
    sema::Scope c = scope_at(entity_table[e].enclosing);
    if (c.is_global() || entity_table[c].kind != Entity::Kind::ClassType ||
        !entity_table[c].instantiation)
        return;
    size_t count = postponed_bodies.size();
    for (size_t i = 0; i < count; i++) {
        const PostponedBody b = postponed_bodies[i];
        if (!b.c || index_of(b.c) != c || !b.member_definition)
            continue;
        const TemplateMemberDefinition o =
            template_member_definitions[b.member_definition - 1];
        if (!o.definition.is(SyntaxKind::SimpleDeclaration))
            continue;
        TokenIndex name = o.name;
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
void SemanticAnalysis::define_waiting_members(sema::Class scope,
                                              TokenIndex name, bool define,
                                              uint32_t operator_id)
{
    size_t count = postponed_bodies.size();
    for (size_t i = 0; i < count; i++) {
        const PostponedBody b = postponed_bodies[i];
        if (!b.c || !b.member_definition)
            continue;
        /* (a member of a member class, X<T>::Y::f, is Y's) */
        if (member_definition_owner(
                template_member_definitions[b.member_definition - 1],
                class_of(
                    instantiations.at_index(b.instantiation).specialization)) !=
            scope)
            continue;
        TokenIndex n = member_definition_name(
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
        postponed_bodies[i].c = {};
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
uint32_t
SemanticAnalysis::member_definition_lookup_id(const TemplateMemberDefinition &o,
                                              TokenIndex name)
{
    TokenIndex op = 0;
    if (name &&
        syntax_parser.keyword_of(tokens[name]) == StandardKeyword::Operator &&
        name + 1 < o.definition.end_token() &&
        tokens[name + 1].kind == TokenKind::OperatorOrPunctuator) {
        op = name;
    } else if (name) {
        /* (a conversion function is entered under the keyword's name) */
        return tokens.identifier(name);
    } else if (o.definition.is(SyntaxKind::FunctionDefinition)) {
        SyntaxRef nested = out_of_class_nested(o.definition, none_value);
        if (nested && nested.end_token() + 1 < o.definition.end_token() &&
            syntax_parser.keyword_of(tokens[nested.end_token()]) ==
                StandardKeyword::Operator)
            op = nested.end_token();
    }
    if (!op || op + 1 >= o.definition.end_token() ||
        tokens[op + 1].kind != TokenKind::OperatorOrPunctuator)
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
    for (SyntaxElement k : c.elements()) {
        if (k.is_token()) {
            if (k.is(PreprocessingOpOrPunc::Ellipsis))
                return -1;
            continue;
        }
        if (k.is(SyntaxKind::ParameterDeclaration)) {
            count++;
            continue;
        }
        if (k.is(SyntaxKind::ParameterDeclarationList) ||
            k.is(SyntaxKind::ParameterDeclarationClause)) {
            int inner = clause_parameters(k);
            if (inner < 0)
                return -1;
            count += inner;
        }
    }
    return count;
}

int SemanticAnalysis::definition_parameter_count(SyntaxRef definition) const
{
    if (!definition.is(SyntaxKind::FunctionDefinition) ||
        !out_of_class_nested(definition, none_value))
        return -1;
    SyntaxTail parts(definition, leading_gnu_attributes(definition));
    if (parts.size() < 2)
        return -1;
    DeclaratorParts d(parts[(parts.size() - 2)]);
    if (!d.noptr || !d.direct)
        return -1;
    SyntaxRef n = d.noptr;
    for (SyntaxElement c : n.elements()) {
        if (!c.is(SyntaxKind::ParametersAndQualifiers))
            continue;
        /* a parameter pack declares as many parameters as the
           specialization's pack has: any count */
        for (TokenIndex k = c.first_token(); k < c.end_token(); k++)
            if (tokens[k].kind == TokenKind::OperatorOrPunctuator &&
                is_operator(tokens[k], PreprocessingOpOrPunc::Ellipsis))
                return -1;
        int count = clause_parameters(c);
        /* (void): no parameter, [dcl.fct]/4 */
        if (count == 1)
            for (SyntaxElement part : c.elements())
                if (!part.is_token() &&
                    part.first_token() + 1 == part.end_token() &&
                    tokens[part.first_token()].kind == TokenKind::Keyword &&
                    this->syntax_parser.keyword_of(
                        tokens[part.first_token()]) == StandardKeyword::Void)
                    return -1;
        return count;
    }
    return -1;
}

/* whether a member the definition may define is needed: one named so in the
   specialization with its definition needed, or explicitly instantiated */
bool SemanticAnalysis::member_definition_wanted(const PostponedBody &b)
{
    /* (reads through the const table: a non-const access to a prefix's
       entity copies its record into the unit's overlay) */
    const Entities &entities = entity_table;
    const TemplateMemberDefinition o =
        template_member_definitions[b.member_definition - 1];
    TokenIndex name = o.name;
    uint32_t lookup_id = member_definition_lookup_id(o, name);
    if (!lookup_id)
        return true;
    sema::Scope scope =
        scope_at(instantiations.at_index(b.instantiation).specialization);
    /* [temp.mem]/1, [basic.lookup.qual]/1: of S<T>::C::f the member is C's,
       C looked up in the specialization (not S's own member of that name) */
    if (SyntaxRef nested = out_of_class_nested(o.definition, none_value);
        nested && nested.size() == 4) {
        SyntaxElement member = first_element(nested.elements(2));
        if (!member.is_identifier())
            return true;
        LookupResult found = lookup_qualified(
            scope, tokens.identifier(member.token()), LookupFilter::Any);
        if (found.ambiguous || !found.entity ||
            entities[index_of(found.entity)].kind != Entity::Kind::ClassType)
            return true;
        scope = scope_at(index_of(found.entity));
    }
    /* (a virtual function is needed by the vtable, [temp.inst]/11, unless
       pure: [basic.def.odr]/7, only a call by qualified name odr-uses one;
       a pure virtual destructor every derived destructor calls,
       [class.dtor]/12; an explicit instantiation of the class defines its
       members, /10) */
    /* (one defined after the explicit instantiation definition is not
       instantiated by it, [temp.explicit]/12) */
    bool explicit_definition = !b.after_explicit_instantiation;
    /* [ext:gnu_attributes] exclude_from_explicit_instantiation: a member
       its class's explicit instantiation leaves implicit */
    bool excluded = false;
    if (name && lookup_id != entities[scope].name) {
        Optional<sema::Declared> named = find_declared(scope, lookup_id);
        excluded = named && entities[named].gnu_flags.has(
                                GnuFlag::ExcludeFromExplicitInstantiation);
    }
    if (entities[scope].details().explicitly_instantiated ==
            EntityDetails::InstantiationKind::Definition &&
        explicit_definition && !excluded)
        return true;
    /* [temp.explicit]/11: an explicit instantiation declaration names a
       class whose vtable another unit emits: its virtual functions are not
       needed by one [impl.clang] */
    bool vtable_elsewhere = entities[scope].details().explicitly_instantiated ==
                            EntityDetails::InstantiationKind::Declaration;
    if (name && lookup_id == entities[scope].name) {
        if (Optional<sema::Declared> found =
                declared_or_none(entities[scope].details().destructor)) {
            sema::Declared d = found.value();
            if (entities[d].member_definition_needed ||
                (entities[d].virtual_ && !vtable_elsewhere) ||
                (explicit_definition &&
                 explicitly_instantiated(d) ==
                     EntityDetails::InstantiationKind::Definition))
                return true;
        }
        for (sema::Function constructor : constructors_of(scope.to_class()))
            if (entities[constructor].member_definition_needed ||
                (explicit_definition &&
                 explicitly_instantiated(declared_of(constructor)) ==
                     EntityDetails::InstantiationKind::Definition))
                return true;
        return false;
    }
    auto first = scope.bound(lookup_id);
    /* (a constructor, destructor or operator is found by no such name here:
       defined with the unit) */
    if (!first || (entities[first].kind != Entity::Kind::Function &&
                   entities[first].kind != Entity::Kind::Variable))
        return true;
    /* (the overloads it may define: those with as many parameters, a
       definition declaring one function, [dcl.meaning]/1) */
    int written = definition_parameter_count(o.definition);
    for (sema::Declared overload : overloads_of(first)) {
        if (written >= 0 && entities[overload].kind == Entity::Kind::Function &&
            type_table[entities[overload].type.unqualified()].kind ==
                Type::Kind::Function &&
            !signature(overload).variadic() &&
            signature(overload).parameter_count() !=
                static_cast<uint32_t>(written))
            continue;
        if (entities[overload].member_definition_needed ||
            (entities[overload].virtual_ && !entities[overload].pure &&
             !vtable_elsewhere) ||
            (explicit_definition &&
             explicitly_instantiated(declared_of(overload)) ==
                 EntityDetails::InstantiationKind::Definition))
            return true;
    }
    return false;
}

void SemanticAnalysis::explicit_instantiation_record(sema::Declared e,
                                                     SyntaxRef declaration)
{
    ExplicitInstantiationUnit x;
    x.entity = e;
    x.declaration = declaration;
    explicit_instantiations.append(x);
}

/* (ill-formed outranks not analysed: the first of each is kept) */
void SemanticAnalysis::explicit_instantiation_verdict(sema::Declared e,
                                                      AnalysisResult r,
                                                      uint32_t failure,
                                                      bool argument_dependent)
{
    if (r == AnalysisResult::WellFormed)
        return;
    for (ExplicitInstantiationUnit &x : explicit_instantiations) {
        if (x.entity != e || x.verdict == AnalysisResult::IllFormed)
            continue;
        if (r == AnalysisResult::IllFormed) {
            x.verdict = r;
            x.argument_dependent = argument_dependent;
            continue;
        }
        if (x.verdict == AnalysisResult::WellFormed) {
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
bool SemanticAnalysis::explicit_instantiation_takes_verdict(
    const ExplicitInstantiationUnit &x) const
{
    if (x.verdict == AnalysisResult::IllFormed)
        return x.argument_dependent;
    if (x.verdict != AnalysisResult::Unsupported || !x.failure)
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
bool SemanticAnalysis::static_member_destructor_needed(QualifiedType type)
{
    type = element_type(type);
    const auto &object = type_table[type.unqualified()];
    if (object.kind != Type::Kind::ClassType)
        return false;
    Optional<sema::Declared> destructor =
        declared_or_none(entity_table[object.entity].details().destructor);
    if (!destructor ||
        entity_table[destructor.value()].member_definition_needed)
        return false;
    entity_table[destructor.value()].member_definition_needed = true;
    return true;
}

/* [class.dtor]/12, [basic.def.odr]/8: the deallocation function a virtual
   destructor's class chose is odr-used where the destructor is defined:
   here by the deleting destructor, which the class's virtual table names.
   Whether it became needed */
bool SemanticAnalysis::deleting_destructor_needs(sema::Class c,
                                                 sema::Function destructor)
{
    Optional<const DynamicClass &> d = c.dynamic_record();
    /* (a destructor defined here is emitted with its deleting destructor,
       the table's or not: squirrel's SQCollectable, whose table waits for
       the unit with its key function) */
    if (!d || !d->deallocation ||
        entity_table[d->deallocation].member_definition_needed ||
        !(virtual_table_needed(c) ||
          entity_table[destructor].member_definition_needed))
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
void SemanticAnalysis::note_inert_candidates()
{
    const Entities &entities = entity_table;
    emitted_inert.resize(entities.size());
    for (Inert &i : emitted_inert)
        i = Inert::No;
    for (sema::Declared f : emitted_candidates) {
        const Entity &x = entities[f];
        if (x.kind == Entity::Kind::Variable) {
            /* (a static data member's destructor is asked for) */
            if (!x.defined || x.nonstatic_member || x.automatic ||
                x.enclosing.is_global())
                emitted_inert[f] = Inert::Always;
            continue;
        }
        if (x.kind != Entity::Kind::Function || x.member_definition_needed ||
            (x.virtual_ && x.special == Entity::SpecialMember::Destructor))
            continue;
        if (!x.defined || x.member_body_deferred ||
            x.details().unsupported_body || x.deleted || x.implicit)
            emitted_inert[f] = Inert::Always;
        else if (x.inline_)
            emitted_inert[f] = Inert::WithoutExplicitDefinitions;
    }
}

bool SemanticAnalysis::emitted_functions_needed()
{
    bool marked = false;
    /* (read through the const table: a non-const access to a prefix's
       entity copies it into the unit's overlay) */
    const Entities &entities = entity_table;
    /* OPTIMIZATION: the functions and variables made since the last call
       join the candidates; a function marked needed leaves them (each
       round of instantiate_pending walked every entity) */
    for (sema::Declared d : declared_from(emitted_scanned)) {
        Entity::Kind k = entities[d].kind;
        if (k == Entity::Kind::Function || k == Entity::Kind::Variable)
            emitted_candidates.append(d);
    }
    common::keep_max(emitted_scanned, entity_table.size());
    size_t kept = 0;
    for (size_t c = 0; c < emitted_candidates.size(); c++) {
        const sema::Declared f = emitted_candidates[c];
        if (inert_here(f)) {
            emitted_candidates[kept++] = f;
            continue;
        }
        /* (the walk waits on memory: entities are large) */
        if (c + 16 < emitted_candidates.size() &&
            !inert_here(emitted_candidates[c + 16]))
            port::prefetch(&entities[emitted_candidates[c + 16]]);
        const Entity &x = entities[f];
        if (x.kind != Entity::Kind::Function || !x.member_definition_needed)
            emitted_candidates[kept++] = f;
        if (x.kind == Entity::Kind::Variable && x.defined &&
            !x.nonstatic_member && !x.automatic && !x.enclosing.is_global() &&
            entities[x.enclosing].kind == Entity::Kind::ClassType) {
            marked = static_member_destructor_needed(x.type) || marked;
            continue;
        }
        if (x.kind == Entity::Kind::Function && x.virtual_ &&
            x.special == Entity::SpecialMember::Destructor)
            marked = deleting_destructor_needs(x.enclosing.to_class(),
                                               function_of(f)) ||
                     marked;
        if (x.kind != Entity::Kind::Function || !x.defined ||
            x.member_definition_needed || x.member_body_deferred ||
            x.details().unsupported_body || x.deleted || x.implicit ||
            (x.inline_ && explicitly_instantiated(declared_of(f)) !=
                              EntityDetails::InstantiationKind::Definition))
            continue;
        if (explicitly_instantiated(declared_of(f)) ==
            EntityDetails::InstantiationKind::Declaration)
            continue;
        entity_table[f].member_definition_needed = true;
        marked = true;
    }
    emitted_candidates.resize(kept);
    return marked;
}

/* [temp.point]/7, [basic.lookup.argdep]/4: "the lookup includes
   declarations visible at the point of instantiation": an instantiation made
   at the prefix's end does not see the translation unit's, so what it
   searched is kept */
void SemanticAnalysis::note_search(sema::Scope scope, uint32_t name) const
{
    uint64_t key = (uint64_t{scope.index().index()} << 32) | name;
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
uint64_t SemanticAnalysis::bound_signature(uint64_t key) const
{
    sema::Scope scope = scope_at(EntityIndex{static_cast<uint32_t>(key >> 32)});
    uint64_t signature = 0;
    for (sema::Declared e :
         overloads_of(entity_table.find(scope, static_cast<uint32_t>(key))))
        signature = common::hash_combine(signature, e.index().index() + 1);
    return signature;
}

void SemanticAnalysis::instantiate_so_far(bool all)
{
    all_instantiable_early = all;
    record_searches = all;
    instantiate_pending(false);
    all_instantiable_early = false;
    record_searches = false;
    for (uint64_t key : early_searched)
        early_found.append(bound_signature(key));
    prefix_instantiations = instantiations.size();
}

bool SemanticAnalysis::early_instantiation_changed() const
{
    if (later_partial_specialization)
        return true;
    for (uint32_t partial : later_class_specializations)
        if (later_specialization_could_match(partial))
            return true;
    for (size_t i = 0; i < early_found.size(); i++)
        if (bound_signature(early_searched[i]) != early_found[i])
            return true;
    bool joined = false;
    for (sema::Declared d : declared_from(prefix_entities)) {
        const Entity &x = entity_table[d];
        /* an inline namespace joins its enclosing one's search */
        if (x.kind == Entity::Kind::NamespaceEntity && x.inline_ &&
            !x.enclosing.is_global() &&
            x.enclosing.index().index() < prefix_entities) {
            joined = true;
            break;
        }
    }
    return joined;
}

/* [temp.point]/7: the definitions of the specializations used, after the
   translation unit's declarations (each may use more) */
void SemanticAnalysis::instantiate_pending(bool at_end)
{
    /* (reads through the const table: a non-const access to a prefix's
       entity copies its record into the unit's overlay) */
    const Entities &entities = entity_table;
    size_t next_definition = 0;
    bool progress = false;
    do {
        progress = emitted_functions_needed();
        progress = pass_deferred_needs() || progress;
        /* by index: a body's definition appends to postponed_bodies */
        // NOLINTNEXTLINE(modernize-loop-convert): the loop appends to the array it walks
        for (size_t i = 0; i < postponed_bodies.size(); i++) {
            const PostponedBody b = postponed_bodies[i];
            if (!at_end && b.c && !instantiable_early(b.declaration))
                continue;
            if (b.c && b.implicit) {
                postponed_bodies[i].c = {};
                InstantiationContext context;
                enter_instantiation(context, b.scope.value(), b.declaration);
                (void)implicit_definitions(class_of(index_of(b.c)), b.body);
                leave_instantiation(context);
                progress = true;
                continue;
            }
            if (b.c && b.free_function) {
                if (!entities[b.function].member_definition_needed)
                    continue;
                postponed_bodies[i].c = {};
                entity_table[b.function].member_body_deferred = false;
                InstantiationContext context;
                enter_instantiation(context, b.scope.value(), b.declaration);
                ScopedValue<SourceOrder> ordinary(source_order,
                                                  source_order_here());
                for (uint32_t k = 0; k < b.parameter_count; k++)
                    function_parameters.append(
                        postponed_parameters[b.first_parameter + k]);
                last_declared = b.function;
                entity_table[b.function].defined = true;
                size_t unsupported_before = unsupported.size();
                AnalysisResult r = analyse_any_function_body(
                    b.body, b.body.function_definition().function_body());
                (void)defer_unsupported_body(b.body,
                                             function_of(b.function.value()),
                                             unsupported_before, r);
                leave_instantiation(context);
                progress = true;
                continue;
            }
            if (b.c && b.member_definition) {
                if (b.function) {
                    if (!entity_table[b.function].member_definition_needed &&
                        (b.after_explicit_instantiation ||
                         explicitly_instantiated(b.function.value()) !=
                             EntityDetails::InstantiationKind::Definition))
                        continue;
                } else if (!member_definition_wanted(b)) {
                    continue;
                }
                postponed_bodies[i].c = {};
                /* the outcome is kept on the member and its refusals */
                (void)define_template_member(b.member_definition - 1,
                                             b.instantiation, true);
                progress = true;
                continue;
            }
            /* (a virtual function's body waits for no use of its own: its
               class's virtual table needs it, [temp.inst]/11) */
            if (!b.c || (b.function && !entities[b.function].virtual_ &&
                         !entities[b.function].member_definition_needed &&
                         explicitly_instantiated(b.function.value()) !=
                             EntityDetails::InstantiationKind::Definition))
                continue;
            postponed_bodies[i].c = {};
            if (b.function && entities[b.function].member_body_deferred)
                entity_table[b.function].member_body_deferred = false;
            InstantiationContext context;
            enter_instantiation(context, b.scope.value(), b.declaration);
            /* [temp.explicit]/10: an explicit instantiation definition
               of the class instantiates the members defined at that
               point: one ill-formed for these arguments makes the
               explicit instantiation ill-formed, not the template */
            sema::Scope explicit_class = scope_at(index_of(b.c));
            while (!explicit_class.is_global() &&
                   entities[explicit_class].kind == Entity::Kind::ClassType &&
                   entities[explicit_class].details().explicitly_instantiated !=
                       EntityDetails::InstantiationKind::Definition)
                explicit_class = entities[explicit_class].enclosing;
            bool explicit_ =
                !explicit_class.is_global() &&
                entities[explicit_class].kind == Entity::Kind::ClassType;
            uint32_t failure = 0;
            uint32_t dependent_before = dependent_errors;
            uint32_t independent_before = independent_errors;
            AnalysisResult r =
                instantiated_member_body(class_of(index_of(b.c)), b.body,
                                         b.function || explicit_, failure);
            /* (as instantiate_definition's) */
            bool dependent = dependent_errors > dependent_before &&
                             independent_errors == independent_before;
            leave_instantiation(context);
            if (explicit_)
                explicit_instantiation_verdict(declared_of(explicit_class), r,
                                               failure, dependent);
            else if (r == AnalysisResult::IllFormed && dependent &&
                     b.function && entity_table[b.function].member_needed_by)
                use_ill_formed(entity_table[b.function].member_needed_by);
            progress = true;
        }
        for (; next_definition < pending_definitions.size();
             next_definition++) {
            uint32_t index = pending_definitions[next_definition];
            if (!instantiations.at_index(index).pending)
                continue;
            sema::Declared t =
                instantiations.at_index(index).template_entity.value();
            const FunctionTemplate ft =
                function_templates[entities[t].template_record];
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
    report_temporary_references();
    if (!at_end)
        return;
    /* [temp.explicit]/10, /12: an explicit instantiation definition
       instantiated the definitions it names, and takes their verdict */
    for (const ExplicitInstantiationUnit &x : explicit_instantiations) {
        if (!explicit_instantiation_takes_verdict(x))
            continue;
        for (AnalysedDeclaration &d : declarations) {
            if (d.node != x.declaration ||
                d.result == AnalysisResult::IllFormed)
                continue;
            if (x.verdict == AnalysisResult::IllFormed) {
                d.result = AnalysisResult::IllFormed;
                continue;
            }
            unsupported.append(body_failures[x.failure - 1]);
            d.result = AnalysisResult::Unsupported;
            d.first_unsupported = (unsupported.size() - 1);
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
void SemanticAnalysis::bind_specialization_parameters(sema::Scope e,
                                                      uint32_t record,
                                                      uint32_t index)
{
    const FunctionTemplate ft =
        function_templates[TemplateRef::from_number(record)];
    const InstantiationRecord x = instantiations.at_index(index);
    for (uint32_t i = 0; i < ft.parameter_count && i < x.argument_count; i++)
        bind_template_argument(
            e, template_parameter_entities[ft.first_parameter + i].value(),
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
AnalysisResult SemanticAnalysis::declare_specialization(
    SyntaxRef declaration, TokenIndex id, QualifiedType type,
    const Specified &s, ExceptionSpecification exceptions,
    Optional<sema::Declared> &declared_entity)
{
    uint32_t index = instantiating - 1;
    instantiating = 0;
    InstantiationRecord &record = instantiations.at_index(index);
    if (record.specialization) {
        /* the definition of a specialization whose declaration was
           instantiated before */
        declared_entity = declared_or_none(record.specialization);
        bind_specialization_parameters(
            scope_at(index_of(declared_entity)),
            entity_table[record.template_entity].template_record.number(),
            index);
        return AnalysisResult::WellFormed;
    }
    /* (a copy: making the entity can move the table) */
    const Entity t = entity_table[record.template_entity];
    /* (a member function template is inline, [class.mfct]/1; the
       definition's declarator may leave out the inline of an earlier
       declaration, [dcl.inline]/5) */
    bool inline_ = s.inline_ || !is_namespace(declared_or_none(t.enclosing));
    if ((inline_ && !t.inline_) || s.constexpr_ != t.constexpr_)
        return not_supported_because(
            declaration, "temp.inst",
            "a member function template definition whose inline or constexpr "
            "differs from its declaration");
    const sema::FunctionDeclaration e = new_function(t.name, t.enclosing);
    e.declare_type(type);
    /* [temp.inst]/15: the specification its declarator's substitution
       gave */
    e.declare_exceptions(resolved_exceptions(exceptions, type, s.gnu_flags));
    e.declare_linkage(t.linkage_of_name);
    /* ([impl.clang] a local type that other units have too, of an inline
       function, is no reason: clang's VisibleNoLinkage) */
    if (type_without_external_linkage(type, true, true))
        e.declare_linkage(Entity::Linkage::Internal);
    e.declare_inline();
    /* (vague linkage, [temp.inst]: inline in its own right only when
       the template is, [dcl.inline]) */
    entity_table[e].inline_for_linkage =
        (!t.inline_ || t.inline_for_linkage) && !t.constexpr_;
    entity_table[e].constexpr_ = t.constexpr_;
    entity_table[e].immediate = t.immediate;
    entity_table[e].operator_function = t.operator_function;
    entity_table[e].conversion_function = t.conversion_function;
    entity_table.set(entity_table[e], &EntityDetails::implemented,
                     t.details().implemented);
    entity_table[e].instantiation = InstantiationRef::at(index);
    /* a member function template's specialization: a member function of
       its class ([temp.mem]) */
    entity_table[e].nonstatic_member = t.nonstatic_member;
    entity_table[e].explicit_object = t.explicit_object;
    entity_table[e].member_cv = t.member_cv;
    entity_table[e].member_ref = t.member_ref;
    e.declare_access(t.access);
    e.declare_special_member(t.special);
    /* [dcl.fct.spec]/2: a dependent condition is the specialization's own */
    e.declare_explicit(t.explicit_);
    if (t.explicit_dependent)
        e.declare_explicit(s.explicit_);
    entity_table.add_declaration(e, declaration);
    const FunctionTemplate ft = function_templates[t.template_record];
    entity_table[e].gnu_flags = ft.gnu_flags;
    if (ft.enable_if)
        entity_table.set(entity_table[e], &EntityDetails::enable_if,
                         ft.enable_if);
    entity_table[e].abi_tag = ft.abi_tag;
    for (Optional<sema::Declared> parameter : template_parameters_of(ft)) {
        uint32_t name = entity_table[parameter].name;
        entity_table.bind(e, name, entity_table.find(current_scope, name));
    }
    record.specialization = e;
    /* (clang's specialization is declared where its template is defined,
       which a template declared before is not yet: no name to claim) */
    TokenIndex claimed = id;
    if (!ft.definition)
        claimed = 0;
    declare_name(declaration, e, claimed, type, false);
    declared_entity = e;
    return AnalysisResult::WellFormed;
}

/*
 * declare()'s part for the variable of a variable template's
 * specialization (instantiate_variable): of the template's namespace, its
 * name not bound there, inline ([temp.inst]/7's implicit instantiation,
 * which clang emits linkonce_odr where used).
 */
AnalysisResult SemanticAnalysis::declare_variable_specialization(
    SyntaxRef declaration, QualifiedType type, const Specified &s,
    bool initialized, Optional<sema::Declared> &declared_entity)
{
    uint32_t index = variable_instantiating - 1;
    variable_instantiating = 0;
    /* [temp.expl.spec]/14: the definition of an explicit specialization
       of a static data member template declared before (without an
       initializer): the same entity, now defined (variable_specialization) */
    Optional<sema::Declared> existing =
        declared_or_none(instantiations.at_index(index).specialization);
    if (existing) {
        sema::Declared declared = existing.value();
        /* [dcl.array]/3 ([basic.types]/6): an array of unknown
           bound completed by the definition */
        const struct Type &before =
            type_table[entity_table[declared].type.unqualified()];
        if (before.kind == Type::Kind::Array && !before.bound_known &&
            type_table[type.unqualified()].kind == Type::Kind::Array)
            entity_table[declared].type = type;
        /* (an implicit instantiation defined after its first use:
           inline, as instantiated defined) */
        if (!instantiations.at_index(index).explicit_specialization)
            entity_table[declared].inline_ = true;
        entity_table.add_declaration(declared, declaration);
        entity_table[declared].defined = true;
        declared_entity = declared;
        return AnalysisResult::WellFormed;
    }
    /* (a copy: making the entity can move the table) */
    const Entity t =
        entity_table[instantiations.at_index(index).template_entity];
    bool explicit_ = instantiations.at_index(index).explicit_specialization;
    if ((s.constexpr_ != t.constexpr_ && !explicit_) || s.extern_ || s.typedef_)
        return not_supported_because(
            declaration, "temp.inst",
            "a variable template definition declared extern or typedef, or "
            "differing in constexpr");
    const sema::VariableDeclaration e = new_variable(t.name, t.enclosing);
    e.declare_type(type);
    e.declare_linkage(t.linkage_of_name);
    /* ([basic.link]/3.1: static gives internal linkage at namespace scope; a
       static data member template has its class's) */
    if ((s.static_ && !is_class_entity(t.enclosing)) ||
        type_without_external_linkage(type, true))
        e.declare_linkage(Entity::Linkage::Internal);
    /* ([temp.expl.spec]/12: an explicit specialization's as declared) */
    /* ([dcl.constexpr]/1: a static data member declared constexpr is
       inline) */
    bool constexpr_member =
        s.constexpr_ && !t.enclosing.is_global() &&
        entity_table[t.enclosing].kind == Entity::Kind::ClassType;
    entity_table[e].inline_ = !explicit_ || s.inline_ || constexpr_member;
    entity_table[e].constexpr_ = s.constexpr_;
    /* [temp.inst]/3: a specialization of a variable template whose
       declaration is no definition (a static data member template not
       defined) is an implicit instantiation of no definition: an external
       reference */
    entity_table[e].defined = explicit_ || t.defined;
    /* [temp.expl.spec]/14: "An explicit specialization of a static data
       member of a template ... is a definition if the declaration includes
       an initializer; otherwise, it is a declaration" */
    if (explicit_ && !initialized && !s.inline_ && !s.constexpr_ &&
        is_class_entity(t.enclosing))
        entity_table[e].defined = false;
    if (!entity_table[e].defined)
        entity_table[e].inline_ = false;
    entity_table[e].instantiation = InstantiationRef::at(index);
    entity_table.add_declaration(e, declaration);
    set_instantiation_specialization(index, declared_of(e));
    declare_name(declaration, e, 0, type, false);
    declared_entity = e;
    return AnalysisResult::WellFormed;
}

bool SemanticAnalysis::enumerator_value(sema::Enumerator e,
                                        uint64_t &magnitude) const
{
    const Entity &x = entity_table[e];
    magnitude = x.value;
    FundamentalType underlying = fundamental_of(x.type);
    const struct Type &record = type_table[x.type.unqualified()];
    if (record.kind == Type::Kind::Enumeration)
        underlying = as_enumeration(x.type)->underlying();
    if (!fundamental_type_is_signed(tokens.files.behavior, underlying) ||
        static_cast<int64_t>(x.value) >= 0)
        return false;
    magnitude = 0 - x.value;
    return true;
}

bool SemanticAnalysis::specialization_value(sema::Declared e, uint32_t i,
                                            uint64_t &magnitude, bool &negative,
                                            uint32_t &parameter,
                                            uint32_t element) const
{
    const TemplateArgument &a = specialization_template_argument(e, i, element);
    magnitude = a.value;
    negative = false;
    parameter = 0;
    if (a.kind != TemplateArgument::KindT::Value)
        return false;
    /* (a value-dependent expression: not mangled yet) */
    if (a.template_entity &&
        entity_table[a.template_entity].kind == Entity::Kind::DependentValue)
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

bool SemanticAnalysis::specialization_dependent_value(sema::Declared e,
                                                      uint32_t i,
                                                      uint32_t element) const
{
    const TemplateArgument &a = specialization_template_argument(e, i, element);
    return a.kind == TemplateArgument::KindT::Value && a.template_entity &&
           entity_table[a.template_entity].kind == Entity::Kind::DependentValue;
}

bool SemanticAnalysis::dependent_parameter_type(sema::TemplateName t,
                                                uint32_t i,
                                                QualifiedType &type) const
{
    for (uint32_t k = template_record(t).number(); k;
         k = templates_by_entity.after(k)) {
        const FunctionTemplate &ft =
            function_templates[TemplateRef::from_number(k)];
        if (i >= ft.parameter_count)
            continue;
        const Entity &p =
            entity_table[template_parameter_entities[ft.first_parameter + i]];
        /* [impl.clang]: a parameter declared with a placeholder
           (template <auto V>) is mangled as one of a dependent type,
           "Tn" "Da" ([dcl.type.auto.deduct]/2) */
        bool placeholder =
            type_table[p.type.unqualified()].kind == Type::Kind::Placeholder;
        if (p.kind != Entity::Kind::None ||
            !(placeholder || depends_on_template_parameter(p.type)))
            return false;
        type = p.type;
        return true;
    }
    return false;
}

SyntaxRef SemanticAnalysis::parameter_type_constraint(sema::TemplateName t,
                                                      uint32_t i) const
{
    for (uint32_t k = template_record(t).number(); k;
         k = templates_by_entity.after(k)) {
        const FunctionTemplate &ft =
            function_templates[TemplateRef::from_number(k)];
        if (i >= ft.parameter_count)
            continue;
        TemplateParameterParts x;
        if (!template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], x))
            return 0;
        return x.constraint;
    }
    return 0;
}

bool SemanticAnalysis::specialization_template_name(
    sema::Declared e, uint32_t i, Optional<sema::Declared> &named,
    uint32_t &parameter, uint32_t element) const
{
    const TemplateArgument &a = specialization_template_argument(e, i, element);
    named = {};
    parameter = 0;
    if (a.kind != TemplateArgument::KindT::TemplateName)
        return false;
    /* (a dependent one names no template yet) */
    if (!a.template_entity && a.type.unqualified())
        return false;
    named = declared_in_field(a.value);
    if (a.template_entity) {
        named = declared_or_none(index_of(a.template_entity));
        parameter = static_cast<uint32_t>(a.value) + 1;
    }
    return true;
}

bool SemanticAnalysis::specialization_dependent_template_name(
    sema::Declared e, uint32_t i, TypeIndex &member, uint32_t element) const
{
    const TemplateArgument &a = specialization_template_argument(e, i, element);
    member = {};
    if (a.kind != TemplateArgument::KindT::TemplateName || a.template_entity ||
        !a.type.unqualified())
        return false;
    member = a.type.unqualified();
    return true;
}

bool SemanticAnalysis::specialization_address(sema::Declared e, uint32_t i,
                                              Optional<sema::Declared> &object,
                                              bool &reference,
                                              uint32_t element) const
{
    const TemplateArgument &a = specialization_template_argument(e, i, element);
    object = {};
    reference = false;
    if (a.kind != TemplateArgument::KindT::Value || a.template_entity ||
        !a.value || !address_parameter_type(a.type))
        return false;
    object = declared_in_field(a.value);
    reference =
        type_table[a.type.unqualified()].kind == Type::Kind::LvalueReference;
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
void SemanticAnalysis::enter_instantiation(InstantiationContext &c,
                                           sema::Scope scope,
                                           SyntaxRef declaration)
{
    c.scope = current_scope;
    c.defining_class = scope_of(defining_class);
    c.explicit_declaration_names = explicit_declaration_names;
    c.last_declared = last_declared;
    c.member_scope = template_member_scope;
    c.declaration = current_declaration;
    c.horizon = lookup_horizon;
    c.callee = overloaded_callee;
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
    c.unrelated_access = unrelated_access_context;
    unrelated_access_context = false;
    c.in_condition = in_condition;
    c.claimable = declarations_claimable;
    c.expanding = expanding;
    c.function = std::move(function_state);
    function_state = FunctionContext();
    c.declarator = save_function_declarator();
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
    c.dmi_enclosing_function = dmi_enclosing_function;
    initialized_member = {};
    dmi_enclosing_function = {};
    /* [expr.prim.lambda.closure]/1: each lambda-expression of the
       instantiated definition is its own, not the one of the declaration
       or deduction whose initializer asked for it: a closure kept for that
       one is not reused (Map<K, V>::keys()'s lambda in Map<int, Summary> and
       Map<int, long> named from one initializer) */
    c.closure_reuse = closure_reuse;
    closure_reuse = ClosureKey{};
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
    defining_class = {};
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

void SemanticAnalysis::leave_instantiation(InstantiationContext &c)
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
    dmi_enclosing_function = c.dmi_enclosing_function;
    closure_reuse = c.closure_reuse;
    skip_unneeded_member_body = c.skip_unneeded_member_body;
    current_scope = scope_at(c.scope);
    defining_class = class_or_none(c.defining_class);
    explicit_declaration_names = c.explicit_declaration_names;
    last_declared = c.last_declared;
    template_member_scope = c.member_scope;
    current_declaration = c.declaration;
    lookup_horizon = c.horizon;
    overloaded_callee = c.callee;
    instantiating = c.instantiating;
    class_instantiating = c.class_instantiating;
    variable_instantiating = c.variable_instantiating;
    unevaluated = c.unevaluated;
    unevaluated_operator = c.unevaluated_operator;
    default_argument_unevaluated = c.default_argument_unevaluated;
    default_argument_substituting = c.default_argument_substituting;
    declaration_access = c.access;
    unrelated_access_context = c.unrelated_access;
    in_condition = c.in_condition;
    declarations_claimable = c.claimable;
    expanding = c.expanding;
    function_state = std::move(c.function);
    restore_function_declarator(std::move(c.declarator));
    expressions.resize(c.expressions_before);
    name_uses.resize(c.uses_before);
}

void SemanticAnalysis::instantiations_specializing(
    sema::Function f, OwnedArray<uint32_t> &out) const
{
    out.clear();
    instantiations_by_specialization.update(
        instantiations,
        [](const InstantiationRecord &x) { return x.specialization; });
    late_specializations_by_entity.update(
        late_specializations,
        [](const LateSpecialization &l) { return index_of(l.specialization); });
    for (uint32_t i = instantiations_by_specialization.first(f.index()); i;
         i = instantiations_by_specialization.after(i))
        out.append(i - 1);
    for (uint32_t i = late_specializations_by_entity.first(f.index()); i;
         i = late_specializations_by_entity.after(i))
        out.append(late_specializations[i - 1].index);
    std::sort(out.begin(), out.begin() + out.size(),
              [](uint32_t a, uint32_t b) { return a < b; });
    size_t kept = 0;
    for (size_t i = 0; i < out.size(); i++)
        if ((!kept || out[kept - 1] != out[i]) &&
            instantiations.at_index(out[i]).specialization == f)
            out[kept++] = out[i];
    out.resize(kept);
}

} // namespace cplusplus
