/*
 * constraints.cpp: [temp.concept] concept definitions and [temp.constr]
 * template constraints: whether a constraint-expression is satisfied for
 * template arguments.
 *
 * [temp.constr.constr]/1: "A constraint is a sequence of logical
 * operations and operands that specifies requirements on template
 * arguments."  A conjunction (&&) and a disjunction (||) are evaluated
 * left to right, the right operand only when the left does not decide
 * ([temp.constr.op]/3, /4); any other expression is an atomic constraint
 * ([temp.constr.atomic]), its template parameters substituted: a
 * substitution that fails leaves it not satisfied, else it is a constant
 * expression of type bool.  Normal forms ([temp.constr.normal]) and the
 * ordering of constrained declarations by them ([temp.constr.order]) are
 * not formed yet.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [temp.concept]/1, /2: template<template-parameter-list> concept C =
 * constraint-expression;.  /3: "A concept-definition shall inhabit a
 * namespace scope"; /4: "A concept shall not have associated
 * constraints": no requires-clause.
 * Recorded as a template whose definition is the constraint-expression,
 * analysed for each concept-id's arguments (concept_id).
 */
AnalysisResult
SemanticAnalysis::concept_definition(SyntaxRef n, ConceptDefinition definition)
{
    sema::Scope outer = current_scope;
    OwnedArray<SyntaxRef> parameters;
    /* [temp.concept]/4: "A concept shall not have associated
       constraints": a requires-clause in its template-head */
    if (head_constraint(n))
        return ill_formed(head_constraint(n),
                          "a concept shall not have associated constraints",
                          "temp.concept");
    VTRY(r, template_head_parameters(n, parameters, true));
    SyntaxElement concept_name = first_element(definition.elements(1));
    if (definition.size() != 5 || !concept_name.is_token())
        return not_supported_because(
            n, "temp.concept", "a concept definition of an unhandled form");
    uint32_t name = tokens.identifier(concept_name.token());
    if (entity_table.find(outer, name))
        return not_supported_because(
            n, "temp.concept",
            "a concept whose name is already declared in the scope");
    uint32_t index = 0, first = 0;
    sema::Scope scope;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, name, index,
                                         scope, first));
    FunctionTemplate record =
        new_template(name, outer, n, index, first, parameters.size());
    entity_table[record.entity].defined = true;
    record.definition = definition;
    record.is_concept = true;
    hold_template_name(record, name, outer);
    return AnalysisResult::WellFormed;
}

TemplateRef
SemanticAnalysis::concept_of(Optional<sema::Declared> e_declared) const
{
    Optional<sema::Declared> e = e_declared;
    return template_of_form(e, &FunctionTemplate::is_concept);
}

/*
 * [temp.names]/8: "A concept-id is a simple-template-id where the
 * template-name is a concept-name.  A concept-id is a prvalue of type
 * bool, and does not name a template specialization.  A concept-id
 * evaluates to true if the concept's normalized constraint-expression is
 * satisfied ([temp.constr.constr]) by the specified template arguments
 * and false otherwise."  Of dependent arguments: not analysed.
 */
AnalysisResult SemanticAnalysis::concept_id(SyntaxRef n, TemplateRef ct,
                                            ExpressionMeaning &m)
{
    OwnedArray<TemplateArgument> arguments;
    /* [temp.constr.normal]/1.4: a concept-id's arguments are substituted
       into the normal form's atomic constraints, each only where it is
       checked, and [temp.constr.atomic]/3: a substitution that fails makes
       that atomic constraint not satisfied.  An argument that fails is
       taken back and its parameter marked: the atomic constraints of the
       concept that name it are not satisfied, the others are checked */
    OwnedArray<bool> failed;
    if (substituting && concept_id_is_atom(n))
        failed_arguments = failed;
    AnalysisResult r = template_id_arguments(n, ct, arguments);
    failed_arguments = none_value;
    if (r != AnalysisResult::WellFormed)
        return r;
    bool any = false;
    for (bool f : failed)
        any = any || f;
    if (any) {
        const FunctionTemplate c = function_templates[ct];
        const sema::ScopeDeclaration scope =
            new_block_scope(declaring_scope(c.entity));
        size_t mark = invalid_parameters.size();
        for (uint32_t i = 0; i < c.parameter_count; i++) {
            Optional<sema::Declared> p = template_parameters_of(c)[i];
            bind_template_argument(scope, p.value(), arguments[i]);
            if (i < failed.size() && failed[i]) {
                Optional<sema::Declared> bound =
                    scope.bound(entity_table[p].name);
                if (!bound)
                    return not_supported_because(
                        n, "temp.constr.atomic",
                        "an argument that failed to substitute, whose "
                        "parameter cannot be marked");
                invalid_parameters.append(bound.value());
            }
        }
        bool satisfied = false;
        r = constraint_satisfied(first_element(c.definition.elements(3)), scope,
                                 c.declaration.first_token(), satisfied);
        invalid_parameters.resize(mark);
        if (r != AnalysisResult::WellFormed)
            return r;
        m = integer_constant(FundamentalType::Bool, satisfied, n.first_token());
        return AnalysisResult::WellFormed;
    }
    if (dependent_arguments(arguments))
        return not_supported_because(n, "temp.constr",
                                     "a concept-id with dependent arguments");
    bool satisfied = false;
    VTRY_SET(r, concept_satisfied(n, ct, arguments, satisfied));
    m = integer_constant(FundamentalType::Bool, satisfied, n.first_token());
    return AnalysisResult::WellFormed;
}

/*
 * [expr.prim.req.compound]/1.3 and [temp.param]/4: whether the
 * immediately-declared constraint of the type-constraint q, C<U, A...>,
 * is satisfied for the type u (the current scope has the template
 * arguments bound).  A substitution failure in A... is "not satisfied".
 */
AnalysisResult SemanticAnalysis::type_constraint_satisfied(SyntaxElement q,
                                                           QualifiedType u,
                                                           bool &satisfied)
{
    satisfied = false;
    uint32_t parts = q.size();
    uint32_t name_at = 0;
    DeclarationTail written(SyntaxRef(q), 0);
    SyntaxElement concept_name = written.first;
    if (!q.is_token() && parts >= 2 &&
        written.first.is(SyntaxKind::NestedNameSpecifier)) {
        name_at = 1;
        concept_name = written.second;
    }
    uint32_t rest = parts - name_at;
    if (q.is_token() || (rest != 1 && rest < 3) || !concept_name.is_token())
        return not_supported_because(q, "temp.param",
                                     "a type-constraint of an unhandled form");
    Optional<sema::Declared> named = {};
    if (name_at) {
        VTRY_VALUE(ns, nested_name_specifier(written.first));
        if (ns.entity.is_global())
            return not_supported_because(
                q, "temp.param", "a type-constraint with an unknown qualifier");
        LookupResult found =
            lookup_qualified(ns.entity, tokens.identifier(concept_name.token()),
                             LookupFilter::Any);
        if (!found.ambiguous) {
            if (found.entity)
                named = found.entity;
            else if (found.unknown && found.unknown_entity)
                named = found.unknown_entity;
        }
    } else {
        named = constraint_concept(current_scope, concept_name.token());
    }
    TemplateRef ct = 0;
    if (named)
        ct = concept_of(named);
    if (!ct ||
        (rest == 1 && function_templates[ct].parameter_count != 1 &&
         !(function_templates[ct].parameter_count == 2 &&
           template_parameter_is_pack(function_templates[ct].first_parameter +
                                      1))) ||
        template_parameter_is_pack(function_templates[ct].first_parameter))
        return not_supported_because(q, "temp.param",
                                     "a type-constraint naming no concept with "
                                     "a suitable parameter list");
    OwnedArray<TemplateArgument> arguments;
    TemplateArgument first;
    first.kind = TemplateArgument::KindT::Type;
    first.type = u;
    arguments.append(first);
    if (rest == 1 && function_templates[ct].parameter_count == 2) {
        arguments.append(make_pack({}));
    } else if (rest != 1) {
        bool ok = false;
        VTRY(r, try_substitution(
                    [&]() { return template_id_arguments(q, ct, arguments); },
                    ok));
        if (!ok)
            return AnalysisResult::WellFormed;
    }
    if (dependent_arguments(arguments))
        return not_supported_because(
            q, "temp.constr", "a type-constraint with dependent arguments");
    return concept_satisfied(q, ct, arguments, satisfied);
}

/*
 * [expr.prim.req]/5-6: whether the requirement r of a requires-expression
 * holds, the local parameters and the template arguments bound in the
 * current scope, in an unevaluated operand.  What does not substitute
 * validly is not satisfied; what is valid but not understood is refused.
 */
