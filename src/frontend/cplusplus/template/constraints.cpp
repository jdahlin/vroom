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
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/c-headers.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [temp.concept]/1, /2: template<template-parameter-list> concept C =
 * constraint-expression;.  /3: "A concept-definition shall inhabit a
 * namespace scope"; /4: "A concept shall not have associated
 * constraints" (no requires-clause, which the parser does not give).
 * Recorded as a template whose definition is the constraint-expression,
 * analysed for each concept-id's arguments (concept_id).
 */
analysis_result
semantic_analysis::concept_definition(SyntaxRef n, ConceptDefinition definition)
{
    entity_index outer = current_scope;
    owned_array<SyntaxRef> parameters;
    VTRY(r, template_head_parameters(n, parameters, true));
    if (definition.size() != 5 || !definition[1].is_token())
        return not_supported_because(
            n, "temp.concept", "a concept definition of an unhandled form");
    uint32_t name = tokens.identifier(definition[1].token());
    if (entity_table.find(outer, name))
        return not_supported_because(
            n, "temp.concept",
            "a concept whose name is already declared in the scope");
    uint32_t index = 0, first = 0;
    entity_index scope = 0;
    VTRY_SET(r, template_parameter_scope(n, parameters, outer, name, index,
                                         scope, first));
    function_template record = new_template(
        name, outer, n, index, first, static_cast<uint32_t>(parameters.size()));
    entity_table[record.entity].defined = true;
    record.definition = definition;
    record.is_concept = true;
    hold_template_name(record, name, outer);
    return analysis_result::well_formed;
}

template_ref semantic_analysis::concept_of(entity_index e) const
{
    return template_of_form(e, &function_template::is_concept);
}

/*
 * [temp.names]/8: "A concept-id is a simple-template-id where the
 * template-name is a concept-name.  A concept-id is a prvalue of type
 * bool, and does not name a template specialization.  A concept-id
 * evaluates to true if the concept's normalized constraint-expression is
 * satisfied ([temp.constr.constr]) by the specified template arguments
 * and false otherwise."  Of dependent arguments: not analysed.
 */
analysis_result semantic_analysis::concept_id(SyntaxRef n, template_ref ct,
                                              expression_meaning &m)
{
    owned_array<template_argument> arguments;
    /* [temp.constr.normal]/1.4: a concept-id's arguments are substituted
       into the normal form's atomic constraints, each only where it is
       checked, and [temp.constr.atomic]/3: a substitution that fails makes
       that atomic constraint not satisfied.  An argument that fails is
       taken back and its parameter marked: the atomic constraints of the
       concept that name it are not satisfied, the others are checked */
    owned_array<bool> failed;
    if (substituting && concept_id_is_atom(n))
        failed_arguments = &failed;
    analysis_result r = template_id_arguments(n, ct, arguments);
    failed_arguments = nullptr;
    if (r != analysis_result::well_formed)
        return r;
    bool any = false;
    for (bool f : failed)
        any = any || f;
    if (any) {
        const function_template c = function_templates[ct];
        entity_index scope = entity_table.make(
            entity_kind::block_scope, 0, entity_table[c.entity].enclosing);
        size_t mark = invalid_parameters.size();
        for (uint32_t i = 0; i < c.parameter_count; i++) {
            entity_index p = template_parameter_entities[c.first_parameter + i];
            bind_template_argument(scope, p, arguments[i]);
            if (i < failed.size() && failed[i]) {
                entity_index bound =
                    entity_table.find(scope, entity_table[p].name);
                if (!bound)
                    return not_supported_because(
                        n, "temp.constr.atomic",
                        "an argument that failed to substitute, whose "
                        "parameter cannot be marked");
                invalid_parameters.append(bound);
            }
        }
        bool satisfied = false;
        r = constraint_satisfied(c.definition[3], scope,
                                 c.declaration.first_token(), satisfied);
        invalid_parameters.resize(mark);
        if (r != analysis_result::well_formed)
            return r;
        m = integer_constant(fundamental_type::bool_, satisfied,
                             n.first_token());
        return analysis_result::well_formed;
    }
    if (dependent_arguments(arguments))
        return not_supported_because(n, "temp.constr",
                                     "a concept-id with dependent arguments");
    bool satisfied = false;
    VTRY_SET(r, concept_satisfied(n, ct, arguments, satisfied));
    m = integer_constant(fundamental_type::bool_, satisfied, n.first_token());
    return analysis_result::well_formed;
}

/*
 * [expr.prim.req.compound]/1.3 and [temp.param]/4: whether the
 * immediately-declared constraint of the type-constraint q, C<U, A...>,
 * is satisfied for the type u (the current scope has the template
 * arguments bound).  A substitution failure in A... is "not satisfied".
 */
