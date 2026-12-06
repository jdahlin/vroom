/*
 * placeholder-type-specifier.cpp: [dcl.spec.auto] Placeholder type specifiers
 * and [dcl.type.auto.deduct] Placeholder type deduction.  The grammar is in
 * decl-specifier.cpp.
 *
 * [dcl.spec.auto]/1: "A placeholder-type-specifier designates a
 * placeholder type that will be replaced later by deduction from an
 * initializer."  Analysed: a variable's declaration with an initializer
 * (/4, /7), a function's declared return type deduced from its return
 * statements (/3, /8, /9, /11; a function template's per specialization,
 * /12), auto before a trailing-return-type
 * (declarator-meaning.cpp), and decltype(auto) ([dcl.type.auto.deduct]/5).
 *
 * Not analysed: a generic parameter type placeholder (/2), a placeholder in
 * a new-expression or a template-parameter (/5), a type-constraint
 * ([dcl.type.auto.deduct]/6), copy-list-initialization (std::initializer_list,
 * [dcl.type.auto.deduct]/4), a member function's deduced return type, and a redeclaration of a function whose declared
 * return type has a placeholder (/13).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* (the type's entity: 1 auto, 2 decltype(auto), with the concept's entity
   above those two bits) */
qualified_type semantic_analysis::placeholder_type(bool decltype_auto,
                                                   entity_index named_concept)
{
    uint32_t which = named_concept.index() << 2 | 1;
    if (decltype_auto)
        which = named_concept.index() << 2 | 2;
    return qualified_type::make(
        type_table.of_entity(type::Kind::placeholder, entity_index{which}),
        cv_none);
}

/* (the two low bits 3, which no auto has: the template-name above them) */
qualified_type
semantic_analysis::class_placeholder_type(entity_index named_template)
{
    uint32_t which = named_template.index() << 2 | 3;
    return qualified_type::make(
        type_table.of_entity(type::Kind::placeholder, entity_index{which}),
        cv_none);
}

entity_index
semantic_analysis::placeholder_class_template(qualified_type t) const
{
    const struct type &r = type_table[t.unqualified()];
    if (r.kind != type::Kind::placeholder || (r.entity.index() & 3) != 3)
        return 0;
    return entity_index{r.entity.index() >> 2};
}

bool semantic_analysis::specializes_placeholder_template(
    entity_index named_template, qualified_type deduced)
{
    const struct type &r = type_table[deduced.unqualified()];
    if (r.kind != type::Kind::class_type ||
        !entity_table[r.entity].instantiation)
        return false;
    template_ref named = class_template_for_deduction(named_template);
    return named && class_template_of(r.entity) == named;
}

bool semantic_analysis::contains_placeholder(
    qualified_type t, optional<bool &> decltype_auto,
    optional<entity_index &> named_concept) const
{
    const struct type &r = type_table[t.unqualified()];
    switch (r.kind) {
    case type::Kind::placeholder:
        if (decltype_auto)
            decltype_auto.value() = (r.entity.index() & 3) == 2;
        if (named_concept) {
            named_concept.value() = entity_index{r.entity.index() >> 2};
            if ((r.entity.index() & 3) == 3)
                named_concept.value() = 0;
        }
        return true;
    case type::Kind::pointer:
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
    case type::Kind::array:
    case type::Kind::function:
    case type::Kind::pointer_to_member:
        return contains_placeholder(r.operand, decltype_auto, named_concept);
    default:
        return false;
    }
}

/* [dcl.type.auto.deduct]/4: "T' is obtained by substituting the deduced U
   into P"; [dcl.ref]/6: a reference to a reference type U is a reference
   ("lvalue reference to T" if either is one, else "rvalue reference to
   T") */
qualified_type semantic_analysis::replace_placeholder(qualified_type t,
                                                      qualified_type by)
{
    const struct type r = type_table[t.unqualified()];
    switch (r.kind) {
    case type::Kind::placeholder:
        return add_cv(by, t.cv());
    case type::Kind::pointer:
        return qualified_type::make(
            type_table.pointer_to(replace_placeholder(r.operand, by)), t.cv());
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
        return reference_to(replace_placeholder(r.operand, by),
                            r.kind == type::Kind::rvalue_reference);
    case type::Kind::array:
        return qualified_type::make(
            array_with_element(r, replace_placeholder(r.operand, by)), t.cv());
    case type::Kind::function:
        return function_returning(t, replace_placeholder(r.operand, by));
    case type::Kind::pointer_to_member: {
        /* [dcl.mptr]/1: auto (C::*)(U), its class kept (a dependent
           one's type in bound) */
        qualified_type member = replace_placeholder(r.operand, by);
        if (r.entity)
            return qualified_type::make(
                type_table.pointer_to_member(r.entity, member), t.cv());
        return qualified_type::make(
            type_table.dependent_pointer_to_member(
                type_index{static_cast<uint32_t>(r.bound)}, member),
            t.cv());
    }
    default:
        return t;
    }
}

/* [temp.deduct.funcaddr]/2: "A placeholder type in the return type of a
   function template is a non-deduced context": the rest of P's return
   type (T and U in auto (T::*)(U)) is still deduced from a's, whose
   shape it must have */
qualified_type semantic_analysis::placeholder_part_of(qualified_type p,
                                                      qualified_type a)
{
    const struct type rp = type_table[p.unqualified()];
    if (rp.kind == type::Kind::placeholder)
        return p;
    const struct type ra = type_table[a.unqualified()];
    if (rp.kind != ra.kind || !contains_placeholder(p))
        return a;
    switch (ra.kind) {
    case type::Kind::pointer:
        return qualified_type::make(
            type_table.pointer_to(placeholder_part_of(rp.operand, ra.operand)),
            a.cv());
    case type::Kind::lvalue_reference:
    case type::Kind::rvalue_reference:
        return reference_to(placeholder_part_of(rp.operand, ra.operand),
                            ra.kind == type::Kind::rvalue_reference);
    case type::Kind::array:
        return qualified_type::make(
            array_with_element(ra, placeholder_part_of(rp.operand, ra.operand)),
            a.cv());
    case type::Kind::function:
        return function_returning(a,
                                  placeholder_part_of(rp.operand, ra.operand));
    case type::Kind::pointer_to_member: {
        qualified_type member = placeholder_part_of(rp.operand, ra.operand);
        if (ra.entity)
            return qualified_type::make(
                type_table.pointer_to_member(ra.entity, member), a.cv());
        return qualified_type::make(
            type_table.dependent_pointer_to_member(
                type_index{static_cast<uint32_t>(ra.bound)}, member),
            a.cv());
    }
    default:
        return a;
    }
}