AnalysisResult SemanticAnalysis::requirement_satisfied(SyntaxElement r,
                                                       bool &satisfied)
{
    satisfied = true;
    SubstitutionMark mark = mark_substitution();
    AnalysisResult result = AnalysisResult::WellFormed;
    if (r.is(SyntaxKind::TypeRequirement)) {
        /* [expr.prim.req.type]/1: "A type-requirement asserts the validity
           of a type" */
        TypeIndex type = 0;
        Qualifiers cv = cv_none;
        result = typename_type(r, type, cv);
        if (result == AnalysisResult::WellFormed &&
            depends_on_template_parameter(QualifiedType::make(type, cv_none)))
            return not_supported_because(
                r, "expr.prim.req", "a type requirement that stays dependent");
    } else if (r.is(SyntaxKind::SimpleRequirement)) {
        /* [expr.prim.req.simple]/1: "A simple-requirement asserts the
           validity of an expression", an unevaluated operand */
        ExpressionMeaning v;
        result = expression(first_element(r.elements()), v);
        if (result == AnalysisResult::WellFormed &&
            depends_on_template_parameter(v.type))
            return not_supported_because(
                r, "expr.prim.req", "a simple requirement of dependent type");
    } else if (r.is(SyntaxKind::NestedRequirement)) {
        /* [expr.prim.req.nested]/1: "A nested-requirement can be used to
           specify additional constraints in terms of local parameters" */
        return constraint_satisfied(first_element(r.elements(1)), current_scope,
                                    lookup_horizon, satisfied);
    } else if (r.is(SyntaxKind::CompoundRequirement)) {
        /* [expr.prim.req.compound]/1: the expression's validity, then
           (1.2) noexcept, (1.3) the return-type-requirement's
           type-constraint for decltype((E)) */
        ExpressionMeaning v;
        result = expression(first_element(r.elements(1)), v);
        if (result == AnalysisResult::WellFormed) {
            if (depends_on_template_parameter(v.type))
                return not_supported_because(r, "expr.prim.req.compound",
                                             "a compound requirement whose "
                                             "expression has a dependent type");
            for (SyntaxElement part : r.elements(3)) {
                if (part.is(StandardKeyword::Noexcept)) {
                    bool throwing = false;
                    VTRY(t, potentially_throwing(r, v.node, throwing, true));
                    if (throwing)
                        satisfied = false;
                } else if (part.is(SyntaxKind::ReturnTypeRequirement) &&
                           satisfied) {
                    QualifiedType u;
                    if (!decltype_of(v, false, u))
                        return not_supported_because(
                            r, "expr.prim.req.compound",
                            "a return-type-requirement with no decltype of the "
                            "expression");
                    VTRY(t, type_constraint_satisfied(
                                first_element(part.elements(1)), u, satisfied));
                }
            }
        }
    } else {
        return not_supported_because(r, "expr.prim.req",
                                     "a requirement of an unknown kind");
    }
    if (result == AnalysisResult::IllFormed && undo_substitution(mark)) {
        satisfied = false;
        return AnalysisResult::WellFormed;
    }
    return result;
}

/*
 * [expr.prim.req]/6: "The substitution of template arguments into a
 * requires-expression may result in the formation of invalid types or
 * expressions in its requirements or the violation of the semantic
 * constraints of those requirements.  In such cases, the requires-expression
 * evaluates to false"; "If substitution (if any) and semantic constraint
 * checking succeed, the requires-expression evaluates to true."  The
 * requirement-parameter-list's parameters are local to the requirement-body
 * (/3, /5), the requirements checked in lexical order in unevaluated
 * operands.
 */
AnalysisResult SemanticAnalysis::requires_expression(RequiresExpression n,
                                                     ExpressionMeaning &m)
{
    if (n.size() < 2 || n.size() > 3 ||
        (!substituting &&
         names_dependent_entity(n.first_token(), n.end_token())))
        return not_supported_because(n, "expr.prim.req",
                                     "a requires-expression of unhandled form "
                                     "or naming dependent entities");
    SyntaxElement list;
    if (n.size() == 3) {
        list = first_element(n.elements(1));
        if (!list.is(SyntaxKind::RequirementParameterList))
            return not_supported_because(
                n, "expr.prim.req",
                "a requires-expression whose parameter list is not allowed");
    }
    /* { requirement-seq }: the requirements between the braces, or the
       requirement-seq's */
    auto requirements = last_element(n.elements());
    uint32_t first = 1;
    uint32_t count = requirements.size() - 2;
    SyntaxElement sequence = first_element(requirements.elements(1));
    if (count == 1 && sequence.is(SyntaxKind::RequirementSeq)) {
        requirements = sequence;
        first = 0;
        count = requirements.size();
    }
    ScopedValue in_requires(current_scope);
    bool satisfied = true;
    AnalysisResult result = AnalysisResult::WellFormed;
    substituting++;
    if (list) {
        /* [expr.prim.req]/5: the local parameters, their types
           substituted first */
        FunctionParameterGuard saved(*this);
        SubstitutionMark mark = mark_substitution();
        QualifiedType type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        result = function(list, type);
        if (result == AnalysisResult::WellFormed)
            open_parameter_scope();
        else if (result == AnalysisResult::IllFormed &&
                 undo_substitution(mark)) {
            satisfied = false;
            result = AnalysisResult::WellFormed;
        }
    }
    unevaluated++;
    uint32_t left = count;
    for (SyntaxElement requirement : requirements.elements(first)) {
        if (!left || result != AnalysisResult::WellFormed || !satisfied)
            break;
        left--;
        result = requirement_satisfied(requirement, satisfied);
    }
    unevaluated--;
    substituting--;
    if (result != AnalysisResult::WellFormed)
        return result;
    m = integer_constant(FundamentalType::Bool, satisfied, n.first_token());
    return AnalysisResult::WellFormed;
}

AnalysisResult SemanticAnalysis::concept_satisfied(
    SyntaxRef at, TemplateRef ct, const OwnedArray<TemplateArgument> &arguments,
    bool &satisfied)
{
    for (const Satisfaction &s : satisfactions) {
        if (s.concept_template != ct || s.count != arguments.size())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < s.count && same; i++)
            same = satisfaction_arguments[s.first + i] == arguments[i];
        if (same) {
            satisfied = s.satisfied;
            return AnalysisResult::WellFormed;
        }
    }
    /* [temp.constr.atomic]/3: "If, during the evaluation of an atomic
       constraint, its evaluation requires the evaluation of itself, the
       program is ill-formed" */
    for (const ClassMatching &m : concepts_in_progress) {
        if (m.class_template != ct || m.arguments.size() != arguments.size())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < m.arguments.size() && same; i++)
            same = m.arguments[i] == arguments[i];
        if (same)
            return ill_formed(at,
                              "satisfaction of the constraint depends on "
                              "itself",
                              "temp.constr.atomic");
    }
    ClassMatchingScope in_progress(concepts_in_progress, ct,
                                   {arguments.begin(), arguments.size()});
    const FunctionTemplate c = function_templates[ct];
    const sema::ScopeDeclaration scope =
        new_block_scope(declaring_scope(c.entity));
    for (uint32_t i = 0; i < c.parameter_count; i++)
        bind_template_argument(scope, template_parameters_of(c)[i].value(),
                               arguments[i]);
    AnalysisResult r =
        constraint_satisfied(first_element(c.definition.elements(3)), scope,
                             c.declaration.first_token(), satisfied);
    /* (what is not decided is not kept: asked again it names its reason) */
    if (r != AnalysisResult::WellFormed)
        return r;
    Satisfaction s;
    s.concept_template = ct;
    s.first = satisfaction_arguments.size();
    s.count = arguments.size();
    s.satisfied = satisfied;
    for (const TemplateArgument &a : arguments)
        satisfaction_arguments.append(a);
    satisfactions.append(s);
    return r;
}

/* the token after the element e's last */
static TokenIndex element_end(SyntaxElement e)
{
    if (e.is_token())
        return e.token() + 1;
    return e.end_token();
}

/* whether the concept-id n, as qualified or not, is all of the atomic
   constraint checked (constraint_satisfied) */
bool SemanticAnalysis::concept_id_is_atom(SyntaxRef n) const
{
    if (!atom_end || n.end_token() != atom_end || n.first_token() < atom_first)
        return false;
    for (TokenIndex t = atom_first; t < n.first_token(); t++)
        if (tokens[t].kind != TokenKind::Identifier &&
            !is_operator(tokens[t], PreprocessingOpOrPunc::ColonColon))
            return false;
    return true;
}

/* whether an identifier of e names (in the current scope) a parameter of
   a concept whose argument failed to substitute (invalid_parameters) */
bool SemanticAnalysis::mentions_invalid_parameter(SyntaxElement e)
{
    if (invalid_parameters.empty())
        return false;
    TokenIndex end = element_end(e);
    for (TokenIndex t = first_token(e); t < end; t++) {
        if (tokens[t].kind != TokenKind::Identifier)
            continue;
        Optional<sema::Declared> found =
            lookup_unqualified(tokens.identifier(t), LookupFilter::Any).entity;
        for (sema::Declared p : invalid_parameters)
            if (found == p)
                return true;
    }
    return false;
}