analysis_result semantic_analysis::type_constraint_satisfied(SyntaxElement q,
                                                             qualified_type u,
                                                             bool &satisfied)
{
    satisfied = false;
    uint32_t parts = q.size();
    uint32_t name_at = 0;
    if (!q.is_token() && parts >= 2 &&
        q[0].is(syntax_kind::nested_name_specifier))
        name_at = 1;
    uint32_t rest = parts - name_at;
    if (q.is_token() || (rest != 1 && rest < 3) || !q[name_at].is_token())
        return not_supported_because(q, "temp.param",
                                     "a type-constraint of an unhandled form");
    entity_index named = 0;
    if (name_at) {
        nominated_scope ns;
        VTRY(nr, nested_name_specifier(q[0].index(), ns));
        if (!ns.entity)
            return not_supported_because(
                q, "temp.param", "a type-constraint with an unknown qualifier");
        lookup_result found =
            lookup_qualified(ns.entity, tokens.identifier(q[name_at].token()),
                             lookup_filter::any);
        if (!found.ambiguous) {
            if (found.entity)
                named = found.entity;
            else if (found.unknown && found.unknown_entity)
                named = found.unknown_entity;
        }
    } else {
        named = constraint_concept(current_scope, q[0].token());
    }
    template_ref ct = 0;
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
    owned_array<template_argument> arguments;
    template_argument first;
    first.kind = template_argument::kind_t::type;
    first.type = u;
    arguments.append(first);
    if (rest == 1 && function_templates[ct].parameter_count == 2) {
        arguments.append(make_pack({}));
    } else if (rest != 1) {
        substitution_mark mark = mark_substitution();
        analysis_result r = template_id_arguments(q, ct, arguments);
        if (r == analysis_result::ill_formed && undo_substitution(mark))
            return analysis_result::well_formed;
        if (r != analysis_result::well_formed)
            return r;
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
analysis_result semantic_analysis::requirement_satisfied(SyntaxElement r,
                                                         bool &satisfied)
{
    satisfied = true;
    substitution_mark mark = mark_substitution();
    analysis_result result = analysis_result::well_formed;
    if (r.is(syntax_kind::type_requirement)) {
        /* [expr.prim.req.type]/1: "A type-requirement asserts the validity
           of a type" */
        type_index type = 0;
        uint32_t cv = 0;
        result = typename_type(r, type, cv);
        if (result == analysis_result::well_formed &&
            depends_on_template_parameter(qualified_type::make(type, cv_none)))
            return not_supported_because(
                r, "expr.prim.req", "a type requirement that stays dependent");
    } else if (r.is(syntax_kind::simple_requirement)) {
        /* [expr.prim.req.simple]/1: "A simple-requirement asserts the
           validity of an expression", an unevaluated operand */
        expression_meaning v;
        result = expression(r[0], v);
        if (result == analysis_result::well_formed &&
            depends_on_template_parameter(v.type))
            return not_supported_because(
                r, "expr.prim.req", "a simple requirement of dependent type");
    } else if (r.is(syntax_kind::nested_requirement)) {
        /* [expr.prim.req.nested]/1: "A nested-requirement can be used to
           specify additional constraints in terms of local parameters" */
        return constraint_satisfied(r[1], current_scope, lookup_horizon,
                                    satisfied);
    } else if (r.is(syntax_kind::compound_requirement)) {
        /* [expr.prim.req.compound]/1: the expression's validity, then
           (1.2) noexcept, (1.3) the return-type-requirement's
           type-constraint for decltype((E)) */
        expression_meaning v;
        result = expression(r[1], v);
        if (result == analysis_result::well_formed) {
            if (depends_on_template_parameter(v.type))
                return not_supported_because(r, "expr.prim.req.compound",
                                             "a compound requirement whose "
                                             "expression has a dependent type");
            for (uint32_t i = 3; i < r.size(); i++) {
                if (r[i].is(standard_keyword::noexcept_)) {
                    bool throwing = false;
                    VTRY(t, potentially_throwing(r, v.node, throwing, true));
                    if (throwing)
                        satisfied = false;
                } else if (r[i].is(syntax_kind::return_type_requirement) &&
                           satisfied) {
                    qualified_type u;
                    if (!decltype_of(v, false, u))
                        return not_supported_because(
                            r, "expr.prim.req.compound",
                            "a return-type-requirement with no decltype of the "
                            "expression");
                    VTRY(t, type_constraint_satisfied(r[i][1], u, satisfied));
                }
            }
        }
    } else {
        return not_supported_because(r, "expr.prim.req",
                                     "a requirement of an unknown kind");
    }
    if (result == analysis_result::ill_formed && undo_substitution(mark)) {
        satisfied = false;
        return analysis_result::well_formed;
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
analysis_result semantic_analysis::requires_expression(RequiresExpression n,
                                                       expression_meaning &m)
{
    if (n.size() < 2 || n.size() > 3 ||
        (!substituting &&
         names_dependent_entity(n.first_token(), n.end_token())))
        return not_supported_because(n, "expr.prim.req",
                                     "a requires-expression of unhandled form "
                                     "or naming dependent entities");
    SyntaxElement list;
    if (n.size() == 3) {
        list = n[1];
        if (!list.is(syntax_kind::requirement_parameter_list))
            return not_supported_because(
                n, "expr.prim.req",
                "a requires-expression whose parameter list is not allowed");
    }
    /* { requirement-seq }: the requirements between the braces, or the
       requirement-seq's */
    auto requirements = n[n.size() - 1];
    uint32_t first = 1;
    uint32_t count = requirements.size() - 2;
    if (count == 1 && requirements[1].is(syntax_kind::requirement_seq)) {
        requirements = requirements[1];
        first = 0;
        count = requirements.size();
    }
    entity_index outer = current_scope;
    bool satisfied = true;
    analysis_result result = analysis_result::well_formed;
    substituting++;
    if (list) {
        /* [expr.prim.req]/5: the local parameters, their types
           substituted first */
        function_parameter_guard saved(*this);
        substitution_mark mark = mark_substitution();
        qualified_type type = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
        result = function(list, type);
        if (result == analysis_result::well_formed)
            open_parameter_scope();
        else if (result == analysis_result::ill_formed &&
                 undo_substitution(mark)) {
            satisfied = false;
            result = analysis_result::well_formed;
        }
    }
    unevaluated++;
    for (uint32_t i = first; result == analysis_result::well_formed &&
                             satisfied && i < first + count;
         i++)
        result = requirement_satisfied(requirements[i], satisfied);
    unevaluated--;
    substituting--;
    current_scope = outer;
    if (result != analysis_result::well_formed)
        return result;
    m = integer_constant(fundamental_type::bool_, satisfied, n.first_token());
    return analysis_result::well_formed;
}

analysis_result semantic_analysis::concept_satisfied(
    SyntaxRef at, template_ref ct,
    const owned_array<template_argument> &arguments, bool &satisfied)
{
    for (const satisfaction &s : satisfactions) {
        if (s.concept_template != ct || s.count != arguments.size())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < s.count && same; i++)
            same = satisfaction_arguments[s.first + i] == arguments[i];
        if (same) {
            satisfied = s.satisfied;
            return analysis_result::well_formed;
        }
    }
    /* [temp.constr.atomic]/3: "If, during the evaluation of an atomic
       constraint, its evaluation requires the evaluation of itself, the
       program is ill-formed" */
    for (const class_matching &m : concepts_in_progress) {
        if (m.class_template != ct || m.count != arguments.size())
            continue;
        bool same = true;
        for (uint32_t i = 0; i < m.count && same; i++)
            same = m.arguments[i] == arguments[i];
        if (same)
            return ill_formed(at,
                              "satisfaction of the constraint depends on "
                              "itself",
                              "temp.constr.atomic");
    }
    class_matching_scope in_progress(concepts_in_progress, ct,
                                     arguments.begin(),
                                     static_cast<uint32_t>(arguments.size()));
    const function_template c = function_templates[ct];
    entity_index scope = entity_table.make(entity_kind::block_scope, 0,
                                           entity_table[c.entity].enclosing);
    for (uint32_t i = 0; i < c.parameter_count; i++)
        bind_template_argument(
            scope, template_parameter_entities[c.first_parameter + i],
            arguments[i]);
    analysis_result r = constraint_satisfied(
        c.definition[3], scope, c.declaration.first_token(), satisfied);
    /* (what is not decided is not kept: asked again it names its reason) */
    if (r != analysis_result::well_formed)
        return r;
    satisfaction s;
    s.concept_template = ct;
    s.first = static_cast<uint32_t>(satisfaction_arguments.size());
    s.count = static_cast<uint32_t>(arguments.size());
    s.satisfied = satisfied;
    for (const template_argument &a : arguments)
        satisfaction_arguments.append(a);
    satisfactions.append(s);
    return r;
}

/* the token after the element e's last */
static token_index element_end(SyntaxElement e)
{
    if (e.is_token())
        return e.token() + 1;
    return e.end_token();
}

/* whether the concept-id n, as qualified or not, is all of the atomic
   constraint checked (constraint_satisfied) */
bool semantic_analysis::concept_id_is_atom(SyntaxRef n) const
{
    if (!atom_end || n.end_token() != atom_end || n.first_token() < atom_first)
        return false;
    for (token_index t = atom_first; t < n.first_token(); t++)
        if (tokens[t].kind != token_kind::identifier &&
            !is_operator(tokens[t], preprocessing_op_or_punc::COLON_COLON))
            return false;
    return true;
}

/* whether an identifier of e names (in the current scope) a parameter of
   a concept whose argument failed to substitute (invalid_parameters) */
bool semantic_analysis::mentions_invalid_parameter(SyntaxElement e)
{
    if (invalid_parameters.empty())
        return false;
    token_index end = element_end(e);
    for (token_index t = first_token(e); t < end; t++) {
        if (tokens[t].kind != token_kind::identifier)
            continue;
        entity_index found =
            lookup_unqualified(tokens.identifier(t), lookup_filter::any).entity;
        for (entity_index p : invalid_parameters)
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
analysis_result semantic_analysis::constraint_satisfied(SyntaxElement e,
                                                        entity_index scope,
                                                        token_index horizon,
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
        bool conjunction = e.is(syntax_kind::logical_and_expression,
                                syntax_kind::constraint_logical_and_expression);
        bool disjunction = e.is(syntax_kind::logical_or_expression,
                                syntax_kind::constraint_logical_or_expression);
        if ((conjunction || disjunction) && e.size() == 3) {
            analysis_result r =
                constraint_satisfied(e[0], scope, horizon, satisfied);
            if (r != analysis_result::well_formed || satisfied != conjunction)
                return r;
            return constraint_satisfied(e[2], scope, horizon, satisfied);
        }
        /* [temp.constr.normal]/1.1: "The normal form of an expression (E)
           is the normal form of E." */
        if (e.is(syntax_kind::primary_expression) && e.size() == 3 &&
            e[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
            return constraint_satisfied(e[1], scope, horizon, satisfied);
    }
    /* [temp.constr.atomic]/3: "To determine if an atomic constraint is
       satisfied, the parameter mapping and template arguments are first
       substituted into its expression.  If substitution results in an
       invalid type or expression, the constraint is not satisfied.
       Otherwise, the lvalue-to-rvalue conversion is performed if necessary,
       and E shall be a constant expression of type bool." */
    substitution_mark mark = mark_substitution();
    entity_index saved_scope = current_scope;
    token_index saved_horizon = lookup_horizon;
    current_scope = scope;
    lookup_horizon = horizon;
    substituting++;
    expression_meaning value;
    analysis_result r = analysis_result::well_formed;
    scoped_value<token_index> first_of_atom(atom_first, first_token(e));
    scoped_value<token_index> end_of_atom(atom_end, element_end(e));
    /* [temp.constr.atomic]/3: its parameter mapping names a parameter whose
       argument failed to substitute: not satisfied */
    if (mentions_invalid_parameter(e)) {
        substituting--;
        current_scope = saved_scope;
        lookup_horizon = saved_horizon;
        satisfied = false;
        return analysis_result::well_formed;
    }
    r = expression(e, value);
    if (r == analysis_result::well_formed)
        r = operand_value(at, value);
    substituting--;
    current_scope = saved_scope;
    lookup_horizon = saved_horizon;
    if (r == analysis_result::ill_formed && undo_substitution(mark))
        return analysis_result::well_formed;
    bool boolean = false;
    if (r == analysis_result::well_formed) {
        const struct type &t = type_table[value.type.unqualified()];
        boolean = t.kind == type_kind::fundamental &&
                  t.fundamental == fundamental_type::bool_;
    }
    /* [temp.constr.atomic]/3: "E shall be a constant expression of type
       bool": what the operators did not fold (a call) is the evaluator's,
       asked while what the analysis recorded of E is still there */
    bool constant = false;
    if (boolean)
        r = constant_expression(at, value, constant);
    expressions.resize(mark.expressions);
    name_uses.resize(mark.uses);
    if (r != analysis_result::well_formed)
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
    return analysis_result::well_formed;
}

/*
 * [temp.over.link]/7: whether two template-heads' requires-clauses are
 * equivalent; taken as the same tokens (/5's rule of equivalent
 * expressions, without renaming the template parameters)
 */
bool semantic_analysis::same_constraints(SyntaxRef a, SyntaxRef b)
{
    /* the type-constraints too, parameter by parameter ([temp.over.link]/6:
       equivalent template-heads) */
    owned_array<SyntaxRef> pa, pb;
    /* a template-head's parameters, and then those an abbreviated
       declaration invents ([dcl.fct]/18, /22) */
    auto all_parameters = [&](SyntaxRef n, owned_array<SyntaxRef> &p) {
        if (n.size() && n[0].is(syntax_kind::template_head) &&
            !template_head_list(n[0], p))
            return false;
        abbreviated_parameters(n, p);
        return true;
    };
    if (all_parameters(a, pa) && all_parameters(b, pb)) {
        if (pa.size() != pb.size())
            return false;
        for (size_t i = 0; i < pa.size(); i++) {
            template_parameter_parts u, v;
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

/* the position, among a template-head's parameters, of the one token t
   names, or their count */
size_t semantic_analysis::parameter_named_by(
    token_index t, const owned_array<SyntaxRef> &parameters) const
{
    if (tokens[t].kind != token_kind::identifier)
        return parameters.size();
    for (size_t i = 0; i < parameters.size(); i++) {
        template_parameter_parts x;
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
bool semantic_analysis::same_constraint_tokens(SyntaxRef a, SyntaxRef b,
                                               const owned_array<SyntaxRef> &pa,
                                               const owned_array<SyntaxRef> &pb)
{
    if (a.end_token() - a.first_token() != b.end_token() - b.first_token())
        return false;
    for (uint32_t i = 0; i < a.end_token() - a.first_token(); i++) {
        token_index s = a.first_token() + i, t = b.first_token() + i;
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
bool semantic_analysis::template_head_constrained(SyntaxRef n)
{
    owned_array<SyntaxRef> parameters;
    if (head_constraint(n))
        return true;
    if (n.size() && n[0].is(syntax_kind::template_head) &&
        !template_head_list(n[0], parameters))
        return false;
    abbreviated_parameters(n, parameters);
    for (SyntaxRef p : parameters) {
        template_parameter_parts x;
        if (template_parameter_form(p, x) && x.constraint)
            return true;
    }
    return false;
}

/* whether nodes a and b are the same tokens, spelled the same */
bool semantic_analysis::same_tokens(SyntaxRef a, SyntaxRef b)
{
    if (a.end_token() - a.first_token() != b.end_token() - b.first_token())
        return false;
    for (uint32_t i = 0; i < a.end_token() - a.first_token(); i++)
        if (!same_token_spelling(a.first_token() + i, b.first_token() + i))
            return false;
    return true;
}

bool semantic_analysis::same_token_spelling(token_index a, token_index b)
{
    owned_buffer x, y;
    tokens.spelling(a, x.get());
    tokens.spelling(b, y.get());
    return x.size() == y.size() && !memcmp(x.data(), y.data(), x.size());
}

/* the function template whose entity (not held name) t is, plus one */
template_ref semantic_analysis::template_record(entity_index t) const
{
    if (!t)
        return 0;
    templates_by_entity.update(
        function_templates,
        [](const function_template &f) { return f.entity; });
    return template_ref::from_number(templates_by_entity.first(t));
}

SyntaxElement semantic_analysis::template_constraint(entity_index t) const
{
    template_ref ft = template_record(t);
    if (!ft)
        return SyntaxElement();
    return head_constraint(function_templates[ft].declaration);
}

SyntaxElement
semantic_analysis::template_trailing_constraint(entity_index t) const
{
    template_ref ft = template_record(t);
    if (!ft)
        return SyntaxElement();
    return trailing_constraint(function_templates[ft].declaration);
}

bool semantic_analysis::constraint_parameter_is_own(entity_index t,
                                                    entity_index p) const
{
    template_ref ft = template_record(t);
    if (!ft)
        return false;
    const struct function_template &f = function_templates[ft];
    for (uint32_t k = 0; k < f.parameter_count; k++)
        if (template_parameter_entities[f.first_parameter + k] == p)
            return true;
    return false;
}

/* the typedef-name token i spells where t's constraint is written, when
   its declaration names only itself and entities of namespaces: clang
   mangles the type unsubstituted, which is then its type (0: not known) */
entity_index semantic_analysis::constraint_plain_typedef(entity_index t,
                                                         token_index i) const
{
    entity_index e = constraint_name(entity_table[t].enclosing, i);
    if (!e || entity_table[e].kind != entity_kind::typedef_name ||
        !entity_table[e].first_declaration)
        return 0;
    SyntaxRef declaration =
        entity_table.declaration(entity_table[e].first_declaration).node;
    for (token_index k = declaration.first_token(); k < declaration.end_token();
         k++) {
        if (!tokens.identifier(k))
            continue;
        if (constraint_parameter(t, k))
            return 0;
        entity_index named = constraint_name(entity_table[e].enclosing, k);
        if (!named || named == e)
            continue;
        entity_index scope = entity_table[named].enclosing;
        if (scope && entity_table[scope].kind != entity_kind::namespace_entity)
            return 0;
    }
    return e;
}

/* the template parameter that the typedef-name token i spells there is
   declared as alone (using element_type = T;): clang mangles the
   parameter (0: another) */
entity_index
semantic_analysis::constraint_alias_parameter(entity_index t, token_index i,
                                              entity_index members) const
{
    /* (a member of a class template's specialization: the alias is one of
       its members, using B = V;) */
    entity_index e{};
    if (members)
        e = entity_table.find(members, tokens.identifier(i));
    if (!e)
        e = constraint_name(entity_table[t].enclosing, i);
    if (!e || entity_table[e].kind != entity_kind::typedef_name ||
        !entity_table[e].first_declaration)
        return 0;
    SyntaxRef declaration =
        entity_table.declaration(entity_table[e].first_declaration).node;
    for (uint32_t k = 0; k + 1 < declaration.size(); k++) {
        if (!declaration[k].is(preprocessing_op_or_punc::EQUAL))
            continue;
        SyntaxElement aliased = declaration[k + 1];
        if (aliased.end_token() != aliased.first_token() + 1)
            return 0;
        return constraint_parameter(t, aliased.first_token());
    }
    return 0;
}

/* function template t's own type parameter at position (0: none) */
entity_index
semantic_analysis::constraint_own_type_parameter(entity_index t,
                                                 uint64_t position) const
{
    template_ref ft = template_record(t);
    if (!ft)
        return 0;
    const struct function_template &f = function_templates[ft];
    for (uint32_t k = 0; k < f.parameter_count; k++) {
        entity_index pe = template_parameter_entities[f.first_parameter + k];
        if (type_table[entity_table[pe].type.unqualified()].kind ==
                type_kind::template_parameter &&
            entity_table[pe].value == position)
            return pe;
    }
    return 0;
}

/* function template t's own non-type parameter at position (0: none) */
entity_index
semantic_analysis::constraint_own_value_parameter(entity_index t,
                                                  uint64_t position) const
{
    template_ref ft = template_record(t);
    if (!ft)
        return {};
    const struct function_template &f = function_templates[ft];
    for (uint32_t k = 0; k < f.parameter_count; k++) {
        entity_index pe = template_parameter_entities[f.first_parameter + k];
        if (entity_table[pe].kind == entity_kind::none &&
            entity_table[pe].value == position)
            return pe;
    }
    return {};
}

SyntaxElement
semantic_analysis::constraint_member_alias_type_id(entity_index members,
                                                   token_index i) const
{
    if (!members)
        return SyntaxElement();
    entity_index e = entity_table.find(members, tokens.identifier(i));
    if (!e || entity_table[e].kind != entity_kind::typedef_name ||
        !entity_table[e].first_declaration)
        return SyntaxElement();
    SyntaxRef declaration =
        entity_table.declaration(entity_table[e].first_declaration).node;
    for (uint32_t k = 0; k + 1 < declaration.size(); k++)
        if (declaration[k].is(preprocessing_op_or_punc::EQUAL))
            return declaration[k + 1];
    return SyntaxElement();
}

/* whether an enclosing template's type parameter and t's own of the same
   position differ in being packs: then two types, each T_ */
/* whether template parameter entity p is a pack: its place among the
   template parameters is remembered (and checked), as a scan of them all at
   each call made the mangling quadratic in a large translation unit */
bool semantic_analysis::template_parameter_entity_is_pack(entity_index p) const
{
    while (template_parameter_position.size() <= p.index())
        template_parameter_position.append(0);
    uint32_t at = template_parameter_position[p.index()];
    if (!at || template_parameter_entities[at - 1] != p) {
        at = static_cast<uint32_t>(template_parameter_entities.size());
        while (at && template_parameter_entities[at - 1] != p)
            at--;
        template_parameter_position[p.index()] = at;
    }
    return at && template_parameter_is_pack(at - 1);
}

bool semantic_analysis::outer_parameter_clashes(entity_index t,
                                                entity_index outer) const
{
    entity_index own =
        constraint_own_type_parameter(t, entity_table[outer].value);
    if (!own)
        return false;
    return template_parameter_entity_is_pack(own) !=
           template_parameter_entity_is_pack(outer);
}

/* (the mangler holds the analysis const; this analysis leaves nothing
   behind: the records it adds are dropped) */
bool semantic_analysis::constraint_type(entity_index t, SyntaxElement written,
                                        qualified_type &type) const
{
    return lazy().constraint_type_in(t, written, type);
}

/*
 * For constraint_type_in: the names written there that the specialization
 * has bound, given their types in the template's terms again, saved to be
 * restored: an enclosing template's type parameter a stand-in parameter,
 * and a member alias-declaration of the class the type its type-id names
 * with those (using init_type = typename Traits<P>::init_type;), which is
 * what is mangled ([impl.clang]).
 */
void semantic_analysis::constraint_rebind(entity_index t, SyntaxElement written,
                                          unsigned depth,
                                          owned_array<entity_index> &rebound,
                                          owned_array<entity> &saved)
{
    for (token_index k = written.first_token(); k < written.end_token(); k++) {
        /* (a name after :: is looked up in its qualifier's) */
        if (!tokens.identifier(k) ||
            (k != written.first_token() &&
             is_operator(tokens[k - 1], preprocessing_op_or_punc::COLON_COLON)))
            continue;
        entity_index pe = constraint_parameter(t, k);
        if (pe && (constraint_parameter_is_own(t, pe) ||
                   type_table[entity_table[pe].type.unqualified()].kind !=
                       type_kind::template_parameter))
            continue;
        entity_index bound =
            lookup_unqualified(tokens.identifier(k), lookup_filter::any).entity;
        if (!bound || entity_table[bound].kind != entity_kind::typedef_name)
            continue;
        bool done = false;
        for (entity_index already : rebound)
            done |= already == bound;
        if (done)
            continue;
        qualified_type type;
        if (pe) {
            outer_parameter stand;
            for (const outer_parameter &o : outer_parameters)
                if (o.parameter == pe)
                    stand = o;
            if (!stand.parameter) {
                stand.parameter = pe;
                stand.stand_in =
                    entity_table.make(entity_kind::typedef_name, 0, 0);
                entity_table[stand.stand_in].value = entity_table[pe].value;
                stand.type = type_table.of_entity(type_kind::template_parameter,
                                                  stand.stand_in);
                outer_parameters.append(stand);
            }
            type = qualified_type::make(stand.type, cv_none);
        } else {
            const entity &x = entity_table[bound];
            if (depth > 8 || !x.first_declaration || !x.enclosing ||
                entity_table[x.enclosing].kind != entity_kind::class_type ||
                !entity_table[x.enclosing].instantiation)
                continue;
            SyntaxRef declaration =
                entity_table.declaration(x.first_declaration).node;
            SyntaxElement aliased;
            for (uint32_t i = 0; i + 1 < declaration.size(); i++)
                if (declaration[i].is(preprocessing_op_or_punc::EQUAL))
                    aliased = declaration[i + 1];
            if (!aliased)
                continue;
            size_t before = rebound.size();
            constraint_rebind(t, aliased, depth + 1, rebound, saved);
            /* (one that names nothing of the class template's stays) */
            /* (one that names nothing of the class template's stays; a
               declarator's is not analysed here) */
            if (rebound.size() == before ||
                !aliased.is(syntax_kind::defining_type_id) ||
                aliased.size() != 1)
                continue;
            specified spelled;
            if (decl_specifier_seq(aliased[0], spelled, false) !=
                    analysis_result::well_formed ||
                !spelled.has_type)
                continue;
            type = spelled.type;
        }
        rebound.append(bound);
        saved.append(entity_table[bound]);
        entity_table[bound].type = type;
    }
}

bool semantic_analysis::constraint_type_in(entity_index t,
                                           SyntaxElement written,
                                           qualified_type &type)
{
    template_ref ft = template_record(t);
    if (!ft || !function_templates[ft].parameter_count)
        return false;
    const struct function_template &f = function_templates[ft];
    entity_index scope =
        entity_table[template_parameter_entities[f.first_parameter]].enclosing;
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    size_t unsupported_before = unsupported.size();
    entity_index saved_scope = current_scope;
    current_scope = scope;
    /* an enclosing template's parameter, bound in the specialization to
       its argument: back to a parameter, which is what is mangled */
    owned_array<entity_index> rebound;
    owned_array<entity> saved;
    constraint_rebind(t, written, 0, rebound, saved);
    analysis_result r = analysis_result::well_formed;
    {
        /* (A...: the expansion of the pattern's type) */
        bool expansion = ends_in_ellipsis(written);
        expansion_scope expanding_pattern(*this, expansion, 0, true);
        if (written.is(syntax_kind::simple_template_id)) {
            /* (the qualifier of TT<args>::name) */
            type_index named = 0;
            r = template_type(written, 0, false, named);
            if (r == analysis_result::well_formed)
                type = qualified_type::make(named, cv_none);
        } else if (written.is(syntax_kind::simple_type_specifier)) {
            /* (a functional cast's N::C<args> in a requirement) */
            type_index named = 0;
            uint32_t cv = 0;
            r = qualified_type_name(written, named, cv);
            if (r == analysis_result::well_formed)
                type = qualified_type::make(named, cv);
        } else if (written.is(syntax_kind::defining_type_id) &&
                   written.size() == 1) {
            /* (a member alias-declaration's type-id, using B = ...;) */
            specified spelled;
            r = decl_specifier_seq(written[0], spelled, false);
            if (r == analysis_result::well_formed && !spelled.has_type)
                r = analysis_result::unsupported;
            if (r == analysis_result::well_formed)
                type = spelled.type;
        } else {
            r = type_id(written, type);
        }
        if (expansion && r == analysis_result::well_formed)
            type = qualified_type::make(type_table.pack_expansion_of(type),
                                        cv_none);
    }
    for (size_t k = rebound.size(); k-- > 0;)
        entity_table[rebound[k]] = saved[k];
    current_scope = saved_scope;
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    unsupported.resize(unsupported_before);
    return r == analysis_result::well_formed;
}

uint32_t semantic_analysis::partial_pattern_count(entity_index c) const
{
    if (!c || !entity_table[c].instantiation)
        return 0;
    const auto &made = instantiations[entity_table[c].instantiation];
    if (!made.pattern)
        return 0;
    const function_template &partial =
        function_templates[template_ref::from_number(made.pattern)];
    if (!partial.parameter_count)
        return 0;
    return partial.pattern_count;
}

bool semantic_analysis::partial_pattern_argument(entity_index c, uint32_t i,
                                                 qualified_type &type,
                                                 bool &is_value,
                                                 uint64_t &value) const
{
    const auto &made = instantiations[entity_table[c].instantiation];
    const function_template &partial =
        function_templates[template_ref::from_number(made.pattern)];
    const template_argument &a = template_arguments[partial.first_pattern + i];
    type = a.type;
    value = a.value;
    is_value = a.kind == template_argument::kind_t::value;
    return a.kind == template_argument::kind_t::type ||
           (is_value && !a.template_entity);
}

bool semantic_analysis::constraint_partial_member_alias(
    entity_index member_class, token_index i, qualified_type &type) const
{
    uint32_t name = tokens.identifier(i);
    if (!member_class || !name || !entity_table[member_class].instantiation)
        return false;
    const auto &made = instantiations[entity_table[member_class].instantiation];
    entity_index alias = entity_table.find(member_class, name);
    if (!made.pattern || !alias ||
        entity_table[alias].kind != entity_kind::typedef_name ||
        !entity_table[alias].first_declaration)
        return false;
    const function_template &partial =
        function_templates[template_ref::from_number(made.pattern)];
    if (!partial.parameter_count)
        return false;
    SyntaxRef declaration =
        entity_table.declaration(entity_table[alias].first_declaration).node;
    SyntaxElement aliased;
    for (uint32_t k = 0; k + 1 < declaration.size(); k++)
        if (declaration[k].is(preprocessing_op_or_punc::EQUAL))
            aliased = declaration[k + 1];
    if (!aliased || !aliased.is(syntax_kind::defining_type_id) ||
        aliased.size() != 1)
        return false;
    /* const_cast: the analysis made here is undone below, so this const
       query leaves the object as it found it */
    semantic_analysis &self = *const_cast<semantic_analysis *>(this);
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    size_t unsupported_before = unsupported.size();
    entity_index saved_scope = current_scope;
    self.current_scope =
        entity_table[template_parameter_entities[partial.first_parameter]]
            .enclosing;
    specified spelled;
    analysis_result r = self.decl_specifier_seq(aliased[0], spelled, false);
    self.current_scope = saved_scope;
    self.expressions.resize(expressions_before);
    self.name_uses.resize(uses_before);
    self.unsupported.resize(unsupported_before);
    if (r != analysis_result::well_formed || !spelled.has_type)
        return false;
    type = spelled.type;
    return true;
}

bool semantic_analysis::constraint_requirement_parameters(
    entity_index t, SyntaxElement list, qualified_type &function_type,
    owned_array<requirement_parameter> &names) const
{
    return lazy().constraint_requirement_parameters_in(t, list, function_type,
                                                       names);
}

bool semantic_analysis::constraint_requirement_parameters_in(
    entity_index t, SyntaxElement list, qualified_type &function_type,
    owned_array<requirement_parameter> &names)
{
    template_ref ft = template_record(t);
    if (!ft || !function_templates[ft].parameter_count)
        return false;
    const struct function_template &f = function_templates[ft];
    entity_index scope =
        entity_table[template_parameter_entities[f.first_parameter]].enclosing;
    size_t expressions_before = expressions.size();
    size_t uses_before = name_uses.size();
    size_t unsupported_before = unsupported.size();
    entity_index saved_scope = current_scope;
    current_scope = scope;
    analysis_result r = analysis_result::well_formed;
    {
        function_parameter_guard saved(*this);
        function_type = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
        r = function(list, function_type);
        for (const parameter_meaning &p : function_parameters) {
            requirement_parameter q;
            if (p.id)
                q.name = tokens.identifier(p.id);
            q.cv = p.type.cv();
            names.append(q);
        }
    }
    current_scope = saved_scope;
    expressions.resize(expressions_before);
    name_uses.resize(uses_before);
    unsupported.resize(unsupported_before);
    return r == analysis_result::well_formed;
}

entity_index semantic_analysis::constraint_parameter(entity_index t,
                                                     token_index i) const
{
    uint32_t name = tokens.identifier(i);
    if (!name)
        return 0;
    template_ref ft = template_record(t);
    for (entity_index s = t;;) {
        if (ft) {
            const struct function_template &f = function_templates[ft];
            for (uint32_t k = 0; k < f.parameter_count; k++) {
                entity_index pe =
                    template_parameter_entities[f.first_parameter + k];
                if (entity_table[pe].name == name)
                    return pe;
            }
        } else if (s == t) {
            return 0;
        }
        /* the class template whose member t is (its specialization is
           the enclosing entity of the pattern) */
        for (s = entity_table[s].enclosing; s; s = entity_table[s].enclosing)
            if (entity_table[s].kind == entity_kind::class_type &&
                entity_table[s].instantiation)
                break;
        if (!s)
            return 0;
        /* (a partial specialization's members name its own parameters,
           not the primary template's) */
        uint32_t pattern =
            instantiations[entity_table[s].instantiation].pattern;
        if (pattern)
            ft = template_ref::from_number(pattern);
        else
            ft = template_record(specialized_template(s));
    }
}

/* the function parameter of function template t's declarator whose name
   token i spells: its position plus one (0: none); the parameters of the
   first parameters-and-qualifiers outside the trailing-return-type */
uint32_t semantic_analysis::function_parameter_position(entity_index t,
                                                        token_index i) const
{
    template_ref ft = template_record(t);
    uint32_t name = tokens.identifier(i);
    if (!ft || !name)
        return 0;
    SyntaxRef d = function_templates[ft].declarator;
    SyntaxRef lambda = function_templates[ft].declaration;
    owned_array<SyntaxElement> work;
    if (lambda && lambda.is(syntax_kind::lambda_expression)) {
        /* a generic lambda's are its lambda-declarator's */
        for (uint32_t k = 1; k + 1 < lambda.size(); k++)
            if (lambda[k].is(syntax_kind::lambda_declarator))
                work.append(lambda[k]);
    } else {
        work.append(d[leading_gnu_attributes(d) + 1]);
    }
    uint32_t position = 0;
    bool inside = false;
    /* (depth first, children in order: the parameters in theirs) */
    while (work.size()) {
        SyntaxElement c = work[work.size() - 1];
        work.resize(work.size() - 1);
        if (c.is_token() || c.is(syntax_kind::trailing_return_type))
            continue;
        if (c.is(syntax_kind::parameter_declaration)) {
            position++;
            for (auto child : c.elements(1)) {
                token_index id = declarator_id(child);
                if (id && tokens.identifier(id) == name)
                    return position;
            }
            continue;
        }
        bool clause = c.is(syntax_kind::parameters_and_qualifiers);
        if (clause && inside)
            continue;
        inside |= clause;
        for (uint32_t j = c.size(); j > 0; j--)
            work.append(c[j - 1]);
    }
    return 0;
}

/* what token i names, looked up from scope outward, the global namespace
   (0) last: the entity of the nearest scope that declares the name */
entity_index semantic_analysis::constraint_name(entity_index scope,
                                                token_index i) const
{
    uint32_t name = tokens.identifier(i);
    if (!name)
        return 0;
    for (entity_index s = scope;; s = entity_table[s].enclosing) {
        entity_index e = entity_table.find(s, name);
        if (e || !s)
            return e;
    }
}

entity_index semantic_analysis::constraint_qualifier(entity_index scope,
                                                     uint32_t name) const
{
    for (entity_index s = scope;; s = entity_table[s].enclosing) {
        entity_index e{};
        if (!s || entity_table[s].kind == entity_kind::namespace_entity)
            e = lookup_in_namespace(s, name, lookup_filter::scopes).entity;
        else
            e = entity_table.find(s, name);
        if (e || !s)
            return e;
    }
}

entity_index semantic_analysis::constraint_concept(entity_index scope,
                                                   token_index i) const
{
    entity_index e = constraint_name(scope, i);
    if (!e && scope &&
        entity_table[scope].kind == entity_kind::namespace_entity)
        e = constraint_member(scope, i);
    if (e && concept_of(e))
        return e;
    return 0;
}

entity_index semantic_analysis::constraint_template(entity_index scope,
                                                    token_index i) const
{
    entity_index e = constraint_name(scope, i);
    if (!e && scope &&
        entity_table[scope].kind == entity_kind::namespace_entity)
        e = constraint_member(scope, i);
    if (e && (concept_of(e) || variable_template_of(e)))
        return e;
    return 0;
}

/* a static data member template of class c named by token i (V8's
   GraphProcessor::SupportsSplice in a member's requires-clause): the class
   holds it as the unknown entity of the name */
entity_index semantic_analysis::constraint_member_template(entity_index c,
                                                           token_index i) const
{
    uint32_t name = tokens.identifier(i);
    if (!c || !name)
        return 0;
    lookup_result x = lookup_qualified(c, name, lookup_filter::any);
    if (x.unknown_entity && variable_template_of(x.unknown_entity))
        return x.unknown_entity;
    return 0;
}

/* what token i names as a member of namespace ns, held there by the
   namespace that declares it: ns or one of its inline namespaces */
entity_index semantic_analysis::constraint_member(entity_index ns,
                                                  token_index i) const
{
    uint32_t name = tokens.identifier(i);
    if (!name)
        return 0;
    entity_index e = entity_table.find(ns, name);
    if (e)
        return e;
    lookup_result x = lookup_qualified(ns, name, lookup_filter::any);
    entity_index found = x.entity;
    if (!found)
        found = x.unknown_entity;
    if (found)
        e = entity_table.find(entity_table[found].enclosing, name);
    return e;
}

entity_index
semantic_analysis::constraint_namespace_template(entity_index ns,
                                                 token_index i) const
{
    entity_index e = constraint_member(ns, i);
    if (e && (concept_of(e) || variable_template_of(e)))
        return e;
    return 0;
}

entity_index semantic_analysis::constraint_class_template(entity_index scope,
                                                          token_index i) const
{
    entity_index e = constraint_name(scope, i);
    if (!e && scope &&
        entity_table[scope].kind == entity_kind::namespace_entity)
        e = constraint_member(scope, i);
    if (e && class_template_of(e))
        return e;
    /* a member alias template of the class: an <unresolved-qualifier-level>
       the same way (sr 1AIT_E ...) */
    if (e && alias_template_of(e) &&
        entity_table[entity_table[e].enclosing].kind == entity_kind::class_type)
        return e;
    return 0;
}

entity_index semantic_analysis::constraint_class(entity_index scope,
                                                 token_index i) const
{
    entity_index e = constraint_name(scope, i);
    if (!e && scope &&
        entity_table[scope].kind == entity_kind::namespace_entity)
        e = constraint_member(scope, i);
    if (e && entity_table[e].kind == entity_kind::class_type)
        return e;
    return 0;
}

analysis_result semantic_analysis::template_constraints_satisfied(
    template_ref function_template,
    const owned_array<template_argument> &values, bool &satisfied)
{
    satisfied = true;
    const struct function_template ft = function_templates[function_template];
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
    if (constraint && ft.declaration.is(syntax_kind::lambda_expression)) {
        lambda_constraint(ft.declaration, is_trailing);
        for (uint32_t i = 1; i + 1 < ft.declaration.size(); i++)
            if (ft.declaration[i].is(syntax_kind::lambda_declarator))
                lambda_declarator = ft.declaration[i];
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
        template_parameter_parts x;
        constrained =
            template_parameter_form(
                template_parameter_nodes[ft.first_parameter + i], x) &&
            x.constraint;
    }
    if (!constrained)
        return analysis_result::well_formed;
    entity_index scope =
        argument_scope(ft.first_parameter, ft.parameter_count, values.data(),
                       template_lexical_outer(ft));
    for (uint32_t i = 0; i < ft.parameter_count && satisfied; i++) {
        SyntaxRef p = template_parameter_nodes[ft.first_parameter + i];
        template_parameter_parts x;
        if (!template_parameter_form(p, x) || !x.constraint)
            continue;
        auto q = x.constraint;
        uint32_t parts = q.size();
        uint32_t name_at = 0;
        entity_index lookup_scope = template_lexical_outer(ft);
        bool qualified = false;
        if (parts >= 2 && q[0].is(syntax_kind::nested_name_specifier)) {
            nominated_scope ns;
            entity_index saved = current_scope;
            current_scope = lookup_scope;
            analysis_result nr = nested_name_specifier(q[0], ns);
            current_scope = saved;
            if (nr != analysis_result::well_formed)
                return nr;
            if (!is_namespace(ns.entity))
                return not_supported_because(
                    x.constraint, "temp.param",
                    "a constrained parameter's type-constraint qualified by a "
                    "non-namespace");
            lookup_scope = ns.entity;
            name_at = 1;
            qualified = true;
        }
        uint32_t rest = parts - name_at;
        if ((rest != 1 && rest < 3) || !q[name_at].is_token())
            return not_supported_because(
                x.constraint, "temp.param",
                "a constrained parameter's type-constraint of an unhandled "
                "form");
        entity_index named = 0;
        if (qualified) {
            lookup_result found = lookup_qualified(
                lookup_scope, tokens.identifier(q[name_at].token()),
                lookup_filter::any);
            if (found.entity)
                named = found.entity;
            else if (found.unknown_entity)
                named = found.unknown_entity;
        } else {
            named = constraint_concept(lookup_scope, q[name_at].token());
        }
        template_ref ct = 0;
        if (named)
            ct = concept_of(named);
        bool trailing_empty_pack =
            ct && rest == 1 && function_templates[ct].parameter_count == 2 &&
            template_parameter_is_pack(function_templates[ct].first_parameter +
                                       1);
        if (!ct ||
            (rest == 1 && function_templates[ct].parameter_count != 1 &&
             !trailing_empty_pack) ||
            template_parameter_is_pack(function_templates[ct].first_parameter))
            return not_supported_because(x.constraint, "temp.param",
                                         "a constrained parameter whose "
                                         "concept is unknown or unsuitable");
        /* [temp.param]/4: "if T is a template parameter pack, ... the
           immediately-declared constraint is a fold-expression
           (C<T> && ...)": each element of the pack must satisfy it, an
           empty pack does (the fold over && of nothing is true) */
        owned_array<template_argument> elements;
        if (x.pack && values[i].kind == template_argument::kind_t::pack) {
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
            owned_array<template_argument> arguments;
            arguments.append(elements[k]);
            if (trailing_empty_pack)
                arguments.append(make_pack({}));
            analysis_result r = analysis_result::well_formed;
            if (rest != 1)
                r = template_id_arguments_in(x.constraint, ct, scope,
                                             arguments);
            if (r == analysis_result::well_formed)
                VTRY_SET(r, concept_satisfied(x.constraint, ct, arguments,
                                              satisfied));
        }
    }
    if (!constraint || !satisfied)
        return analysis_result::well_formed;
    /* [temp.constr.constr]: a constraint whose satisfaction asks for its own
       (a constructor template constrained by __is_constructible of its
       class) */
    owned_array<uint64_t> words;
    words.append(function_template.number());
    for (const template_argument &a : values) {
        words.append(static_cast<uint64_t>(a.kind) |
                     static_cast<uint64_t>(a.type.cv()) << 8);
        words.append(a.type.unqualified().index());
        words.append(a.value);
        words.append(a.template_entity.index());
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
    entity_index constraint_scope = scope;
    if (is_trailing && lambda_declarator) {
        /* [basic.scope.param]/1: the lambda-declarator's parameters are in
           scope in its requires-clause */
        function_parameter_guard saved(*this);
        scoped_value<entity_index> saved_scope(current_scope, scope);
        substituting++;
        substitution_mark mark = mark_substitution();
        qualified_type type = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
        analysis_result pr = function(lambda_declarator, type);
        substituting--;
        if (pr == analysis_result::well_formed) {
            open_parameter_scope();
            constraint_scope = current_scope;
        } else if (pr == analysis_result::ill_formed &&
                   undo_substitution(mark)) {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            satisfied = false;
            return analysis_result::well_formed;
        } else {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            return pr;
        }
    } else if (is_trailing && ft.declarator) {
        /* [basic.scope.param]/1: function parameters are in scope in a
           trailing requires-clause */
        function_parameter_guard saved(*this);
        scoped_value<entity_index> saved_scope(current_scope, scope);
        scoped_value<token_index> saved_horizon(lookup_horizon,
                                                ft.declaration.first_token());
        entity_index owner = entity_table[ft.entity].enclosing;
        entity_index member_of = 0;
        if (is_class_entity(owner))
            member_of = owner;
        uint32_t lead = leading_gnu_attributes(ft.declarator);
        specified s;
        declarator_meaning m;
        qualified_type type;
        substituting++;
        substitution_mark mark = mark_substitution();
        analysis_result pr = function_template_declarator(
            ft.declarator, lead, member_of, scope, s, m, type);
        substituting--;
        if (pr == analysis_result::well_formed) {
            open_parameter_scope();
            constraint_scope = current_scope;
        } else if (pr == analysis_result::ill_formed &&
                   undo_substitution(mark)) {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            satisfied = false;
            return analysis_result::well_formed;
        } else {
            constraints_in_progress.resize(constraints_in_progress.size() - 1);
            return pr;
        }
    }
    analysis_result r = constraint_satisfied(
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
analysis_result semantic_analysis::template_template_constraints_satisfied(
    template_ref function_template,
    const owned_array<template_argument> &values, uint32_t specified,
    bool &satisfied)
{
    satisfied = true;
    const struct function_template ft = function_templates[function_template];
    entity_index scope = entity_table.make(entity_kind::block_scope, 0,
                                           entity_table[ft.entity].enclosing);
    for (uint32_t i = 0; i < ft.parameter_count; i++)
        bind_template_argument(
            scope, template_parameter_entities[ft.first_parameter + i],
            values[i]);
    const struct type function =
        type_table[entity_table[ft.entity].type.unqualified()];
    if (function.kind != type_kind::function)
        return analysis_result::well_formed;
    for (uint32_t i = 0; i < function.parameter_count && satisfied; i++) {
        qualified_type p = type_table.parameters(
            entity_table[ft.entity].type.unqualified())[i];
        type_kind kind = type_table[p.unqualified()].kind;
        if (kind == type_kind::lvalue_reference ||
            kind == type_kind::rvalue_reference)
            p = type_table[p.unqualified()].operand;
        const struct type &r = type_table[p.unqualified()];
        if (r.kind != type_kind::dependent ||
            !entity_table[r.entity].instantiation)
            continue;
        entity_index tt = specialized_template(r.entity);
        if (!template_template_parameter(tt))
            continue;
        const struct function_template head =
            function_templates[entity_table[tt].template_record];
        uint32_t count = specialization_argument_count(r.entity);
        for (uint32_t j = 0; j < head.parameter_count && j < count && satisfied;
             j++) {
            uint32_t at = head.first_parameter + j;
            template_parameter_parts form;
            if (!template_parameter_form(template_parameter_nodes[at], form) ||
                !form.constraint || form.pack)
                continue;
            const template_argument &written =
                specialization_template_argument(r.entity, j);
            if (written.kind != template_argument::kind_t::type)
                continue;
            const struct type &w = type_table[written.type.unqualified()];
            if (w.kind != type_kind::template_parameter)
                continue;
            uint64_t k = entity_table[w.entity].value;
            if (k >= specified ||
                template_parameter_entities[ft.first_parameter + k] != w.entity)
                continue;
            const template_argument &a = values[static_cast<uint32_t>(k)];
            if (a.kind != template_argument::kind_t::type ||
                depends_on_template_parameter(a.type))
                continue;
            scoped_value<entity_index> saved_scope(current_scope, scope);
            VTRY(checked,
                 type_constraint_satisfied(form.constraint, a.type, satisfied));
        }
    }
    return analysis_result::well_formed;
}

} // namespace cplusplus