qualified_type semantic_analysis::function_returning(qualified_type f,
                                                     qualified_type returns)
{
    const struct type r = type_table[f.unqualified()];
    owned_array<qualified_type> parameters;
    checked_span<const qualified_type> list =
        type_table.parameters(f.unqualified());
    for (uint32_t i = 0; i < r.parameter_count; i++)
        parameters.append(list[i]);
    return qualified_type::make(
        type_table.function(returns, {parameters.data(), parameters.size()},
                            r.variadic, r.non_throwing, r.function_cv,
                            r.function_ref),
        f.cv());
}

/* a type deduced as an array, a function or void: what the declaration
   then means (an object of that type, a function returning it) is not
   analysed */
analysis_result semantic_analysis::deduced_type_supported(SyntaxRef at,
                                                          qualified_type t)
{
    const struct type record = type_table[t.unqualified()];
    if (record.kind == type::Kind::array ||
        record.kind == type::Kind::function ||
        (record.kind == type::Kind::fundamental &&
         record.fundamental == fundamental_type::void_))
        return ill_formed(
            at, "a placeholder deduced as an array, function or void type",
            "dcl.type.auto.deduct");
    return analysis_result::well_formed;
}

/*
 * [over.load]/3: functions of one name whose parameter-type-lists differ are
 * different functions, so a declaration with a placeholder return type of
 * parameters no function of the name has redeclares none ([dcl.spec.auto]/13
 * is not analysed for redeclarations).  PRIOR is what the name finds: a
 * function and its overloads, or the name a function template holds (the
 * non-template functions of the name are template_name_functions,
 * [temp.over]/1).  Anything else, or a function of the same parameters, is
 * not decided here.
 */
bool semantic_analysis::other_function_of_placeholder(entity_index prior,
                                                      entity_index scope,
                                                      qualified_type type) const
{
    const entity &first = entity_table[prior];
    if (first.kind == entity::Kind::function) {
        for (entity_index overload : overloads_of(prior))
            if (entity_table[overload].kind != entity::Kind::function ||
                same_parameters(type_table,
                                entity_table[overload].type.unqualified(),
                                type.unqualified()))
                return false;
        return true;
    }
    if (first.kind == entity::Kind::none && first.held_by_template &&
        first.enclosing == scope) {
        for (const template_name_function &x : template_name_functions)
            if (x.name == prior &&
                same_parameters(type_table,
                                entity_table[x.function].type.unqualified(),
                                type.unqualified()))
                return false;
        return true;
    }
    return false;
}

/*
 * [dcl.spec.auto]/4: "The placeholder type shall appear as one of the
 * decl-specifiers in the decl-specifier-seq and the decl-specifier-seq
 * shall be followed by one or more declarators, each of which shall be
 * followed by a non-empty initializer."  /3: a function's declared return
 * type.  /13: "Redeclarations or specializations of a function or function
 * template with a declared return type that uses a placeholder type shall
 * also use that placeholder, not a deduced type.  Similarly, redeclarations
 * or specializations of a function or function template with a declared
 * return type that does not use a placeholder type shall not use a
 * placeholder": not analysed.  A declaration with a placeholder of a name
 * already declared in its scope is unsupported, and so is a function
 * declared without a placeholder whose name has a function with a
 * placeholder return type; a later declaration without a placeholder of
 * a variable declared with one is analysed as any redeclaration of a
 * variable ([basic.link]/11: the types are the same, the deduced type
 * being the variable's).
 */
analysis_result semantic_analysis::placeholder_declaration(
    SyntaxRef declaration, const declarator_meaning &m, qualified_type type,
    entity::Kind kind, bool placeholder, bool initialized)
{
    /* [dcl.spec.auto]/7: "If the init-declarator-list contains more than
       one init-declarator, they shall all form declarations of
       variables."  (CWG1265: a declarator with a trailing-return-type, a
       function's, in such a list is so ill-formed) */
    if (placeholder_group && kind == entity::Kind::function)
        return ill_formed_at_token(m.id,
                                   "if the init-declarator-list contains more "
                                   "than one init-declarator, they shall all "
                                   "form declarations of variables",
                                   "dcl.spec.auto");
    /* [dcl.type.auto.deduct]/5: "If the placeholder-type-specifier is of
       the form type-constraint_opt decltype(auto), T shall be the
       placeholder alone." */
    bool decltype_auto = false;
    if (placeholder && contains_placeholder(type, decltype_auto) &&
        decltype_auto) {
        qualified_type t = type;
        if (kind == entity::Kind::function)
            t = type_table[type.unqualified()].operand;
        if (type_table[t.unqualified()].kind != type::Kind::placeholder ||
            t.cv())
            return ill_formed_at_token(m.id,
                                       "if the placeholder-type-specifier is "
                                       "of the form decltype(auto), T shall "
                                       "be the placeholder alone",
                                       "dcl.type.auto.deduct");
    }
    /* N3638 (C++14): a function's deduced return type */
    if (placeholder && kind == entity::Kind::function &&
        !tokens.files.behavior.has(language_feature::return_type_deduction))
        return not_supported_because(declaration, "dcl.spec.auto",
                                     "a deduced return type before C++14");
    if (placeholder &&
        (kind == entity::Kind::typedef_name || m.qualifier ||
         m.qualified_namespace ||
         /* (a member function template's: its name is the
                           template's, held by the class,
                           member-template.cpp) */
         /* (an allocation function's return type is checked by
            allocation_function_declaration) */
         (m.operator_function && !in_member_template_declarator &&
          m.allocation != allocation_function::none) ||
         /* (an explicit specialization's name, [temp.expl.spec]) */
         (m.template_id && !specialization_declarator) || m.destructor))
        return ill_formed(declaration,
                          "a placeholder type in this kind of declaration",
                          "dcl.spec.auto");
    if (tokens[m.id].kind != token_kind::identifier)
        return analysis_result::well_formed;
    /* [temp.expl.spec], [temp.spec.partial]: a variable template's
       specialization declares its template-id, not the name again */
    if (m.template_id && kind == entity::Kind::variable)
        return analysis_result::well_formed;
    entity_index scope = current_scope;
    if (m.qualifier)
        scope = m.qualifier;
    else if (m.qualified_namespace)
        scope = m.namespace_qualifier;
    entity_index prior = entity_table.find(scope, tokens.identifier(m.id));
    if (!placeholder) {
        for (entity_index f : overloads_of(prior)) {
            if (entity_table[f].kind != entity::Kind::function ||
                !entity_table[f].placeholder_return)
                continue;
            /* /13: "Redeclarations ... of a function ... with a declared
               return type that uses a placeholder type shall also use that
               placeholder, not a deduced type": a function of the same
               parameters ([over.load]/3: the same function) */
            /* (another parameter-type-list: an overload, not a
               redeclaration: LLVM's m_Value(Value *&) beside auto
               m_Value()) */
            if (kind == entity::Kind::function &&
                !same_parameters(type_table, entity_table[f].type.unqualified(),
                                 type.unqualified()) &&
                !depends_on_template_parameter(type) &&
                !depends_on_template_parameter(entity_table[f].type))
                continue;
            if (kind == entity::Kind::function &&
                same_parameters(type_table, entity_table[f].type.unqualified(),
                                type.unqualified()))
                return ill_formed_at_token(
                    m.id,
                    "redeclarations of a function with a declared return "
                    "type that uses a placeholder type shall also use that "
                    "placeholder",
                    "dcl.spec.auto");
            return not_supported_because(
                declaration, "dcl.spec.auto",
                "a redeclaration without the placeholder of a deduced "
                "return type");
        }
        return analysis_result::well_formed;
    }
    /* /13: a redeclaration of a function whose declared return type uses
       a placeholder "shall also use that placeholder" */
    if (prior && kind == entity::Kind::function &&
        entity_table[prior].kind == entity::Kind::function) {
        for (entity_index f : overloads_of(prior)) {
            const entity &x = entity_table[f];
            if (x.kind != entity::Kind::function || !x.placeholder_return ||
                !same_parameters(type_table, x.type.unqualified(),
                                 type.unqualified()))
                continue;
            qualified_type declared = x.details().declared_returns;
            if (!declared.unqualified())
                declared = type_table[x.type.unqualified()].operand;
            if (!(declared == type_table[type.unqualified()].operand))
                return ill_formed_at_token(
                    m.id,
                    "redeclarations of a function with a declared return "
                    "type that uses a placeholder type shall also use that "
                    "placeholder",
                    "dcl.spec.auto");
            return analysis_result::well_formed;
        }
    }
    if (prior && (kind != entity::Kind::function ||
                  !other_function_of_placeholder(prior, scope, type)))
        return not_supported_because(
            declaration, "dcl.spec.auto",
            "a placeholder redeclaration of an earlier name");
    if (kind == entity::Kind::variable && !initialized)
        return ill_formed_at_token(m.id,
                                   "the decl-specifier-seq shall be followed "
                                   "by one or more declarators, each of which "
                                   "shall be followed by a non-empty "
                                   "initializer",
                                   "dcl.spec.auto");
    return analysis_result::well_formed;
}