/*
 * [temp.constr.constr]: whether the constraint-expression e is satisfied
 * with the template parameters' names bound in scope (looked up as from
 * horizon, the declaration it belongs to).  What its analysis records
 * (expressions, name uses) is taken back: the constraint's tokens are the
 * template's, not this substitution's.
 */
AnalysisResult SemanticAnalysis::constraint_satisfied(SyntaxElement e,
                                                      sema::Scope scope,
                                                      TokenIndex horizon,
                                                      bool &satisfied)
{
    satisfied = false;
    /* (a token is an atomic constraint: true) */
    SyntaxRef at = current_declaration;
    if (!e.is_token()) {
        at = e;
        /* [temp.constr.op]/2: "A conjunction is a constraint taking two
           operands.  To determine if a conjunction is satisfied, the
           satisfaction of the first operand is checked.  If that is not
           satisfied, the conjunction is not satisfied.  Otherwise, the
           conjunction is satisfied if and only if the second operand is
           satisfied."  /3, a disjunction, the same with "satisfied" */
        bool conjunction = e.is(SyntaxKind::LogicalAndExpression,
                                SyntaxKind::ConstraintLogicalAndExpression);
        bool disjunction = e.is(SyntaxKind::LogicalOrExpression,
                                SyntaxKind::ConstraintLogicalOrExpression);
        DeclarationTail operands(SyntaxRef(e), 0);
        if ((conjunction || disjunction) && e.size() == 3) {
            AnalysisResult r =
                constraint_satisfied(operands.first, scope, horizon, satisfied);
            if (r != AnalysisResult::WellFormed || satisfied != conjunction)
                return r;
            return constraint_satisfied(operands.third, scope, horizon,
                                        satisfied);
        }
        /* [temp.constr.normal]/1.1: "The normal form of an expression (E)
           is the normal form of E." */
        if (e.is(SyntaxKind::PrimaryExpression) && e.size() == 3 &&
            operands.first.is(PreprocessingOpOrPunc::LeftParenthesis))
            return constraint_satisfied(operands.second, scope, horizon,
                                        satisfied);
        /* [temp.constr.fold] (C++26): a disjunction fold is satisfied by
           the first element that is, a substitution failure in one its own
           (a conjunction's fails the whole expression as it is); a binary
           fold is its two sides in order */
        if (tokens.files.behavior.edition >= StandardEdition::Cplusplus26 &&
            e.is(SyntaxKind::FoldExpression) &&
            (e.size() == 5 || e.size() == 7)) {
            OwnedArray<SyntaxElement> parts;
            for (SyntaxElement x : e.elements())
                parts.append(x);
            /* [temp.variadic]/10: a fold's pattern contains a pack: with
               none, the fold is ill-formed, not one evaluation */
            bool has_pack = false;
            for (size_t i = 1; i + 1 < parts.size(); i += 2) {
                uint32_t ignored = 0;
                ScopedValue in_scope(current_scope, scope);
                if (!parts[i].is(PreprocessingOpOrPunc::Ellipsis) &&
                    expansion_count(first_token(parts[i]),
                                    element_end(parts[i]), ignored))
                    has_pack = true;
            }
            if (has_pack && parts[2].is(PreprocessingOpOrPunc::BarBar)) {
                for (size_t i = 1; i + 1 < parts.size() && !satisfied; i += 2) {
                    const SyntaxElement side = parts[i];
                    if (side.is(PreprocessingOpOrPunc::Ellipsis))
                        continue;
                    uint32_t count = 0;
                    bool pack = false;
                    {
                        ScopedValue in_scope(current_scope, scope);
                        pack = expansion_count(first_token(side),
                                               element_end(side), count);
                    }
                    if (!pack)
                        count = 1;
                    for (uint32_t k = 0; k < count && !satisfied; k++) {
                        ExpansionScope one(*this, pack, k);
                        AnalysisResult r = constraint_satisfied(
                            side, scope, horizon, satisfied);
                        if (r != AnalysisResult::WellFormed)
                            return r;
                    }
                }
                return AnalysisResult::WellFormed;
            }
        }
    }
    /* [temp.constr.atomic]/3: "To determine if an atomic constraint is
       satisfied, the parameter mapping and template arguments are first
       substituted into its expression.  If substitution results in an
       invalid type or expression, the constraint is not satisfied.
       Otherwise, the lvalue-to-rvalue conversion is performed if necessary,
       and E shall be a constant expression of type bool." */
    SubstitutionMark mark = mark_substitution();
    ExpressionMeaning value;
    /* (an atom is a constant expression wherever its satisfaction is asked:
       not an operand of the decltype around it, nor of the implicit member
       being judged, whose calls need no definition) */
    ScopedValue evaluated(unevaluated, 0u);
    ScopedValue evaluated_operator(unevaluated_operator, 0u);
    AnalysisResult r = AnalysisResult::WellFormed;
    ScopedValue<TokenIndex> first_of_atom(atom_first, first_token(e));
    ScopedValue<TokenIndex> end_of_atom(atom_end, element_end(e));
    {
        ScopedValue in_scope(current_scope, scope);
        ScopedValue at_horizon(lookup_horizon, horizon);
        substituting++;
        /* [temp.constr.atomic]/3: its parameter mapping names a parameter
           whose argument failed to substitute: not satisfied */
        if (mentions_invalid_parameter(e)) {
            substituting--;
            satisfied = false;
            return AnalysisResult::WellFormed;
        }
        r = expression(e, value);
        if (r == AnalysisResult::WellFormed)
            r = operand_value(at, value);
        substituting--;
    }
    if (r == AnalysisResult::IllFormed && undo_substitution(mark))
        return AnalysisResult::WellFormed;
    bool boolean = false;
    if (r == AnalysisResult::WellFormed) {
        const struct Type &t = type_table[value.type.unqualified()];
        boolean = t.kind == Type::Kind::Fundamental &&
                  t.fundamental == FundamentalType::Bool;
    }
    /* [temp.constr.atomic]/3: "E shall be a constant expression of type
       bool": what the operators did not fold (a call) is the evaluator's,
       asked while what the analysis recorded of E is still there */
    bool constant = false;
    if (boolean)
        r = constant_expression(at, value, constant);
    expressions.resize(mark.expressions);
    name_uses.resize(mark.uses);
    if (r != AnalysisResult::WellFormed)
        return r;
    if (!boolean)
        /* ill-formed ([temp.constr.atomic]/3), which [impl.clang] clang reports
           at the constraint, not where its satisfaction is checked */
        return not_supported_because(
            at, "temp.constr.atomic",
            "an atomic constraint whose type is not bool");
    if (!constant)
        return not_supported_because(
            at, "temp.constr.atomic",
            "an atomic constraint that is not a constant expression");
    satisfied = value.value != 0;
    return AnalysisResult::WellFormed;
}

/*
 * [temp.over.link]/7: whether two template-heads' requires-clauses are
 * equivalent; taken as the same tokens (/5's rule of equivalent
 * expressions, without renaming the template parameters)
 */
bool SemanticAnalysis::same_constraints(SyntaxRef a, SyntaxRef b)
{
    /* the type-constraints too, parameter by parameter ([temp.over.link]/6:
       equivalent template-heads) */
    OwnedArray<SyntaxRef> pa, pb;
    /* a template-head's parameters, and then those an abbreviated
       declaration invents ([dcl.fct]/18, /22) */
    auto all_parameters = [&](SyntaxRef n, OwnedArray<SyntaxRef> &p) {
        if (n.size() &&
            first_element(n.elements()).is(SyntaxKind::TemplateHead) &&
            !template_head_list(first_element(n.elements()), p))
            return false;
        abbreviated_parameters(n, p);
        return true;
    };
    if (all_parameters(a, pa) && all_parameters(b, pb)) {
        if (pa.size() != pb.size())
            return false;
        for (size_t i = 0; i < pa.size(); i++) {
            TemplateParameterParts u, v;
            if (!template_parameter_form(pa[i], u) ||
                !template_parameter_form(pb[i], v))
                continue;
            if (!u.constraint != !v.constraint ||
                (u.constraint && !same_tokens(u.constraint, v.constraint)))
                return false;
        }
    }
    SyntaxElement x = head_constraint(a), y = head_constraint(b);
    if (!x && !y)
        x = trailing_constraint(a), y = trailing_constraint(b);
    if (!x || !y)
        return !x && !y;
    if (x.is_token() || y.is_token())
        return x.is_token() && y.is_token() &&
               same_token_spelling(x.token(), y.token());
    return same_constraint_tokens(x, y, pa, pb);
}