/*
 * [dcl.spec.auto]/13: "auto v = 17;" after "extern int v;" redeclares v,
 * and "auto S::i = 23;" defines the static member S::i: the placeholder's
 * type is deduced from the initializer first and the declaration then
 * matched as one of that type ([basic.link]/11).  (clang: MergeVarDecl
 * waits for the deduced type.)  The initializer is analysed here for its
 * type alone, unevaluated, and nothing of the trial is kept: it is
 * analysed again as it initializes.
 */
analysis_result semantic_analysis::redeclared_placeholder_variable(
    SyntaxRef declaration, const declarator_meaning &m, SyntaxElement init,
    qualified_type &type, bool &placeholder)
{
    if (instantiating || variable_instantiating || placeholder_group ||
        m.template_id || tokens[m.id].kind != token_kind::identifier ||
        placeholder_class_template(type))
        return analysis_result::well_formed;
    if (!m.qualifier && !m.qualified_namespace) {
        entity_index prior =
            entity_table.find(current_scope, tokens.identifier(m.id));
        if (!prior || entity_table[prior].kind != entity::Kind::variable)
            return analysis_result::well_formed;
    }
    SyntaxElement clause;
    InitForm form;
    if (!initializer_form(init, clause, form))
        return analysis_result::well_formed;
    expression_meaning e;
    substitution_mark mark = mark_substitution();
    unevaluated++;
    analysis_result r = expression(clause, e);
    unevaluated--;
    undo_substitution(mark);
    if (r != analysis_result::well_formed)
        return analysis_result::well_formed;
    qualified_type deduced, replacement;
    VTRY(d, deduce_placeholder(declaration, type, e, names_entity(clause),
                               deduced, replacement));
    VTRY(s, deduced_type_supported(declaration, deduced));
    type = deduced;
    placeholder = false;
    return analysis_result::well_formed;
}

/*
 * [dcl.type.auto.deduct]/4: "If the placeholder-type-specifier is of the
 * form type-constraint_opt auto, the deduced type T' replacing T is
 * determined using the rules for template argument deduction.  Obtain P
 * from T by replacing the occurrences of type-constraint_opt auto either
 * with a new invented type template parameter U ...  Deduce a value for U
 * using the rules of template argument deduction from a function call
 * ([temp.deduct.call]), where P is a function template parameter type and
 * the corresponding argument is E.  If the deduction fails, the
 * declaration is ill-formed."  /5: "If the placeholder-type-specifier is of
 * the form type-constraint_opt decltype(auto), T shall be the placeholder
 * alone.  The type deduced for T is determined as described in
 * [dcl.type.simple], as though E had been the operand of the decltype."
 */
analysis_result semantic_analysis::deduce_placeholder(
    SyntaxRef at, qualified_type declared, const expression_meaning &e,
    bool named, qualified_type &deduced, qualified_type &replacement)
{
    bool decltype_auto = false;
    entity_index named_concept = 0;
    contains_placeholder(declared, decltype_auto, named_concept);
    const struct type argument = type_table[e.type.unqualified()];
    if (argument.kind == type::Kind::none ||
        argument.kind == type::Kind::placeholder ||
        argument.kind == type::Kind::dependent)
        return not_supported_because(at, "dcl.type.auto.deduct",
                                     "an initializer with no type to deduce "
                                     "from");
    if (decltype_auto) {
        /* (T is the placeholder alone: placeholder_declaration) */
        if (!decltype_of(e, named, deduced))
            return not_supported_because(
                at, "dcl.type.auto.deduct",
                "an operand whose decltype(auto) type cannot be determined");
        replacement = deduced;
        return placeholder_constraint(at, named_concept, replacement);
    }
    if (!invented_parameter) {
        invented_parameter =
            entity_table.make(entity::Kind::typedef_name, 0, 0);
        entity_table[invented_parameter].type = qualified_type::make(
            type_table.of_entity(type::Kind::template_parameter,
                                 invented_parameter),
            cv_none);
        entity_table[invented_parameter].value = 0;
    }
    qualified_type p =
        replace_placeholder(declared, entity_table[invented_parameter].type);
    qualified_type a = e.type;
    adjust_call_deduction(p, a, e.category);
    owned_array<template_argument> values;
    owned_array<bool> set;
    values.append(template_argument());
    set.append(false);
    /* (a deduction deduce_type does not make may still succeed by
       [temp.deduct.call]/4's derived class or qualification conversion) */
    bool deduced_type = false;
    {
        scoped_value<bool> placeholder(placeholder_deduction, true);
        deduced_type = deduce_type(p, a, values, set);
    }
    if (!deduced_type || !set[0])
        return ill_formed(
            at, "an initializer type the placeholder is not deduced from",
            "dcl.type.auto.deduct");
    replacement = values[0].type;
    /* [dcl.type.class.deduct]: deduced as for auto, which is right only
       where the initializer is a specialization of the template already;
       anything else needs the guides ([over.match.class.deduct]) */
    if (entity_index template_name = placeholder_class_template(declared)) {
        if (!specializes_placeholder_template(template_name, replacement))
            return not_supported_because(
                at, "dcl.type.class.deduct",
                "class template argument deduction in this context");
    }
    deduced = replace_placeholder(declared, replacement);
    return placeholder_constraint(at, named_concept, replacement);
}

/*
 * [dcl.type.auto.deduct]/6: "For a placeholder-type-specifier with a
 * type-constraint, the immediately-declared constraint ([temp.param]) of
 * the type-constraint for the type deduced for the placeholder shall be
 * satisfied."  ([temp.param]/4: of C, C<U>.)
 */
analysis_result semantic_analysis::placeholder_constraint(
    SyntaxRef at, entity_index named_concept, qualified_type u)
{
    if (!named_concept)
        return analysis_result::well_formed;
    bool satisfied = false;
    analysis_result r = type_constraint_satisfied(
        placeholder_constraints[named_concept.index() - 1].constraint, u,
        satisfied);
    if (r != analysis_result::well_formed || satisfied)
        return r;
    return ill_formed(at,
                      "the immediately-declared constraint of the "
                      "type-constraint for the type deduced for the "
                      "placeholder shall be satisfied",
                      "dcl.type.auto.deduct");
}

/* the assignment-expression of an initializer "= E", "( E )" or "{ E }"
   (form: copy, direct, direct_list), false for another form */
bool semantic_analysis::initializer_form(SyntaxElement init,
                                         SyntaxElement &clause,
                                         InitForm &form) const
{
    InitializerParts parts(init);
    form = InitForm::direct;
    SyntaxElement only;
    switch (parts.form) {
    case InitializerParts::syntax_form::equals:
        form = InitForm::copy;
        only = parts.clause;
        break;
    case InitializerParts::syntax_form::parenthesized:
        only = parts.list;
        break;
    case InitializerParts::syntax_form::braced:
        form = InitForm::direct_list;
        /* { E }: one initializer-clause between the braces */
        if (parts.clause.size() == 3 &&
            !parts.clause[1].is(preprocessing_op_or_punc::RIGHT_BRACE))
            only = parts.clause[1];
        break;
    case InitializerParts::syntax_form::none:
        break;
    }
    if (!only ||
        only.is(syntax_kind::initializer_list, syntax_kind::braced_init_list))
        return false;
    clause = only;
    return true;
}

/*
 * [dcl.type.auto.deduct]/2: "for a variable declared with a type that
 * contains a placeholder type, T is the declared type of the variable and E
 * is the initializer.  If the initialization is direct-list-initialization,
 * the initializer shall be a braced-init-list containing only a single
 * assignment-expression and E is the assignment-expression".
 * [dcl.spec.auto]/4: "In an initializer of the form ( expression-list ) the
 * expression-list shall be a single assignment-expression."
 */
analysis_result semantic_analysis::deduced_initializer(SyntaxElement init,
                                                       entity_index e,
                                                       qualified_type &type,
                                                       initialized_value &value)
{
    if (init.is_token())
        return not_supported_because(current_declaration, "dcl.init",
                                     "an initializer that is a single token");
    /* [dcl.type.class.deduct]/1: "the declared type of the variable shall
       be cv T, where T is the placeholder": a pointer, reference or array
       of it has declarator operators */
    if (type_table[type.unqualified()].kind != type::Kind::placeholder) {
        qualified_type inner = type;
        for (;;) {
            const struct type &r = type_table[inner.unqualified()];
            if (r.kind != type::Kind::pointer &&
                r.kind != type::Kind::lvalue_reference &&
                r.kind != type::Kind::rvalue_reference &&
                r.kind != type::Kind::array)
                break;
            inner = r.operand;
        }
        if (placeholder_class_template(inner))
            return ill_formed(init,
                              "the declared type of the variable shall be cv "
                              "T, where T is the placeholder for a deduced "
                              "class type (no declarator operators allowed)",
                              "dcl.type.class.deduct");
    }
    /* [temp.spec]/6: an initializer is checked */
    flag_set checked(explicit_declaration_names, false);
    SyntaxElement clause;
    InitForm form;
    if (!initializer_form(init, clause, form)) {
        InitializerParts parts(init);
        bool done = false;
        if (parts.form == InitializerParts::syntax_form::equals &&
            parts.braced_list()) {
            VTRY(dr, deduce_initializer_list(parts.braced_list(), e, type,
                                             value, done));
        }
        if (done)
            return analysis_result::well_formed;
        if (type_table[type.unqualified()].kind == type::Kind::placeholder &&
            !placeholder_class_template(type)) {
            /* [dcl.type.auto.deduct]/2: "if the initialization is
               direct-list-initialization, the initializer shall be a
               braced-init-list containing only a single
               assignment-expression" */
            if (parts.form == InitializerParts::syntax_form::braced) {
                owned_array<SyntaxElement> clauses;
                owned_array<uint32_t> packs;
                designation_set designations;
                VTRY(gathered,
                     list_clauses(parts.clause, clauses, packs, designations));
                bool expanded = false;
                for (uint32_t x : packs)
                    if (x != no_expansion)
                        expanded = true;
                if (!expanded && !designations.any && clauses.size() != 1)
                    return ill_formed(
                        init,
                        "if the initialization is direct-list-initialization, "
                        "the initializer shall be a braced-init-list "
                        "containing only a single assignment-expression",
                        "dcl.type.auto.deduct");
            }
            /* [dcl.spec.auto]: "the expression-list shall be a single
               assignment-expression" */
            bool several = false;
            if (parts.form == InitializerParts::syntax_form::parenthesized &&
                parts.list_of_several()) {
                owned_array<SyntaxElement> clauses;
                owned_array<uint32_t> packs;
                designation_set designations;
                VTRY(gathered,
                     list_clauses(parts.list, clauses, packs, designations));
                several = clauses.size() > 1;
                for (uint32_t x : packs)
                    if (x != no_expansion)
                        several = false;
            }
            if (several)
                return ill_formed(
                    init,
                    "in an initializer of the form ( expression-list ) the "
                    "expression-list shall be a single assignment-expression",
                    "dcl.spec.auto");
        }
        /* copy-list-initialization (std::initializer_list<U>), an
           expression-list or braced-init-list of other than one
           expression */
        return ill_formed(init, "auto from a list or several expressions",
                          "dcl.type.auto.deduct");
    }
    expression_meaning m;
    VTRY(r, expression(clause, m));
    return deduced_initialization(init, m, names_entity(clause), form, e, type,
                                  value);
}

/*
 * [dcl.type.auto.deduct]/2, [temp.deduct.call]: "auto x = { ... }" deduces
 * std::initializer_list<U>, U deduced from every element alike.  A local
 * variable of plain (cv) auto only; done is false for what is left.
 */