bool SemanticAnalysis::head_has_constraint(SyntaxRef n) const
{
    if (head_constraint(n))
        return true;
    OwnedArray<SyntaxRef> parameters;
    if (!n.size() ||
        !first_element(n.elements()).is(SyntaxKind::TemplateHead) ||
        !template_head_list(first_element(n.elements()), parameters))
        return false;
    for (SyntaxRef p : parameters) {
        TemplateParameterParts x;
        if (template_parameter_form(p, x) && x.constraint)
            return true;
    }
    return false;
}

/* the position, among a template-head's parameters, of the one token t
   names, or their count */
size_t SemanticAnalysis::parameter_named_by(
    TokenIndex t, const OwnedArray<SyntaxRef> &parameters) const
{
    if (tokens[t].kind != TokenKind::Identifier)
        return parameters.size();
    for (size_t i = 0; i < parameters.size(); i++) {
        TemplateParameterParts x;
        if (template_parameter_form(parameters[i], x) && x.named &&
            tokens.identifier(x.id) == tokens.identifier(t))
            return i;
    }
    return parameters.size();
}

/*
 * [temp.over.link]/5, /6: expressions of two template-heads are equivalent
 * where they differ only in the names of parameters of the same position:
 * the same tokens, a parameter's name matching the name of the other
 * head's parameter at its position and nothing else
 */
bool SemanticAnalysis::same_constraint_tokens(SyntaxRef a, SyntaxRef b,
                                              const OwnedArray<SyntaxRef> &pa,
                                              const OwnedArray<SyntaxRef> &pb)
{
    if (a.end_token() - a.first_token() != b.end_token() - b.first_token())
        return false;
    for (uint32_t i = 0; i < a.end_token() - a.first_token(); i++) {
        TokenIndex s = a.first_token() + i, t = b.first_token() + i;
        size_t u = parameter_named_by(s, pa), v = parameter_named_by(t, pb);
        bool named_a = u != pa.size(), named_b = v != pb.size();
        if (named_a != named_b || (named_a && u != v))
            return false;
        if (!named_a && !same_token_spelling(s, t))
            return false;
    }
    return true;
}

/* whether template-head n has a requires-clause or a type-constraint */
bool SemanticAnalysis::template_head_constrained(SyntaxRef n)
{
    OwnedArray<SyntaxRef> parameters;
    if (head_constraint(n))
        return true;
    if (n.size() && first_element(n.elements()).is(SyntaxKind::TemplateHead) &&
        !template_head_list(first_element(n.elements()), parameters))
        return false;
    abbreviated_parameters(n, parameters);
    for (SyntaxRef p : parameters) {
        TemplateParameterParts x;
        if (template_parameter_form(p, x) && x.constraint)
            return true;
    }
    return false;
}

/* whether nodes a and b are the same tokens, spelled the same */
bool SemanticAnalysis::same_tokens(SyntaxRef a, SyntaxRef b)
{
    if (a.end_token() - a.first_token() != b.end_token() - b.first_token())
        return false;
    for (uint32_t i = 0; i < a.end_token() - a.first_token(); i++)
        if (!same_token_spelling(a.first_token() + i, b.first_token() + i))
            return false;
    return true;
}

bool SemanticAnalysis::same_token_spelling(TokenIndex a, TokenIndex b)
{
    OwnedBuffer x, y;
    tokens.spelling(a, x.get());
    tokens.spelling(b, y.get());
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

/* the function template whose entity (not held name) t is, plus one */
TemplateRef SemanticAnalysis::template_record(
    Optional<sema::TemplateName> t_template_name) const
{
    if (!t_template_name)
        return 0;
    templates_by_entity.update(
        function_templates, [](const FunctionTemplate &f) { return f.entity; });
    return TemplateRef::from_number(
        templates_by_entity.first(index_of(t_template_name)));
}

SyntaxElement SemanticAnalysis::template_constraint(sema::TemplateName t) const
{
    TemplateRef ft = template_record(t);
    if (!ft)
        return {};
    return head_constraint(function_templates[ft].declaration);
}

SyntaxElement
SemanticAnalysis::template_trailing_constraint(sema::TemplateName t) const
{
    TemplateRef ft = template_record(t);
    if (!ft)
        return {};
    return trailing_constraint(function_templates[ft].declaration);
}

bool SemanticAnalysis::constraint_parameter_is_own(sema::TemplateName t,
                                                   sema::Declared p) const
{
    TemplateRef ft = template_record(t);
    if (!ft)
        return false;
    const struct FunctionTemplate &f = function_templates[ft];
    for (Optional<sema::Declared> parameter : template_parameters_of(f))
        if (parameter == p)
            return true;
    return false;
}

/* the template parameter that the typedef-name token i spells there is
   declared as alone (using element_type = T;): clang mangles the
   parameter (0: another) */
Optional<sema::Declared> SemanticAnalysis::constraint_alias_parameter(
    sema::TemplateName t, TokenIndex i, Optional<sema::Class> members) const
{
    /* (a member of a class template's specialization: the alias is one of
       its members, using B = V;) */
    Optional<sema::Declared> e = {};
    if (members)
        e = members->scope().bound(tokens.identifier(i));
    if (!e)
        e = constraint_name(declaring_scope(t), i);
    if (!e || entity_table[e].kind != Entity::Kind::TypedefName ||
        !entity_table[e].first_declaration)
        return {};
    SyntaxRef declaration =
        entity_table.declaration(entity_table[e].first_declaration).node;
    bool equals = false;
    for (SyntaxElement aliased : declaration.elements()) {
        bool follows = equals;
        equals = aliased.is(PreprocessingOpOrPunc::Equal);
        if (!follows)
            continue;
        if (aliased.end_token() != aliased.first_token() + 1)
            return {};
        return constraint_parameter(t, aliased.first_token());
    }
    return {};
}

/* function template t's own type parameter at position (0: none) */
Optional<sema::Declared>
SemanticAnalysis::constraint_own_type_parameter(sema::TemplateName t,
                                                uint64_t position) const
{
    TemplateRef ft = template_record(t);
    if (!ft)
        return {};
    const struct FunctionTemplate &f = function_templates[ft];
    for (Optional<sema::Declared> parameter : template_parameters_of(f)) {
        Optional<sema::Declared> pe = parameter;
        if (type_table[entity_table[pe].type.unqualified()].kind ==
                Type::Kind::TemplateParameter &&
            entity_table[pe].value == position)
            return pe.value();
    }
    return {};
}

/* what an alias-declaration or typedef declaration gives a name to: the
   defining-type-id, or the decl-specifier-seq of a plain declarator-id's
   ([dcl.typedef]/1, /2); none for another declarator */
SyntaxElement SemanticAnalysis::aliased_type(SyntaxRef declaration) const
{
    SyntaxElement specifiers;
    bool equals = false;
    for (SyntaxElement part : declaration.elements()) {
        if (equals)
            return part;
        equals = part.is(PreprocessingOpOrPunc::Equal);
        if (equals)
            continue;
        if (part.is(SyntaxKind::DeclSpecifierSeq))
            specifiers = part;
        else if (specifiers && !part.is(PreprocessingOpOrPunc::Semicolon) &&
                 !part.is_identifier())
            return {};
    }
    return specifiers;
}

/* function template t's own non-type parameter at position (0: none) */
Optional<sema::Declared>
SemanticAnalysis::constraint_own_value_parameter(sema::TemplateName t,
                                                 uint64_t position) const
{
    TemplateRef ft = template_record(t);
    if (!ft)
        return {};
    const struct FunctionTemplate &f = function_templates[ft];
    for (Optional<sema::Declared> parameter : template_parameters_of(f)) {
        Optional<sema::Declared> pe = parameter;
        if (entity_table[pe].kind == Entity::Kind::None &&
            entity_table[pe].value == position)
            return pe.value();
    }
    return {};
}

SyntaxElement
SemanticAnalysis::constraint_member_alias_type_id(Optional<sema::Class> members,
                                                  TokenIndex i) const
{
    if (!members)
        return {};
    Optional<sema::Declared> e =
        find_declared(index_of(members), tokens.identifier(i));
    if (!e || entity_table[e].kind != Entity::Kind::TypedefName ||
        !entity_table[e].first_declaration)
        return {};
    return aliased_type(
        entity_table.declaration(entity_table[e].first_declaration).node);
}

/* whether an enclosing template's type parameter and t's own of the same
   position differ in being packs: then two types, each T_ */
/* whether template parameter entity p is a pack: its place among the
   template parameters is remembered (and checked), as a scan of them all at
   each call made the mangling quadratic in a large translation unit */
bool SemanticAnalysis::template_parameter_entity_is_pack(sema::Declared p) const
{
    uint32_t last = 0;
    for (uint32_t k = first_parameter_slot(p); k;
         k = parameter_slot_next[k - 1])
        if (index_of(template_parameter_entities[k - 1]) == p && k > last)
            last = k;
    return last && template_parameter_is_pack(last - 1);
}

bool SemanticAnalysis::outer_parameter_clashes(sema::TemplateName t,
                                               sema::Scope outer) const
{
    Optional<sema::Declared> own =
        constraint_own_type_parameter(t, entity_table[outer].value);
    if (!own)
        return false;
    return template_parameter_entity_is_pack(own.value()) !=
           template_parameter_entity_is_pack(declared_of(outer));
}

/* (the mangler holds the analysis const; this analysis leaves nothing
   behind: the records it adds are dropped) */
bool SemanticAnalysis::constraint_type(sema::TemplateName t,
                                       SyntaxElement written,
                                       QualifiedType &type,
                                       Optional<sema::Class> members) const
{
    return lazy().constraint_type_in(t, written, type, members);
}

/*
 * For constraint_type_in: the names written there that the specialization
 * has bound, given their types in the template's terms again, saved to be
 * restored: an enclosing template's type parameter a stand-in parameter,
 * and a member alias-declaration of the class the type its type-id names
 * with those (using init_type = typename Traits<P>::init_type;), which is
 * what is mangled ([impl.clang]).  members: the class whose own member's
 * requires-clause it is, t the class template, whose scope has none of its
 * members.
 */
void SemanticAnalysis::constraint_rebind(sema::TemplateName t,
                                         SyntaxElement written, unsigned depth,
                                         Optional<sema::Declared> &rebind_scope,
                                         Optional<sema::Class> members)
{
    for (TokenIndex k = written.first_token(); k < written.end_token(); k++) {
        /* (a name after :: is looked up in its qualifier's) */
        uint32_t name = tokens.identifier(k);
        if (!name ||
            (k != written.first_token() &&
             is_operator(tokens[k - 1], PreprocessingOpOrPunc::ColonColon)))
            continue;
        if (rebind_scope && entity_table.find(index_of(rebind_scope), name))
            continue;
        Optional<sema::Declared> pe = constraint_parameter(t, k);
        if (pe && (constraint_parameter_is_own(t, pe.value()) ||
                   type_table[entity_table[pe].type.unqualified()].kind !=
                       Type::Kind::TemplateParameter))
            continue;
        Optional<sema::Declared> bound =
            lookup_unqualified(name, LookupFilter::Any).entity;
        /* ([basic.lookup.unqual]/7: the class's own before a namespace's) */
        bool of_members = false;
        if (members && !pe) {
            const Optional<sema::Declared> member =
                find_declared(index_of(members), name);
            of_members = member && member != bound;
            if (of_members)
                bound = member;
        }
        if (!bound || entity_table[bound].kind != Entity::Kind::TypedefName)
            continue;
        QualifiedType type;
        if (pe) {
            OuterParameter stand;
            for (const OuterParameter &o : outer_parameters)
                if (o.parameter == index_of(pe))
                    stand = o;
            if (!stand.parameter) {
                stand.parameter = index_of(pe);
                stand.stand_in = new_typedef(0, global_scope());
                entity_table[stand.stand_in].value = entity_table[pe].value;
                stand.type = type_table.of_entity(Type::Kind::TemplateParameter,
                                                  index_of(stand.stand_in));
                outer_parameters.append(stand);
            }
            type = QualifiedType::make(stand.type, cv_none);
        } else {
            const Entity &x = entity_table[bound];
            if (depth > 8 || !x.first_declaration || x.enclosing.is_global() ||
                entity_table[x.enclosing].kind != Entity::Kind::ClassType ||
                !entity_table[x.enclosing].instantiation)
                continue;
            const SyntaxElement aliased = aliased_type(
                entity_table.declaration(x.first_declaration).node);
            if (!aliased)
                continue;
            Optional<sema::Declared> before_scope = rebind_scope;
            const EntityMark before_entities = entity_mark();
            constraint_rebind(t, aliased, depth + 1, rebind_scope, members);
            /* (one that names nothing of the class template's stays; a
               declarator's is not analysed here) */
            if (!of_members && rebind_scope == before_scope &&
                !entities_created_after(before_entities))
                continue;
            SyntaxElement specifiers = aliased;
            if (aliased.is(SyntaxKind::DefiningTypeId)) {
                if (aliased.size() != 1)
                    continue;
                specifiers = first_element(aliased.elements());
            }
            Specified spelled;
            if (decl_specifier_seq(specifiers, spelled, false) !=
                    AnalysisResult::WellFormed ||
                !spelled.has_type)
                continue;
            type = spelled.type;
        }
        if (!rebind_scope)
            rebind_scope = declared_or_none(open_scope({}, true));
        const sema::TypedefDeclaration shadow =
            new_typedef(name, scope_at(index_of(rebind_scope)));
        shadow.declare_type(type);
        entity_table.bind(index_of(rebind_scope), name, shadow);
    }
}

bool SemanticAnalysis::constraint_type_in(sema::TemplateName t,
                                          SyntaxElement written,
                                          QualifiedType &type,
                                          Optional<sema::Class> members)
{
    TemplateRef ft = template_record(t);
    if (!ft || !function_templates[ft].parameter_count)
        return false;
    const struct FunctionTemplate &f = function_templates[ft];
    sema::Scope scope = scope_at(
        entity_table[template_parameter_entities[f.first_parameter]].enclosing);
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    size_t unsupported_before = unsupported.size();
    ScopedValue in_scope(current_scope, scope);
    /* an enclosing template's parameter, bound in the specialization to
       its argument: shadowed in a temporary scope without mutating entities */
    Optional<sema::Declared> rebind_scope;
    constraint_rebind(t, written, 0, rebind_scope, members);
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        /* (A...: the expansion of the pattern's type) */
        bool expansion = ends_in_ellipsis(written);
        /* (a pointer or reference's pattern, Ts &..., has the ... as the
           next element of the template-argument-list) */
        if (written.is_node() && !expansion &&
            is_operator(tokens[written.end_token()],
                        PreprocessingOpOrPunc::Ellipsis))
            expansion = true;
        ExpansionScope expanding_pattern(*this, expansion, 0, true);
        if (written.is(SyntaxKind::SimpleTemplateId)) {
            /* (the qualifier of TT<args>::name) */
            TypeIndex named = 0;
            r = template_type(written, {}, false, named);
            if (r == AnalysisResult::WellFormed)
                type = QualifiedType::make(named, cv_none);
        } else if (written.is(SyntaxKind::TypeRequirement)) {
            /* (typename N::A<args>; a requirement's qualified template-id) */
            SyntaxElement qualifier, id;
            uint32_t at = 0;
            for (SyntaxElement part : written.elements()) {
                if (at == 1)
                    qualifier = part;
                if (at == 2)
                    id = part;
                at++;
            }
            NominatedScope nominated;
            r = AnalysisResult::Unsupported;
            if (qualifier.is(SyntaxKind::NestedNameSpecifier) &&
                id.is(SyntaxKind::SimpleTemplateId) &&
                nested_name_specifier(qualifier).into(nominated) ==
                    AnalysisResult::WellFormed) {
                TypeIndex named = 0;
                Qualifiers cv = cv_none;
                r = template_type(id, nominated.entity, true, named, cv);
                if (r == AnalysisResult::WellFormed)
                    type = QualifiedType::make(named, cv);
            }
        } else if (written.is(SyntaxKind::SimpleTypeSpecifier)) {
            /* (a functional cast's N::C<args> in a requirement) */
            r = qualified_type_name(written).into(type);
        } else if (written.is(SyntaxKind::DeclSpecifierSeq) ||
                   (written.is(SyntaxKind::DefiningTypeId) &&
                    written.size() == 1)) {
            /* (a member alias-declaration's type-id, using B = ...;, or a
               member typedef's specifiers) */
            Specified spelled;
            SyntaxElement specifiers = written;
            if (written.is(SyntaxKind::DefiningTypeId))
                specifiers = first_element(written.elements());
            r = decl_specifier_seq(specifiers, spelled, false);
            if (r == AnalysisResult::WellFormed && !spelled.has_type)
                r = AnalysisResult::Unsupported;
            if (r == AnalysisResult::WellFormed)
                type = spelled.type;
        } else {
            r = type_id(written).into(type);
        }
        if (expansion && r == AnalysisResult::WellFormed)
            type = QualifiedType::make(type_table.pack_expansion_of(type),
                                       cv_none);
    }
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    unsupported.resize(unsupported_before);
    return r == AnalysisResult::WellFormed;
}

uint32_t SemanticAnalysis::partial_pattern_count(sema::Class c) const
{
    if (!c.index() || !entity_table[c].instantiation)
        return 0;
    const auto &made = instantiations[entity_table[c].instantiation];
    if (!made.pattern)
        return 0;
    const FunctionTemplate &partial =
        function_templates[TemplateRef::from_number(made.pattern)];
    if (!partial.parameter_count)
        return 0;
    return partial.pattern_count;
}