analysis_result
semantic_analysis::deduce_initializer_list(SyntaxElement braced, entity_index e,
                                           qualified_type &type,
                                           initialized_value &value, bool &done)
{
    done = false;
    if (placeholder_class_template(type))
        return not_supported_because(
            braced, "dcl.type.class.deduct",
            "class template argument deduction in this context");
    if (type_table[type.unqualified()].kind != type::Kind::placeholder)
        return analysis_result::well_formed;
    for (token_index t = current_declaration.first_token();
         t < braced.first_token(); t++)
        if (tokens[t].kind == token_kind::keyword &&
            syntax_parser.keyword_of(tokens[t]) == standard_keyword::decltype_)
            return ill_formed(
                braced,
                "if the placeholder-type-specifier is of the form "
                "decltype(auto), E shall be an expression, which a "
                "braced-init-list is not",
                "dcl.type.auto.deduct");
    owned_array<SyntaxElement> clauses;
    owned_array<uint32_t> packs;
    designation_set designations;
    VTRY(gathered, list_clauses(braced, clauses, packs, designations));
    if (designations.any || clauses.empty())
        return analysis_result::well_formed;
    qualified_type element;
    for (size_t i = 0; i < clauses.size(); i++) {
        SyntaxElement c = clauses[i];
        /* [temp.deduct.call]/1: a braced-init-list element is a
           non-deduced context for U; the other elements give it
           (auto &[n, v] : {std::pair{"a", 1}, {"b", 2}}) */
        if (c.is(syntax_kind::braced_init_list))
            continue;
        /* (for its type alone: the list is analysed again as it
           initializes, so nothing of this trial is kept) */
        expression_meaning m;
        substitution_mark mark = mark_substitution();
        unevaluated++;
        /* (an element of a pack expansion: its pattern for that element,
           [temp.variadic]/7) */
        analysis_result r = expansion_expression(c, packs[i], m);
        unevaluated--;
        undo_substitution(mark);
        if (r != analysis_result::well_formed)
            return analysis_result::well_formed;
        const struct type of = type_table[m.type.unqualified()];
        qualified_type decayed =
            qualified_type::make(m.type.unqualified(), cv_none);
        /* [temp.deduct.call]/2: an array or function argument's pointer */
        if (of.kind == type::Kind::array)
            decayed = qualified_type::make(type_table.pointer_to(of.operand),
                                           cv_none);
        else if (of.kind == type::Kind::function)
            decayed =
                qualified_type::make(type_table.pointer_to(decayed), cv_none);
        else if (of.kind != type::Kind::fundamental &&
                 of.kind != type::Kind::enumeration &&
                 of.kind != type::Kind::pointer &&
                 of.kind != type::Kind::class_type)
            return analysis_result::well_formed;
        if (element.unqualified() && !(element == decayed))
            return ill_formed(
                braced,
                "if the deduction fails, the declaration is ill-formed (the "
                "elements of the list deduce different types)",
                "dcl.type.auto.deduct");
        element = decayed;
    }
    /* (every element a braced-init-list: nothing deduces U, left to
       the general path) */
    if (!element.unqualified())
        return analysis_result::well_formed;
    template_ref list_template = 0;
    VTRY(found, std_class_template(current_declaration, "initializer_list",
                                   list_template));
    /* [dcl.init.list]/2: "if the header <initializer_list> is not imported
       or included prior to a use of std::initializer_list -- even an
       implicit use in which the type is not named ([dcl.spec.auto]) -- the
       program is ill-formed" */
    if (!list_template)
        return ill_formed(braced,
                          "the template std::initializer_list is not "
                          "predefined; deducing it without <initializer_list> "
                          "is ill-formed",
                          "dcl.init.list");
    template_argument argument;
    argument.kind = template_argument::kind_t::type;
    argument.type = element;
    entity_index c = 0;
    VTRY(made, instantiate_class(current_declaration, list_template, &argument,
                                 1, c));
    require_complete(c);
    if (entity_table[c].kind != entity::Kind::class_type ||
        !entity_table[c].details().size)
        return analysis_result::well_formed;
    qualified_type replacement =
        qualified_type::make(entity_table[c].type.unqualified(), cv_none);
    /* [dcl.spec.auto]/7: the type that replaces the placeholder is the same
       in each deduction */
    if (declaration_deduced.unqualified() &&
        !(declaration_deduced == replacement))
        return ill_formed(braced,
                          "if the type that replaces the placeholder type is "
                          "not the same in each deduction, the program is "
                          "ill-formed",
                          "dcl.spec.auto");
    type = qualified_type::make(entity_table[c].type.unqualified(), type.cv());
    declaration_deduced = replacement;
    entity_table[e].type = type;
    done = true;
    return list_initialization(braced, type, false, value);
}

/* ... the initializer's expression analysed as m (named: names_entity of
   it) */
analysis_result semantic_analysis::deduced_initialization(
    SyntaxRef n, expression_meaning &m, bool named, InitForm form,
    entity_index e, qualified_type &type, initialized_value &value)
{
    qualified_type replacement;
    VTRY(r, deduce_placeholder(n, type, m, named, type, replacement));
    /* [dcl.spec.auto]/7: "if the type that replaces the placeholder type is
       not the same in each deduction, the program is ill-formed" */
    if (declaration_deduced.unqualified() &&
        !(declaration_deduced == replacement))
        return ill_formed(n,
                          "if the type that replaces the placeholder type is "
                          "not the same in each deduction, the program is "
                          "ill-formed",
                          "dcl.spec.auto");
    declaration_deduced = replacement;
    entity_table[e].type = type;
    /* [basic.link]/8: the linkage a variable's type implies (declare's
       rules) was not known when its name was declared */
    entity_index closure = 0;
    if (type_table[type.unqualified()].kind == type::Kind::class_type &&
        entity_table[type_table[type.unqualified()].entity].details().lambda)
        closure = type_table[type.unqualified()].entity;
    if (closure && entity_table[closure].details().closure_variable == e) {
        /* [abi:closure-types]: a closure type of an inline variable's
           initializer is named after the variable in every translation
           unit */
    } else if (entity_table[e].linkage_of_name == entity::Linkage::external &&
               (type_without_external_linkage(type) ||
                unnamed_class_object(type))) {
        /* [impl.clang] a closure type unique to the translation unit: the
           variable's symbol is local, as declare() makes one of an unnamed
           class's */
        if (!closure)
            return not_supported_because(
                n, "basic.link",
                "auto from a type without linkage in an external variable");
        entity_table[e].linkage_of_name = entity::Linkage::internal;
        entity_table[e].unnamed_type_linkage = true;
    }
    VTRY_SET(r, deduced_type_supported(n, type));
    return initialize_with(n, m, type, form).into(value);
}

/*
 * [dcl.type.auto.deduct]/2: "for a non-discarded return statement that
 * occurs in a function declared with a return type that contains a
 * placeholder type, T is the declared return type and E is the operand of
 * the return statement.  If the return statement has no operand, then E is
 * void().  In the case of a return statement with no operand or with an
 * operand of type void, T shall be either type-constraint_opt
 * decltype(auto) or cv type-constraint_opt auto."  [dcl.spec.auto]/8: "If
 * the type deduced is not the same in each deduction, the program is
 * ill-formed."  /11: "Once a non-discarded return statement has been seen
 * in a function, however, the return type deduced from that statement can
 * be used in the rest of the function".
 */