bool SemanticAnalysis::partial_pattern_argument(sema::Class c, uint32_t i,
                                                QualifiedType &type,
                                                bool &is_value,
                                                uint64_t &value) const
{
    const auto &made = instantiations[entity_table[c].instantiation];
    const FunctionTemplate &partial =
        function_templates[TemplateRef::from_number(made.pattern)];
    const TemplateArgument &a = template_arguments[partial.first_pattern + i];
    type = a.type;
    value = a.value;
    is_value = a.kind == TemplateArgument::KindT::Value;
    return a.kind == TemplateArgument::KindT::Type ||
           (is_value && !a.template_entity);
}

bool SemanticAnalysis::constraint_partial_member_alias(
    Optional<sema::Declared> member_class_declared, TokenIndex i,
    QualifiedType &type) const
{
    uint32_t name = tokens.identifier(i);
    if (!member_class_declared || !name ||
        !entity_table[member_class_declared].instantiation)
        return false;
    const auto &made =
        instantiations[entity_table[member_class_declared].instantiation];
    Optional<sema::Declared> alias =
        find_declared(index_of(member_class_declared), name);
    if (!made.pattern || !alias ||
        entity_table[alias].kind != Entity::Kind::TypedefName ||
        !entity_table[alias].first_declaration)
        return false;
    const FunctionTemplate &partial =
        function_templates[TemplateRef::from_number(made.pattern)];
    if (!partial.parameter_count)
        return false;
    SyntaxRef declaration =
        entity_table.declaration(entity_table[alias].first_declaration).node;
    SyntaxElement aliased;
    bool equals = false;
    for (SyntaxElement part : declaration.elements()) {
        if (equals)
            aliased = part;
        equals = part.is(PreprocessingOpOrPunc::Equal);
    }
    if (!aliased || !aliased.is(SyntaxKind::DefiningTypeId) ||
        aliased.size() != 1)
        return false;
    /* const_cast: the analysis made here is undone below, so this const
       query leaves the object as it found it */
    SemanticAnalysis &self = *const_cast<SemanticAnalysis *>(this);
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    size_t unsupported_before = unsupported.size();
    ScopedValue in_partial(
        self.current_scope,
        self.declaring_scope(
            index_of(template_parameter_entities[partial.first_parameter])));
    Specified spelled;
    AnalysisResult r = self.decl_specifier_seq(
        first_element(aliased.elements()), spelled, false);
    self.expressions.resize(expressions_before);
    self.name_uses.resize(uses_before);
    self.unsupported.resize(unsupported_before);
    if (r != AnalysisResult::WellFormed || !spelled.has_type)
        return false;
    type = spelled.type;
    return true;
}

bool SemanticAnalysis::constraint_requirement_parameters(
    sema::TemplateName t, SyntaxElement list, QualifiedType &function_type,
    OwnedArray<RequirementParameter> &names) const
{
    return lazy().constraint_requirement_parameters_in(t, list, function_type,
                                                       names);
}

bool SemanticAnalysis::constraint_requirement_parameters_in(
    sema::TemplateName t, SyntaxElement list, QualifiedType &function_type,
    OwnedArray<RequirementParameter> &names)
{
    TemplateRef ft = template_record(t);
    if (!ft || !function_templates[ft].parameter_count)
        return false;
    const struct FunctionTemplate &f = function_templates[ft];
    sema::Scope scope = scope_at(
        entity_table[template_parameter_entities[f.first_parameter]].enclosing);
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    size_t unsupported_before = unsupported.size();
    ScopedValue in_scope(current_scope, scope);
    AnalysisResult r = AnalysisResult::WellFormed;
    {
        FunctionParameterGuard saved(*this);
        function_type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        r = function(list, function_type);
        for (const ParameterMeaning &p : function_parameters) {
            RequirementParameter q;
            if (p.id)
                q.name = tokens.identifier(p.id);
            q.cv = p.type.cv();
            names.append(q);
        }
    }
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    unsupported.resize(unsupported_before);
    return r == AnalysisResult::WellFormed;
}

Optional<sema::Declared>
SemanticAnalysis::constraint_parameter(sema::TemplateName t, TokenIndex i) const
{
    uint32_t name = tokens.identifier(i);
    if (!name)
        return {};
    TemplateRef ft = template_record(t);
    bool first = true;
    for (sema::Scope s = scope_at(t);;) {
        if (ft) {
            const struct FunctionTemplate &f = function_templates[ft];
            for (Optional<sema::Declared> parameter :
                 template_parameters_of(f)) {
                Optional<sema::Declared> pe = parameter;
                if (entity_table[pe].name == name)
                    return pe.value();
            }
        } else if (first) {
            return {};
        }
        first = false;
        /* the class template whose member t is (its specialization is
           the enclosing entity of the pattern) */
        for (s = entity_table[s].enclosing; !s.is_global();
             s = entity_table[s].enclosing)
            if (entity_table[s].kind == Entity::Kind::ClassType &&
                entity_table[s].instantiation)
                break;
        if (s.is_global())
            return {};
        ft = pattern_of_specialization(s);
    }
}

bool SemanticAnalysis::token_is_qualified(TokenIndex i) const
{
    return i && is_operator(tokens[TokenIndex(i - 1)],
                            PreprocessingOpOrPunc::ColonColon);
}

TemplateRef SemanticAnalysis::pattern_of_specialization(sema::Scope s) const
{
    /* (a partial specialization's members name its own parameters, not the
       primary template's) */
    const auto &of = instantiations[entity_table[s].instantiation];
    if (of.pattern)
        return TemplateRef::from_number(of.pattern);
    return template_record(template_name_or_none(index_of(of.template_entity)));
}

uint64_t SemanticAnalysis::enclosing_parameter_level(sema::TemplateName t,
                                                     sema::Declared p) const
{
    uint64_t level = 0;
    bool found = false;
    for (sema::Scope s = entity_table[scope_at(t)].enclosing; !s.is_global();
         s = entity_table[s].enclosing) {
        if (entity_table[s].kind != Entity::Kind::ClassType ||
            !entity_table[s].instantiation)
            continue;
        if (found) {
            level++;
            continue;
        }
        const TemplateRef ft = pattern_of_specialization(s);
        if (!ft)
            continue;
        for (Optional<sema::Declared> parameter :
             template_parameters_of(function_templates[ft]))
            found = found || parameter == p;
    }
    return level;
}

/* the function parameter of function template t's declarator whose name
   token i spells: its position plus one (0: none) */
uint32_t SemanticAnalysis::function_parameter_position(sema::TemplateName t,
                                                       TokenIndex i) const
{
    TemplateRef ft = template_record(t);
    uint32_t name = tokens.identifier(i);
    if (!ft || !name)
        return 0;
    const FunctionTemplate &rec = function_templates[ft];
    for (uint32_t k = 0; k < rec.written_param_count; k++)
        if (written_parameter_names[rec.first_written_param + k] == name)
            return k + 1;
    return 0;
}

/* what token i names, looked up from scope outward, the global namespace
   (0) last: the entity of the nearest scope that declares the name */
Optional<sema::Declared> SemanticAnalysis::constraint_name(sema::Scope scope,
                                                           TokenIndex i) const
{
    uint32_t name = tokens.identifier(i);
    if (!name)
        return {};
    for (sema::Scope s = scope;; s = s.parent()) {
        Optional<sema::Declared> e =
            declared_or_none(entity_table.find(s, name));
        if (e || s.is_global())
            return e;
    }
}

sema::Scope SemanticAnalysis::constraint_qualifier(sema::Scope scope,
                                                   uint32_t name) const
{
    for (sema::Scope s = scope;; s = s.parent()) {
        Optional<sema::Declared> e;
        if (s.is_global() ||
            entity_table[s].kind == Entity::Kind::NamespaceEntity)
            e = lookup_in_namespace(s, name, LookupFilter::Scopes).entity;
        else
            e = s.bound(name);
        if (e || s.is_global())
            return scope_at(index_of(e));
    }
}

Optional<sema::Declared>
SemanticAnalysis::constraint_concept(sema::Scope scope, TokenIndex i) const
{
    Optional<sema::Declared> e = constraint_name(scope, i);
    if (!e && !scope.is_global() &&
        entity_table[scope].kind == Entity::Kind::NamespaceEntity)
        e = constraint_member(scope, i);
    if (e && concept_of(e))
        return e;
    /* a member of a class around the constraint is no concept
       ([temp.concept]/3): one of the name declared after the constraint,
       which is looked up again where the template is used, does not hide the
       concept there ([basic.scope.pdecl]/1) */
    if (e && !scope.is_global() &&
        entity_table[scope].kind == Entity::Kind::ClassType)
        return constraint_concept(scope.parent(), i);
    return {};
}

/* what token i names as a member of namespace ns, held there by the
   namespace that declares it: ns or one of its inline namespaces */
Optional<sema::Declared> SemanticAnalysis::constraint_member(sema::Scope ns,
                                                             TokenIndex i) const
{
    uint32_t name = tokens.identifier(i);
    if (!name)
        return {};
    Optional<sema::Declared> e = declared_or_none(entity_table.find(ns, name));
    if (e)
        return e;
    LookupResult x = lookup_qualified(scope_at(ns), name, LookupFilter::Any);
    Optional<sema::Declared> found = x.entity;
    if (!found)
        found = x.unknown_entity;
    if (found)
        e = declared_or_none(
            entity_table.find(entity_table[found].enclosing, name));
    return e;
}

Optional<sema::Declared>
SemanticAnalysis::constraint_class_template(sema::Scope scope,
                                            TokenIndex i) const
{
    Optional<sema::Declared> e = constraint_name(scope, i);
    if (!e && !scope.is_global() &&
        entity_table[scope].kind == Entity::Kind::NamespaceEntity)
        e = constraint_member(scope, i);
    if (e && class_template_of(e))
        return e;
    /* an alias template of the class or of a namespace (libstdc++'s
       std::__is_array_convertible): an <unresolved-qualifier-level> the
       same way (sr 1AIT_E ...), the alias kept as written */
    if (e && alias_template_of(e))
        return e;
    return {};
}

Optional<sema::Class> SemanticAnalysis::constraint_class(sema::Scope scope,
                                                         TokenIndex i) const
{
    Optional<sema::Declared> e = constraint_name(scope, i);
    if (!e && !scope.is_global() &&
        entity_table[scope].kind == Entity::Kind::NamespaceEntity)
        e = constraint_member(scope, i);
    if (e && entity_table[e].kind == Entity::Kind::ClassType)
        return class_or_none(index_of(e));
    return {};
}

AnalysisResult SemanticAnalysis::template_constraints_satisfied(
    TemplateRef function_template, const OwnedArray<TemplateArgument> &values,
    bool &satisfied)
{
    satisfied = true;
    const struct FunctionTemplate ft = function_templates[function_template];
    bool is_trailing = false;
    SyntaxElement constraint = head_constraint(ft.declaration);
    /* (a trailing requires-clause only where the head has none: the
       definitions refuse both) */
    if (!constraint) {
        constraint = trailing_constraint(ft.declaration);
        is_trailing = static_cast<bool>(constraint);
    }
    /* a generic lambda's requires-clause after its parameters
       ([expr.prim.lambda]/1) is a trailing one */
    SyntaxElement lambda_declarator;
    if (constraint && ft.declaration.is(SyntaxKind::LambdaExpression)) {
        lambda_constraint(ft.declaration, is_trailing);
        for (SyntaxElement part : ft.declaration.elements(1))
            if (part.is(SyntaxKind::LambdaDeclarator))
                lambda_declarator = part;
        if (!lambda_declarator)
            is_trailing = false;
    }
    /* [temp.constr.decl]/3: the associated constraints are the
       conjunction of the type-constraints' immediately-declared
       constraints, in order, then the requires-clause's
       constraint-expression.  [temp.param]/4: a type-constraint Q
       designating a concept C, of a type-parameter T: C<T>; Q's own
       template-argument-list, C<T, A...>, with A... analysed with the
       template's arguments bound.  A template with neither has none to
       bind its arguments for (most have none) */
    bool constrained = static_cast<bool>(constraint);
    for (uint32_t i = 0; i < ft.parameter_count && !constrained; i++) {
        TemplateParameterParts x;
        constrained =
            template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], x) &&
            x.constraint;
    }
    if (!constrained)
        return AnalysisResult::WellFormed;
    /* [temp.class.spec.match]: a partial specialization is matched while
       the class that asked for it is being defined: the type-constraints
       are looked up from the template's namespace, not from that class
       (std::indirectly_readable_traits<_Tp>'s __detail:: from a class
       template's member alias) */
    ScopedValue<Optional<sema::Class>> outside_class(defining_class, {});
    ScopedValue own_access(unrelated_access_context, false);
    sema::Scope scope =
        argument_scope(ft.first_parameter, ft.parameter_count, values.data(),
                       declared_or_none(template_lexical_outer(ft)));
    /* [over.match.class.deduct]/1.1: the constraints of a guide made from a
       constructor template are written in the class, where its name is the
       injected-class-name ([temp.local]/1), of a specialization that has to
       satisfy the class template's own first */
    uint32_t own_parameters = ft.parameter_count;
    if (ft.implicit_guide)
        own_parameters = function_templates[ft.guide_of].parameter_count;
    bool names_class = false;
    for (uint32_t i = own_parameters; i < ft.parameter_count; i++) {
        TemplateParameterParts x;
        if (!template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], x) ||
            !x.constraint)
            continue;
        const SyntaxRef q = x.constraint;
        for (TokenIndex t = q.first_token(); t < q.end_token(); t++)
            names_class = names_class ||
                          tokens.identifier(t) == entity_table[ft.entity].name;
    }
    if (names_class) {
        OwnedArray<TemplateArgument> class_values;
        for (uint32_t i = 0; i < own_parameters; i++)
            class_values.append(values[i]);
        VTRY(checked, template_constraints_satisfied(ft.guide_of, class_values,
                                                     satisfied));
        if (!satisfied)
            return AnalysisResult::WellFormed;
        Optional<sema::Declared> guided;
        VTRY(named,
             instantiate_class(ft.declaration, ft.guide_of, class_values.data(),
                               own_parameters, guided));
        if (guided)
            entity_table.bind(scope, entity_table[ft.entity].name,
                              guided.value());
    }
    for (uint32_t i = 0; i < ft.parameter_count && satisfied; i++) {
        SyntaxRef p = template_parameter_nodes[ft.first_parameter + i];
        TemplateParameterParts x;
        if (!template_parameter_form(p, x) || !x.constraint)
            continue;
        auto q = x.constraint;
        uint32_t parts = q.size();
        uint32_t name_at = 0;
        sema::Scope lookup_scope = template_lexical_outer(ft);
        bool qualified = false;
        DeclarationTail written(SyntaxRef(q), 0);
        SyntaxElement concept_name = written.first;
        /* [temp.res]/10: the type-constraint's names are looked up from the
           template's declaration, not from the use that asked (ranges'
           __detail::__different_from, asked by <concepts>' is_constructible_v
           before that namespace's later reopenings) */
        ScopedValue<TokenIndex> declared_horizon(lookup_horizon,
                                                 horizon_of(ft.declaration));
        if (parts >= 2 && written.first.is(SyntaxKind::NestedNameSpecifier)) {
            NominatedScope ns;
            AnalysisResult nr = with_value(current_scope, lookup_scope, [&] {
                return nested_name_specifier(written.first).into(ns);
            });
            if (nr != AnalysisResult::WellFormed)
                return nr;
            if (!is_namespace(declared_or_none(ns.entity)))
                return not_supported_because(
                    x.constraint, "temp.param",
                    "a constrained parameter's type-constraint qualified by a "
                    "non-namespace");
            lookup_scope = ns.entity;
            name_at = 1;
            concept_name = written.second;
            qualified = true;
        }
        uint32_t rest = parts - name_at;
        if ((rest != 1 && rest < 3) || !concept_name.is_token())
            return not_supported_because(
                x.constraint, "temp.param",
                "a constrained parameter's type-constraint of an unhandled "
                "form");
        Optional<sema::Declared> named = {};
        if (qualified) {
            LookupResult found = lookup_qualified(
                lookup_scope, tokens.identifier(concept_name.token()),
                LookupFilter::Any);
            if (found.entity)
                named = found.entity;
            else if (found.unknown_entity)
                named = found.unknown_entity;
        } else {
            named = constraint_concept(lookup_scope, concept_name.token());
        }
        TemplateRef ct = 0;
        if (named)
            ct = concept_of(named);
        bool trailing_empty_pack =
            ct && rest == 1 && function_templates[ct].parameter_count == 2 &&
            template_parameter_is_pack(function_templates[ct].first_parameter +
                                       1);
        /* [temp.param]/4: C<T> where C's other parameters have default
           template-arguments (three_way_comparable<T, partially_ordered>) */
        bool defaulted_tail =
            ct && rest == 1 && function_templates[ct].parameter_count > 1;
        for (uint32_t d = 1;
             defaulted_tail && d < function_templates[ct].parameter_count;
             d++) {
            TemplateParameterParts parts_of;
            defaulted_tail =
                template_parameter_form(
                    template_parameter_nodes
                        [function_templates[ct].first_parameter + d],
                    parts_of) &&
                parts_of.has_default;
        }
        if (!ct ||
            (rest == 1 && function_templates[ct].parameter_count != 1 &&
             !trailing_empty_pack && !defaulted_tail) ||
            template_parameter_is_pack(function_templates[ct].first_parameter))
            return not_supported_because(x.constraint, "temp.param",
                                         "a constrained parameter whose "
                                         "concept is unknown or unsuitable");
        /* [temp.param]/4: "if T is a template parameter pack, ... the
           immediately-declared constraint is a fold-expression
           (C<T> && ...)": each element of the pack must satisfy it, an
           empty pack does (the fold over && of nothing is true) */
        OwnedArray<TemplateArgument> elements;
        if (x.pack && values[i].kind == TemplateArgument::KindT::Pack) {
            if (values[i].count == UINT32_MAX)
                return not_supported_because(
                    x.constraint, "temp.param",
                    "a constrained parameter pack of unknown length");
            for (uint32_t k = 0; k < values[i].count; k++)
                elements.append(pack_arguments[values[i].value + k]);
        } else {
            elements.append(values[i]);
        }
        for (size_t k = 0; k < elements.size() && satisfied; k++) {
            OwnedArray<TemplateArgument> arguments;
            arguments.append(elements[k]);
            if (trailing_empty_pack)
                arguments.append(make_pack({}));
            AnalysisResult r = AnalysisResult::WellFormed;
            if (rest != 1 || defaulted_tail)
                r = template_id_arguments_in(x.constraint, ct, scope,
                                             arguments);
            if (r != AnalysisResult::WellFormed)
                return r;
            VTRY_SET(r,
                     concept_satisfied(x.constraint, ct, arguments, satisfied));
        }
    }
    if (!constraint || !satisfied)
        return AnalysisResult::WellFormed;
    /* [temp.constr.constr]: a constraint whose satisfaction asks for its own
       (a constructor template constrained by __is_constructible of its
       class) */
    OwnedArray<uint64_t> words;
    words.append(function_template.number());
    for (const TemplateArgument &a : values) {
        words.append(static_cast<uint64_t>(a.kind) |
                     static_cast<uint64_t>(a.type.cv().raw()) << 8);
        words.append(a.type.unqualified().index());
        words.append(a.value);
        words.append(index_of(a.template_entity).index());
        words.append(a.count);
    }
    uint32_t key = common::hash_bytes(object_bytes(words.data()),
                                      words.size() * sizeof(uint64_t));
    for (uint32_t k : constraints_in_progress)
        if (k == key)
            return not_supported_because(
                constraint, "temp.constr",
                "a constraint whose satisfaction depends on itself");
    constraints_in_progress.append(key);
    sema::Scope constraint_scope = scope;
    if (is_trailing && lambda_declarator) {
        /* [basic.scope.param]/1: the lambda-declarator's parameters are in
           scope in its requires-clause */
        FunctionParameterGuard saved(*this);
        ScopedValue<sema::Scope> saved_scope(current_scope, scope);
        substituting++;
        SubstitutionMark mark = mark_substitution();
        QualifiedType type = QualifiedType::make(
            type_table.fundamental(FundamentalType::Void), cv_none);
        AnalysisResult pr = function(lambda_declarator, type);
        substituting--;
        if (pr == AnalysisResult::WellFormed) {
            open_parameter_scope();
            constraint_scope = current_scope;
        } else if (pr == AnalysisResult::IllFormed && undo_substitution(mark)) {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            satisfied = false;
            return AnalysisResult::WellFormed;
        } else {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            return pr;
        }
    } else if (is_trailing && ft.declarator) {
        /* [basic.scope.param]/1: function parameters are in scope in a
           trailing requires-clause */
        FunctionParameterGuard saved(*this);
        ScopedValue<sema::Scope> saved_scope(current_scope, scope);
        ScopedValue<TokenIndex> saved_horizon(lookup_horizon,
                                              horizon_of(ft.declaration));
        sema::Scope owner = entity_table[ft.entity].enclosing;
        Optional<sema::Class> member_of = owner.as_class();
        uint32_t lead = leading_gnu_attributes(ft.declarator);
        Specified s;
        DeclaratorMeaning m;
        QualifiedType type;
        substituting++;
        SubstitutionMark mark = mark_substitution();
        AnalysisResult pr = function_template_declarator(
            ft.declarator, lead, member_of, scope, s, m, type);
        substituting--;
        if (pr == AnalysisResult::WellFormed) {
            open_parameter_scope();
            constraint_scope = current_scope;
        } else if (pr == AnalysisResult::IllFormed && undo_substitution(mark)) {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            satisfied = false;
            return AnalysisResult::WellFormed;
        } else {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            return pr;
        }
    }
    /* [expr.prim.this]/2: this in a member's trailing requires-clause */
    ScopedValue<QualifiedType> self(declarator_this, declarator_this);
    ScopedValue<Optional<sema::Class>> around(function_state.this_class,
                                              function_state.this_class);
    ScopedValue<Optional<sema::Declared>> not_the_callers(
        function_state.this_entity, function_state.this_entity);
    const Entity member = entity_table[ft.entity];
    /* (a generic lambda's clause sees the this around the lambda, not its
       closure's) */
    if (is_trailing && member.nonstatic_member &&
        !entity_table[member.enclosing].details().lambda) {
        function_state.this_entity = {};
        const sema::Class owner = member.enclosing.to_class();
        function_state.this_class = owner;
        Qualifiers cv = type_table[member.type.unqualified()].function_cv |
                        member.member_cv;
        declarator_this =
            QualifiedType::make(type_table.pointer_to(QualifiedType::make(
                                    entity_table[owner].type.unqualified(),
                                    cv & (cv_const | cv_volatile))),
                                cv_none);
    }
    AnalysisResult r = constraint_satisfied(
        constraint, constraint_scope, ft.declaration.first_token(), satisfied);
    constraints_in_progress.resize(constraints_in_progress.size() - 1);
    return r;
}