analysis_result semantic_analysis::deduce_return(
    SyntaxRef at, optional<const expression_meaning &> e, bool named)
{
    qualified_type declared = function_state.declared_returns;
    qualified_type deduced;
    bool void_operand =
        !e || (e.value().category == value_category::prvalue &&
               fundamental_of(e.value().type) == fundamental_type::void_);
    if (void_operand) {
        if (type_table[declared.unqualified()].kind != type::Kind::placeholder)
            return ill_formed(at,
                              "in the case of a return statement with no "
                              "operand or with an operand of type void, T "
                              "shall be either decltype(auto) or cv auto",
                              "dcl.type.auto.deduct");
        /* (cv auto deduces cv void) */
        if (declared.cv())
            return not_supported_because(
                at, "dcl.type.auto.deduct",
                "a qualified auto deduced from a return with no value");
        deduced = qualified_type::make(
            type_table.fundamental(fundamental_type::void_), cv_none);
    } else {
        qualified_type replacement;
        VTRY(r, deduce_placeholder(at, declared, e.value(), named, deduced,
                                   replacement));
        VTRY_SET(r, deduced_type_supported(at, deduced));
    }
    if (function_state.deduced) {
        if (!(deduced == function_state.returns))
            return ill_formed(at,
                              "if the type deduced is not the same in each "
                              "deduction, the program is ill-formed",
                              "dcl.spec.auto");
        return analysis_result::well_formed;
    }
    function_state.deduced = true;
    function_state.returns = deduced;
    entity_index f = function_state.function;
    if (!entity_table[f].details().declared_returns.unqualified())
        entity_table.set(entity_table[f], &entity_details::declared_returns,
                         declared);
    entity_table[f].type = function_returning(entity_table[f].type, deduced);
    for (declared_name &d : this->declared_names)
        if (d.entity == f)
            d.type = entity_table[f].type;
    return analysis_result::well_formed;
}

/*
 * [temp.inst]/4, [dcl.spec.auto]/12: a member function of a class template's
 * specialization whose return type is deduced is instantiated where its
 * type is needed, in the member declarations of the class (a member
 * alias-declaration naming decltype(f())): its body, which waits for the
 * closing brace, is analysed now.  Whether the type is deduced after it.
 */
bool semantic_analysis::deduce_member_body_now(entity_index e)
{
    const entity &x = entity_table[e];
    if (x.kind != entity::Kind::function)
        return false;
    /* the name that needs the type may be one a call is choosing: the
       body's own calls do not replace that */
    scoped_value<token_index> callee(overloaded_callee, overloaded_callee);
    scoped_value<token_index> target(overload_target_token,
                                     overload_target_token);
    if (defining_bodies && x.enclosing == defining_bodies_class &&
        entity_table[x.enclosing].instantiation) {
        for (size_t i = 0; i < defining_bodies->size(); i++) {
            SyntaxRef body = (*defining_bodies)[i];
            if (!body || !declared_by(e, body))
                continue;
            (*defining_bodies)[i] = nullptr;
            scoped_value declaration(current_declaration);
            function_context outer_function = std::move(function_state);
            function_state = function_context();
            owned_array<entity_index> outer_variables =
                static_cast<owned_array<entity_index> &&>(block_variables);
            block_variables = owned_array<entity_index>();
            scoped_value in_scope(current_scope);
            /* [basic.def.odr]/4: the body is not the unevaluated operand
               that needs its type: what it names is odr-used */
            scoped_value<unsigned> evaluated(unevaluated, 0);
            /* the outcome is kept on the member (defined, unsupported_body) */
            (void)instantiated_member_body(x.enclosing, body);
            function_state = std::move(outer_function);
            block_variables =
                static_cast<owned_array<entity_index> &&>(outer_variables);
            return !contains_placeholder(entity_table[e].type);
        }
    }
    /* by index: the analysis of a body appends to postponed_bodies */
    for (size_t i = 0; i < postponed_bodies.size(); i++) {
        postponed_body &b = postponed_bodies[i];
        if (!b.c || b.implicit)
            continue;
        if (b.function) {
            if (b.function != e)
                continue;
        } else if (b.member_definition) {
            /* (a definition outside the class not yet declared in the
               specialization: the ones of e's name; [over.oper]/1: an
               operator function's is its operator) */
            const template_member_definition &d =
                template_member_definitions[b.member_definition - 1];
            uint32_t id =
                member_definition_lookup_id(d, member_definition_name(d));
            if (b.c != entity_table[e].enclosing || !id ||
                id != entity_table[e].name)
                continue;
        } else if (!declared_by(e, b.body) ||
                   b.c != entity_table[e].enclosing) {
            continue;
        }
        const postponed_body taken = b;
        b.c = 0;
        if (taken.function)
            entity_table[taken.function].member_body_deferred = false;
        function_context outer_function = std::move(function_state);
        function_state = function_context();
        owned_array<entity_index> outer_variables =
            static_cast<owned_array<entity_index> &&>(block_variables);
        block_variables = owned_array<entity_index>();
        if (taken.member_definition) {
            /* [temp.inst]/4: a definition written outside the class, needed
               here for the type its return statements deduce */
            scoped_value in_scope(current_scope);
            entity_table[e].member_definition_needed = true;
            /* the outcome is kept on the member and its refusals */
            (void)define_template_member(taken.member_definition - 1,
                                         taken.instantiation, true);
        } else {
            instantiation_context context;
            enter_instantiation(context, taken.scope, taken.declaration);
            /* [temp.inst]/4: a member whose type is needed is used: what
               its body breaks is an error ([temp.deduct]/8: not in the
               immediate context of a substitution).  The outcome is kept on
               the member (defined, unsupported_body) */
            (void)instantiated_member_body(taken.c, taken.body,
                                           taken.function != 0);
            leave_instantiation(context);
        }
        function_state = std::move(outer_function);
        block_variables =
            static_cast<owned_array<entity_index> &&>(outer_variables);
        return !contains_placeholder(
            type_table[entity_table[e].type.unqualified()].operand);
    }
    return false;
}

/*
 * [dcl.spec.auto]/11: "If the name of an entity with an undeduced
 * placeholder type appears in an expression, the program is ill-formed."
 * A variable in its own initializer, a function declared but not defined,
 * or used in its body before a return statement.  A variable or function
 * whose initializer or body analysis did not finish is unsupported.
 */
analysis_result semantic_analysis::undeduced_use(token_index t, entity_index e)
{
    const entity &x = entity_table[e];
    if (x.kind == entity::Kind::function &&
        !(function_state.active && function_state.function == e)) {
        if (deduce_member_body_now(e))
            return analysis_result::well_formed;
        /* [dcl.spec.auto]/12: return type deduction for a function template
           specialization occurs when its definition is instantiated, even
           in an unevaluated operand */
        if (entity_table[e].instantiation) {
            uint32_t idx = entity_table[e].instantiation.index();
            instantiation_record &rec = instantiations.at_index(idx);
            const entity tmpl = entity_table[rec.template_entity];
            const function_template ft =
                function_templates[tmpl.template_record];
            if (!rec.defined && !rec.defining && ft.definition) {
                rec.quiet = quiet_member_bodies != 0;
                if (!instantiation_depth && !rec.wanted_by && !unevaluated &&
                    !explicit_declaration_names)
                    rec.wanted_by = current_declaration;
                VTRY(r, instantiate_definition(current_declaration, idx));
                if (!contains_placeholder(entity_table[e].type))
                    return analysis_result::well_formed;
            }
        }
    }
    const entity &x2 = entity_table[e];
    bool undeduced = false;
    if (x2.kind == entity::Kind::variable)
        undeduced = e == deducing_variable;
    else if (x2.kind == entity::Kind::function)
        undeduced = !x2.defined ||
                    (function_state.active && function_state.function == e);
    /* a body whose analysis did not finish may well have deduced it: the
       refusal is its own, not [dcl.spec.auto]/11's */
    if (undeduced && x2.kind == entity::Kind::function &&
        x2.details().unsupported_body &&
        !(function_state.active && function_state.function == e))
        return not_supported_caused_by(
            current_declaration, "dcl.spec.auto",
            "a function whose placeholder type is not deduced "
            "(its body was not analysed)",
            body_failures[x2.details().unsupported_body - 1]);
    if (!undeduced) {
        const entity &after = entity_table[e];
        if (after.kind == entity::Kind::variable)
            return not_supported_because(
                current_declaration, "dcl.spec.auto",
                "a variable whose placeholder type is not deduced "
                "(its initializer was not analysed)");
        if (after.kind == entity::Kind::function && after.instantiation) {
            if (after.details().unsupported_body)
                return not_supported_caused_by(
                    current_declaration, "dcl.spec.auto",
                    "a function template's specialization whose placeholder "
                    "type is not deduced",
                    body_failures[after.details().unsupported_body - 1]);
            return not_supported_because(
                current_declaration, "dcl.spec.auto",
                "a function template's specialization whose placeholder "
                "type is not deduced");
        }
        if (after.kind == entity::Kind::function)
            return not_supported_because(
                current_declaration, "dcl.spec.auto",
                "a defined function whose placeholder type is not deduced "
                "(its body was not analysed)");
        return not_supported_because(
            current_declaration, "dcl.spec.auto",
            "an entity that is no variable or function "
            "with an undeduced placeholder type");
    }
    return ill_formed_at_token(t,
                               "if the name of an entity with an undeduced "
                               "placeholder type appears in an expression, "
                               "the program is ill-formed",
                               "dcl.spec.auto");
}

/* whether declaration's decl-specifier-seq has the keyword */
static bool declares_with(SyntaxRef declaration, standard_keyword keyword)
{
    for (auto part : declaration.elements())
        if (auto seq = part.decl_specifier_seq())
            for (auto specifier : seq.elements())
                if (specifier.is_token() && specifier.keyword() == keyword)
                    return true;
    return false;
}

entity_index
semantic_analysis::declarator_member_class(SyntaxRef declaration,
                                           entity_index qualifier) const
{
    entity_index c = qualifier;
    if (!c)
        c = current_scope;
    while (c && entity_table[c].kind != entity::Kind::class_type &&
           !is_namespace(c))
        c = entity_table[c].enclosing;
    if (!c || entity_table[c].kind != entity::Kind::class_type)
        return 0;
    /* [expr.prim.this]/2: not of a static member function */
    if (declares_with(declaration, standard_keyword::static_) ||
        declares_with(declaration, standard_keyword::friend_))
        return 0;
    return c;
}

/*
 * [dcl.fct]/2: "In a declaration T D where D has the form D1 (
 * parameter-declaration-clause ) cv-qualifier-seq_opt ref-qualifier_opt
 * noexcept-specifier_opt attribute-specifier-seq_opt trailing-return-type
 * and the type of the contained declarator-id in the declaration T D1 is
 * "derived-declarator-type-list T", T shall be the single type-specifier
 * auto.  The type of the declarator-id in D is "derived-declarator-type-list
 * noexcept_opt function of parameter-type-list cv-qualifier-seq_opt
 * ref-qualifier_opt returning U", where ... U is the type specified by the
 * trailing-return-type".  Analysed when the derived-declarator-type-list is
 * empty (D1 is the declarator-id and its parameters), the
 * trailing-return-type in the scope of the parameters
 * ([basic.scope.param]/1).
 */