/*
 * [temp.names]/7: "When the template-name of a simple-template-id names a
 * constrained non-function template or a constrained template
 * template-parameter ... and all template-arguments in the simple-template-id
 * are non-dependent, the associated constraints of the constrained template
 * shall be satisfied"; in deduction's substitution an invalid type fails it
 * ([temp.deduct]/8).  Checked: a parameter type that is TT<U> or a reference
 * to one, U one of the first `specified` template-parameters (explicitly
 * specified), against a type-constraint of TT's own parameter.  Deduced U,
 * TT<...> nested in another type and a non-dependent argument written in the
 * declaration are not checked.
 */
AnalysisResult SemanticAnalysis::template_template_constraints_satisfied(
    TemplateRef function_template, const OwnedArray<TemplateArgument> &values,
    uint32_t specified, bool &satisfied)
{
    satisfied = true;
    const struct FunctionTemplate ft = function_templates[function_template];
    const sema::ScopeDeclaration scope =
        new_block_scope(declaring_scope(ft.entity));
    for (uint32_t i = 0; i < ft.parameter_count; i++)
        bind_template_argument(scope, template_parameters_of(ft)[i].value(),
                               values[i]);
    const struct Type function =
        type_table[entity_table[ft.entity].type.unqualified()];
    if (function.kind != Type::Kind::Function)
        return AnalysisResult::WellFormed;
    for (uint32_t i = 0; i < function.parameter_count && satisfied; i++) {
        QualifiedType p = signature(ft.entity).parameters()[i];
        Type::Kind kind = type_table[p.unqualified()].kind;
        if (kind == Type::Kind::LvalueReference ||
            kind == Type::Kind::RvalueReference)
            p = type_table[p.unqualified()].operand;
        const struct Type &r = type_table[p.unqualified()];
        if (r.kind != Type::Kind::Dependent ||
            !entity_table[r.entity].instantiation)
            continue;
        Optional<sema::Declared> tt = specialized_template(r.entity);
        if (!template_template_parameter(tt.value()))
            continue;
        const struct FunctionTemplate head =
            function_templates[entity_table[tt].template_record];
        uint32_t count = specialization_argument_count(declared_of(r.entity));
        for (uint32_t j = 0; j < head.parameter_count && j < count && satisfied;
             j++) {
            uint32_t at = head.first_parameter + j;
            TemplateParameterParts form;
            if (!template_parameter_form(template_parameter_nodes[at], form) ||
                !form.constraint || form.pack)
                continue;
            const TemplateArgument &written =
                specialization_template_argument(declared_of(r.entity), j);
            if (written.kind != TemplateArgument::KindT::Type)
                continue;
            const struct Type &w = type_table[written.type.unqualified()];
            if (w.kind != Type::Kind::TemplateParameter)
                continue;
            uint64_t k = entity_table[w.entity].value;
            if (k >= specified ||
                index_of(template_parameter_entities[ft.first_parameter + k]) !=
                    w.entity)
                continue;
            const TemplateArgument &a = values[static_cast<uint32_t>(k)];
            if (a.kind != TemplateArgument::KindT::Type ||
                depends_on_template_parameter(a.type))
                continue;
            ScopedValue<sema::Scope> saved_scope(current_scope, scope);
            VTRY(checked,
                 type_constraint_satisfied(form.constraint, a.type, satisfied));
        }
    }
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