analysis_result semantic_analysis::trailing_return(SyntaxRef declaration,
                                                   SyntaxRef n,
                                                   qualified_type &type,
                                                   declarator_meaning &m)
{
    if (n.size() != 2 || !n[1].is(syntax_kind::trailing_return_type))
        return not_supported_because(
            n, "dcl.fct",
            "a declarator that is no single trailing-return-type form");
    qualified_type auto_type = placeholder_type(false);
    /* (T other than auto: clang takes S(s)()->m, which [dcl.ambig.res]/1
       makes such a declaration, for an expression) */
    /* [dcl.fct]/2: "T shall be the single type-specifier auto" (clang:
       "function with trailing return type must specify return type
       'auto'"); one at block scope (S(s)()->M, which clang takes for an
       expression) stays refused */
    if (!(type == auto_type) && !function_state.active)
        return ill_formed(n,
                          "a function with a trailing-return-type shall "
                          "have the single type-specifier auto",
                          "dcl.fct");
    if (!(type == auto_type))
        return not_supported_because(
            n, "dcl.fct",
            "a trailing-return-type after a type other than plain auto");
    /* [dcl.spec.auto]/7 (CWG1347): "The type of each declared
       variable is determined by placeholder type deduction"; clang: a
       declarator with a trailing-return-type is the only one of its
       declaration ("declaration with trailing return type must be the
       only declaration in its group") */
    for (auto c : declaration.elements())
        if (c.is(syntax_kind::init_declarator_list,
                 syntax_kind::member_declarator_list))
            return ill_formed(n,
                              "a declarator with a trailing-return-type "
                              "shall be the only one of its declaration",
                              "dcl.spec.auto");
    VTRY(r, declarator(declaration, n[0], type, m));
    if (reanalysing_member_declarator)
        return analysis_result::well_formed;
    const struct type f = type_table[type.unqualified()];
    /* (a type-id's abstract declarator has a derived-declarator-type-list:
       auto(*)() -> void is "pointer to function returning auto") */
    bool abstract = n.is(syntax_kind::abstract_declarator);
    if (abstract && !contains_placeholder(type))
        return not_supported_because(n, "dcl.fct",
                                     "an abstract trailing-return-type "
                                     "declarator without a placeholder");
    /* (a derived-declarator-type-list, auto (*p)() -> int: "pointer to
       function returning auto", its auto replaced by the trailing type) */
    bool returns_auto =
        f.kind == type::Kind::function && f.operand == auto_type;
    if (!abstract && !returns_auto && !contains_placeholder(type))
        return not_supported_because(n, "dcl.fct",
                                     "a trailing-return-type on a declarator "
                                     "that is no function returning auto");
    auto trailing = n[1];
    if (trailing.size() != 2 || !trailing[1].is(syntax_kind::type_id))
        return not_supported_because(n, "dcl.fct",
                                     "a trailing-return-type with no type-id");
    /* the type-id's own function declarators would replace the
       parameters and cv-qualifier-seq this declarator's has */
    owned_array<parameter_meaning> parameters;
    for (const parameter_meaning &parameter : function_parameters)
        parameters.append(parameter);
    Qualifiers cv = function_cv;
    RefQualifier ref = function_ref;
    uint32_t empty_pack = function_empty_pack;
    qualified_type returned;
    {
        scoped_value in_scope(current_scope);
        /* [basic.lookup.qual]/3: names following the qualified
           declarator-id, the trailing-return-type's among them, are looked
           up in the scope of the member's class or namespace */
        if (m.qualifier && entity_table[current_scope].enclosing != m.qualifier)
            current_scope = m.qualifier;
        else if (!m.qualifier && m.namespace_qualifier)
            current_scope = m.namespace_qualifier;
        open_parameter_scope();
        /* [expr.prim.this]/2: "the expression this is a prvalue of type
           "pointer to cv-qualifier-seq X" between the optional
           cv-qualifier-seq and the end of the function-definition", and
           members named there are members of (*this)
           ([class.mfct.non-static]/2) */
        scoped_value<qualified_type> self(declarator_this, declarator_this);
        scoped_value<entity_index> around(function_state.this_class,
                                          function_state.this_class);
        scoped_value<bool> body(function_state.active, function_state.active);
        scoped_value<entity_index> own(function_state.this_entity,
                                       function_state.this_entity);
        entity_index member_of = 0;
        /* (a specialization's declarator is analysed again wherever it is
           named, in another function's body) */
        if (!function_state.active || in_member_template_declarator == 2)
            member_of = declarator_member_class(declaration, m.qualifier);
        bool is_static = !member_of && defining_class &&
                         declares_with(declaration, standard_keyword::static_);
        flag_set static_member(declarator_static_member, is_static);
        if (is_static)
            function_state.this_class = defining_class;
        if (member_of) {
            function_state.active = false;
            function_state.this_entity = 0;
            function_state.this_class = member_of;
            declarator_this = qualified_type::make(
                type_table.pointer_to(qualified_type::make(
                    entity_table[member_of].type.unqualified(),
                    cv & (cv_const | cv_volatile))),
                cv_none);
        }
        /* [dcl.spec.auto]/3: "The placeholder type can appear with a
           function declarator in the decl-specifier-seq,
           type-specifier-seq, conversion-function-id, or
           trailing-return-type": -> auto, its return type deduced from
           the return statements as auto f()'s; a type-id's (using A =
           auto () -> auto) is no function's declarator ([dcl.spec.auto]/6) */
        placeholder_allowed = !abstract;
        r = type_id(trailing[1]).into(returned);
    }
    function_parameters.clear();
    for (const parameter_meaning &parameter : parameters)
        function_parameters.append(parameter);
    function_cv = cv;
    function_ref = ref;
    function_empty_pack = empty_pack;
    if (r != analysis_result::well_formed)
        return r;
    /* [dcl.fct]/11: "Functions shall not have a return type of type array
       or function" */
    type::Kind k = type_table[returned.unqualified()].kind;
    if (k == type::Kind::array || k == type::Kind::function)
        return ill_formed(n,
                          "functions shall not have a return type of type "
                          "array or function",
                          "dcl.fct");
    /* [dcl.spec.auto]/3: a placeholder in the trailing-return-type of a
       function declarator that the declarator-id is not (auto (*p)() ->
       auto): before C++14 no function's return type is deduced (clang:
       "'auto' not allowed in function return type"); the declarator-id's function
       returning a pointer to one (auto (*g())() -> auto *) is not
       analysed */
    /* [dcl.spec.auto]/3: a parameter's function declarator is no
       function declaration whose return type is deduced
       (void f(auto g(int) -> auto)); a pointer's, auto (*p)() -> auto, is
       deduced from the argument as a lambda's or template-parameter's */
    if (declaration.is(syntax_kind::parameter_declaration) && returns_auto &&
        contains_placeholder(returned))
        return ill_formed(trailing[1],
                          "a placeholder type shall not be used in the "
                          "return type of a parameter's function declarator",
                          "dcl.spec.auto");
    if (!abstract && !returns_auto && contains_placeholder(returned)) {
        /* (a template-parameter's, template<auto (*f)() -> auto>, is
           deduced from its argument, [temp.param]/6) */
        /* (from C++14 a variable's, auto (*p)() -> auto = &f, is deduced
           from its initializer, [dcl.type.auto.deduct]/2) */
        if (f.kind == type::Kind::function ||
            !declaration.is(syntax_kind::simple_declaration,
                            syntax_kind::member_declaration) ||
            tokens.files.behavior.has(language_feature::return_type_deduction))
            return not_supported_because(
                n, "dcl.spec.auto",
                "a placeholder in a nested function declarator's "
                "trailing-return-type");
        return ill_formed(trailing[1],
                          "a placeholder type shall not be used in the "
                          "return type of a function declarator that "
                          "declares no function",
                          "dcl.spec.auto");
    }
    if (abstract_class(returned))
        return not_supported_because(
            n, "class.abstract",
            "a trailing return type that is an abstract class");
    type = replace_placeholder(type, returned);
    return analysis_result::well_formed;
}

/* [dcl.spec.auto]/3: "If the declared return type of the function
   contains a placeholder type, the return type of the function is deduced
   from non-discarded return statements, if any, in the body of the
   function" */
void semantic_analysis::begin_return_deduction(qualified_type returns)
{
    function_state.declared_returns = returns;
    function_state.deducing = contains_placeholder(returns);
    function_state.deduced = false;
}

/* [dcl.spec.auto]/9: "If a function with a declared return type that uses
   a placeholder type has no non-discarded return statements, the return
   type is deduced as though from a return statement with no operand at the
   closing brace of the function body." */
analysis_result semantic_analysis::finish_return_deduction(
    SyntaxRef definition, analysis_result result, qualified_type &returns)
{
    if (function_state.deducing && !function_state.deduced &&
        result == analysis_result::well_formed)
        result = deduce_return(definition, none_value, false);
    function_state.deducing = false;
    returns = function_state.returns;
    return result;
}

} // namespace cplusplus
