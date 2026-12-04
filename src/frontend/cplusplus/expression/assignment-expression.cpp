/*
 * assignment-expression.cpp: [expr.ass] Assignment and compound assignment
 * operators, with [expr.cond] Conditional operator, whose production is the
 * other half of assignment-expression.
 *
 *     assignment-expression:
 *         conditional-expression
 *         yield-expression
 *         throw-expression
 *         logical-or-expression assignment-operator initializer-clause
 *
 *     assignment-operator: one of
 *         = *= /= %= += -= >>= <<= &= ^= |=
 */
#include "../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"
#include "frontend/cplusplus/sema/enum.h"

namespace cplusplus
{

/*
 * [expr.cond]:
 *
 *     conditional-expression:
 *         logical-or-expression
 *         logical-or-expression ? expression : assignment-expression
 *
 * [expr.cond]/1: "Conditional expressions group right-to-left": the third
 * operand is an assignment-expression, which a conditional-expression is.
 * *conditional says which alternative matched.
 */
node_index parser::conditional_expression(optional<bool &> conditional)
{
    size_t mark = begin_node();
    token_index first = position;
    if (conditional)
        conditional.value() = false;
    node_index n = binary_expression(0);
    if (failed())
        return 0;
    if (!at(preprocessing_op_or_punc::QUESTION))
        return n;
    add_token();
    if (at(preprocessing_op_or_punc::COLON)) {
        /* [ext:gnu_conditional_omitted] a ? : c */
        if (tokens.files.behavior.has(extension::gnu_conditional_omitted))
            return gnu_conditional_omitted(mark, first, conditional);
        return beyond_this_step();
    }
    expression();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::COLON))
        return expected("':' of the conditional-expression", "expr.cond");
    assignment_expression();
    if (failed())
        return 0;
    if (conditional)
        conditional.value() = true;
    return finish_node(syntax_kind::conditional_expression, mark, first);
}

/*
 * [expr.ass]/1: "The assignment operator (=) and the compound assignment
 * operators all group right-to-left": the right operand is an
 * initializer-clause, an assignment-expression or a braced-init-list.  The
 * left operand is a logical-or-expression, so a conditional-expression
 * with a '?' is not followed by an assignment-operator.
 *
 * Its other alternatives, yield-expression and throw-expression, are
 * yield-expression.cpp's and throw-expression.cpp's.
 */
node_index parser::assignment_expression()
{
    nesting_level level(*this);
    if (!nesting_within_limit("an expression nested no deeper than this "
                              "implementation's limit"))
        return 0;
    if (at(standard_keyword::throw_))
        return throw_expression();
    if (at(standard_keyword::co_yield_))
        return yield_expression();
    size_t mark = begin_node();
    token_index first = position;
    bool conditional = false;
    node_index n = conditional_expression(conditional);
    if (failed())
        return 0;
    if (conditional || !is_assignment_operator(peek()))
        return n;
    add_token();
    if (list_initialization_missing())
        return 0;
    initializer_clause();
    if (failed())
        return 0;
    return finish_node(syntax_kind::assignment_expression, mark, first);
}

/* ---- semantic analysis ---------------------------------------------- */

/*
 * [expr.ass]/1: "The assignment operator (=) and the compound assignment
 * operators all group right-to-left.  All require a modifiable lvalue as
 * their left operand; their result is an lvalue referring to the left
 * operand."  The left operand is modified: no constant expression here
 * ([expr.const]/5.16).
 */
analysis_result semantic_analysis::assignment(SyntaxRef n,
                                              expression_meaning &m)
{
    if (n.size() != 3 || !n[1].is_token())
        return not_supported_because(
            n, "expr.ass",
            "an assignment not made of two operands and an operator");
    preprocessing_op_or_punc op =
        preprocessing_op_or_punc_primary(tokens[n[1].token()].op_or_punc);
    expression_meaning left, right;
    /* [ext:clang_atomic] an atomic object is assigned (written with one
       atomic store or read-modify-write, C's code generator) */
    atomic_object_operand = true;
    analysis_result r = expression(n[0], left);
    if (r != analysis_result::well_formed)
        return r;
    if (n[2].is(syntax_kind::braced_init_list)) {
        /* [expr.ass]/8: a braced-init-list on the right of '=' initializes a
           temporary of the left operand's type, which is then assigned; of a
           class it is the argument of the operator function, compound ones
           too (Example 1: z += {1, 2} is z.operator+=({1, 2});
           [impl.clang] a non-member operator+= takes it as well) */
        if (op != preprocessing_op_or_punc::EQUAL &&
            type_table[left.type.unqualified()].kind == type_kind::class_type)
            return braced_assignment(n, op, left, m);
        if (type_table[left.type.unqualified()].kind == type_kind::class_type) {
            /* [expr.ass]/8: x = {...} means x.operator=({...}) of a class:
               its operator= functions take the list, the left operand's
               own type only when they are its copy or move assignment
               operators ([over.ics.list]/9, [over.ics.rank]/3.2.3: the
               temporary is a prvalue, so the rvalue reference binds better
               than a const lvalue reference) */
            entity_index c = type_table[left.type.unqualified()].entity;
            lookup_result found =
                lookup_qualified(c, operator_name(op), lookup_filter::any);
            /* [temp.deduct.call]/1: an operator= template (hwy::Span's
               operator=(std::initializer_list<const T2>)) deduces from
               the list; with the implicit copy and move assignment
               operators the candidates overloaded_operator finds */
            if (found.unknown && !found.ambiguous && found.unknown_entity &&
                member_templates_of(found.unknown_entity))
                return braced_assignment(n, op, left, m);
            if (found.entity && !found.ambiguous && !found.unknown) {
                owned_array<entity_index> candidates;
                overload_set(found.entity, candidates);
                /* the implicit and defaulted ones are candidates with
                   no entity: overload resolution decides them, or says
                   it cannot (class.copy.assign) */
                for (entity_index f : candidates)
                    if (!copy_assignment_operator(f, c) &&
                        !move_assignment_operator(f, c))
                        return braced_assignment(n, op, left, m);
            }
        }
        /* [impl.clang] a scalar's E1 op= {v} is E1 op= T{v}, T the left
           operand's type */
        right.type = qualified_type::make(left.type.unqualified(), cv_none);
        initialized_value value;
        VTRY_SET(r, list_initialization(n[2], right.type, false, value));
        right.category = value_category::prvalue;
        right.node = value.node;
        return assignment_of(n, n[1].token(), op, n[0], n[2], left, right, m);
    }
    /* [over.over]/1: "the left side of an assignment" */
    if (op == preprocessing_op_or_punc::EQUAL)
        r = target_expression(n[2], left.type, right);
    else
        VTRY_SET(r, expression(n[2], right));
    if (r != analysis_result::well_formed)
        return r;
    return assignment_of(n, n[1].token(), op, n[0], n[2], left, right, m);
}

/* [expr.ass]/8: x = {v} of a class means x.operator=({v}), x op= {v}
   x.operator op=({v}): the operator functions are the candidates and the list is the argument, which
   initializes the chosen one's parameter ([over.ics.list]) */
analysis_result
semantic_analysis::braced_assignment(SyntaxRef n, preprocessing_op_or_punc op,
                                     expression_meaning &left,
                                     expression_meaning &m)
{
    owned_array<SyntaxElement> syntax;
    owned_array<expression_meaning> operands;
    syntax.append(n[0]);
    operands.append(left);
    syntax.append(n[2]);
    operands.append(expression_meaning());
    bool handled = false;
    analysis_result r = overloaded_operator(n, n[1].token(), op, false, syntax,
                                            operands, handled, m);
    if (r != analysis_result::well_formed || handled)
        return r;
    /* [over.match.oper]/9: a class has no built-in compound assignment */
    if (op != preprocessing_op_or_punc::EQUAL)
        return ill_formed(n,
                          "no operator function for a compound assignment to "
                          "a class",
                          "over.match.oper");
    /* [expr.ass]/8: x = {v} is x.operator=({v}); no declared operator= takes
       the list, so the implicit copy or move assignment operator does, its
       parameter initialized from the list ([over.ics.list]/7, a constructor
       of the class): the temporary the list initializes is assigned */
    expression_meaning right;
    right.type = qualified_type::make(left.type.unqualified(), cv_none);
    initialized_value value;
    VTRY(listed, list_initialization(n[2], right.type, false, value));
    right.category = value_category::prvalue;
    right.node = value.node;
    return assignment_of(n, n[1].token(), op, n[0], n[2], left, right, m);
}

/* [expr.ass] of the analysed operands: the operator function the overload
   rules select, or the built-in assignment (the traits ask it of declval
   operands too) */
analysis_result semantic_analysis::assignment_of(
    SyntaxRef n, token_index at, preprocessing_op_or_punc op,
    SyntaxElement left_syntax, SyntaxElement right_syntax,
    expression_meaning &left, expression_meaning &right, expression_meaning &m)
{
    analysis_result r = analysis_result::well_formed;
    /* [over.match.oper]/2: an operand of class or enumeration type */
    bool handled = false;
    r = binary_operator_function(n, at, op, left_syntax, left, right_syntax,
                                 right, handled, m);
    if (r != analysis_result::well_formed || handled)
        return r;
    /* [ext:clang_atomic] an atomic object is assigned a value of its value
       type */
    qualified_type assigned_type = left.type;
    if (type_index value = atomic_value_type(left.type))
        assigned_type = qualified_type::make(value, left.type.cv());
    const struct type record = type_table[assigned_type.unqualified()];
    if (record.kind == type_kind::class_type)
        return class_assignment(n, op, left, right, m);
    if (record.kind != type_kind::fundamental &&
        record.kind != type_kind::pointer &&
        !(record.kind == type_kind::pointer_to_member &&
          op == preprocessing_op_or_punc::EQUAL) &&
        !is_vector_kind(record.kind) &&
        !(record.kind == type_kind::enumeration &&
          enumeration_of(assigned_type)))
        return not_supported_because(
            n, "expr.ass",
            "an assignment to a left operand of an unhandled type");
    /* [basic.lval]/10: "An lvalue is modifiable unless its type is
       const-qualified or is a function type." */
    if (left.category != value_category::lvalue || (left.type.cv() & cv_const))
        return ill_formed(n,
                          "the assignment operators require a modifiable "
                          "lvalue as their left operand",
                          "expr.ass");
    qualified_type target =
        qualified_type::make(assigned_type.unqualified(), cv_none);
    if (op == preprocessing_op_or_punc::EQUAL &&
        type_table[right.type.unqualified()].kind == type_kind::class_type) {
        VTRY(conversion,
             conversion_function_call(n, right, target, false).result());
    }
    VTRY_SET(r, operand_value(n, right));
    /* E1 op= E2: the type E1 op E2 is computed in */
    qualified_type computation = target;
    if (op == preprocessing_op_or_punc::EQUAL) {
        /* [expr.ass]/3: "If the right operand is an expression, it is
           implicitly converted to the cv-unqualified type of the left
           operand." */
        VTRY_SET(r, implicit_conversion(n, right, target, false));
    } else {
        /* [expr.ass]/6: "The behavior of an expression of the form E1 op= E2
           is equivalent to E1 = E1 op E2 except that E1 is evaluated only
           once. ... For += and -=, E1 shall either have arithmetic type or
           be a pointer to a possibly cv-qualified completely-defined object
           type.  In all other cases, E1 shall have arithmetic type." */
        preprocessing_op_or_punc arithmetic_op =
            compound_assignment_operator(op);
        if (arithmetic_op == preprocessing_op_or_punc::count)
            return not_supported_because(
                n, "expr.ass", "an unrecognised compound assignment operator");
        bool additive = arithmetic_op == preprocessing_op_or_punc::PLUS ||
                        arithmetic_op == preprocessing_op_or_punc::MINUS;
        /* [expr.ass]/6: "E1 shall have arithmetic type": an enumeration
           has none */
        if (record.kind == type_kind::enumeration)
            return ill_formed(n,
                              "in all cases other than += and -=, E1 shall "
                              "have arithmetic type",
                              "expr.ass");
        promote_enumeration(right);
        if (is_pointer(assigned_type)) {
            if (!additive)
                return ill_formed(n,
                                  "in all cases other than += and -=, E1 "
                                  "shall have arithmetic type",
                                  "expr.ass");
            if (!is_object_pointer(assigned_type) ||
                !size_of_type(type_table[assigned_type.unqualified()].operand))
                return not_supported_because(
                    n, "expr.ass",
                    "a compound assignment to a pointer without a sized object "
                    "type");
            if (!is_integral(right.type)) {
                if (fundamental_of(right.type) == fundamental_type::none &&
                    !is_pointer(right.type))
                    return not_supported_because(
                        n, "expr.ass",
                        "a pointer += or -= with a right operand of an "
                        "unhandled type");
                return ill_formed(n,
                                  "for += and -= of a pointer, E2 shall have "
                                  "integral or unscoped enumeration type",
                                  "expr.add");
            }
        } else {
            expression_meaning value = left, result;
            r = operand_value(n, value);
            if (r == analysis_result::well_formed &&
                is_vector_kind(record.kind)) {
                /* [ext:gnu_vector_size] E1 = E1 op E2 lane by lane;
                   [ext:clang_ext_vector_type] a compatible E2 counts as
                   E1's type, which the result has */
                if (vectors_compatible(value.type, right.type))
                    right.type = value.type;
                r = vector_binary(n, at, arithmetic_op, value, right, result);
            } else if (r == analysis_result::well_formed)
                r = arithmetic(n, arithmetic_op, value, right, result);
            computation = result.type;
            if (r == analysis_result::well_formed)
                VTRY_SET(r, implicit_conversion(n, result, target, false));
        }
    }
    uint32_t assigned = left.node;
    m = left;
    m.evaluation = constness::not_constant;
    m.entity = 0;
    m.beyond_integral_constant = true;
    m.node = expression_node(semantic_kind::assignment, m, at, assigned,
                             right.node, static_cast<uint8_t>(op));
    semantics[m.node].computation = computation;
    return analysis_result::well_formed;
}

/*
 * [expr.ass]/4: "If the left operand is of class type, the class shall be
 * complete.  Assignment to objects of a class is defined by the copy/move
 * assignment operator ([class.copy.assign], [over.ass])."  The
 * implicitly-declared copy assignment operator ([class.copy.assign]/2) of
 * the classes analysis has is trivial ([class.copy.assign]/9): it copies
 * the object representation; /7: it is defined as deleted if the class has
 * "a non-static data member of const non-class type (or array thereof)".
 * Its result is the left operand, an lvalue ([class.copy.assign]/12:
 * "returns an lvalue reference to the object assigned to").
 */
analysis_result semantic_analysis::class_assignment(SyntaxRef n,
                                                    preprocessing_op_or_punc op,
                                                    expression_meaning &left,
                                                    expression_meaning &right,
                                                    expression_meaning &m)
{
    /* [over.match.oper]/3.3, /4: no operator function was viable, and no
       built-in candidate takes a class left operand (no temporary and no
       user-defined conversion is applied to it): ill-formed */
    if (op != preprocessing_op_or_punc::EQUAL)
        return ill_formed(n,
                          "no operator function for a compound assignment to "
                          "a class",
                          "over.match.oper");
    entity_index c = type_table[left.type.unqualified()].entity;
    if (entity_table[c].kind != entity_kind::class_type)
        return not_supported_because(
            n, "class.pre",
            "an assignment to a class type whose entity is not a class");
    require_complete(c);
    if (!entity_table[c].details().size)
        return ill_formed(n,
                          "if the left operand is of class type, the class "
                          "shall be complete",
                          "expr.ass");
    /* [class.copy.assign]/1: the copy assignment operator's parameter is
       "X, const X&, ..." and the move's "X&&": a right operand of another
       type is converted to the class ([over.match.oper]/3.3 with
       [over.best.ics]) by a converting constructor or conversion function
       ([over.ics.user]; an explicit constructor does not take part), or is
       an object of a derived class, bound to the base's parameter
       ([over.best.ics]/6); the temporary is assigned, which for the
       bitwise-assigned classes below has the effect of the selected
       operator.  A class with a user-declared assignment operator is
       binary_operator_function's. */
    if (right.type.unqualified() != left.type.unqualified()) {
        qualified_type own_parameter = qualified_type::make(
            type_table.lvalue_reference_to(
                qualified_type::make(left.type.unqualified(), cv_const)),
            cv_none);
        /* [namespace.udecl]/4, [over.match.funcs]/4: operator= a
           using-declaration brought in from a base class is a candidate,
           its implicit object parameter bound to c by a derived-to-base
           conversion: the base subobject is assigned where the right
           operand does not convert to c but does to the base's parameter */
        if (implicit_conversion_sequence(right, own_parameter, true).kind ==
            conversion_sequence::form::bad)
            for (const UsingAssignment &u : using_assignments) {
                entity_index base = u.Base;
                if (u.Derived != c || !assigned_bitwise(base))
                    continue;
                bool ambiguous_base = false;
                if (!base_step(c, base, ambiguous_base) || ambiguous_base)
                    continue;
                qualified_type base_parameter = qualified_type::make(
                    type_table.lvalue_reference_to(qualified_type::make(
                        entity_table[base].type.unqualified(), cv_const)),
                    cv_none);
                if (implicit_conversion_sequence(right, base_parameter, true)
                        .kind == conversion_sequence::form::bad)
                    continue;
                VTRY(r, to_base(n.first_token(), base, left));
                return class_assignment(n, op, left, right, m);
            }
        if (!assigned_bitwise(c)) {
            /* [over.match.viable]/4: the implicitly-declared X&
               operator=(const X&) and operator=(X&&), the only candidates
               ([over.match.oper]/3.3: no built-in one takes a class left
               operand), are not viable when the right operand has no
               implicit conversion sequence to X ([over.best.ics]); with
               none viable the expression is ill-formed ([over.match]/3) */
            qualified_type parameter = qualified_type::make(
                type_table.lvalue_reference_to(
                    qualified_type::make(left.type.unqualified(), cv_const)),
                cv_none);
            conversion_sequence s =
                implicit_conversion_sequence(right, parameter, true);
            if (s.kind == conversion_sequence::form::bad)
                return ill_formed(n,
                                  "overload resolution fails when there is "
                                  "no viable function, and the invocation is "
                                  "ill-formed",
                                  "over.match");
            return not_supported_because(n, "over.match.oper",
                                         "an assignment from another type to a "
                                         "class not assigned bytewise");
        }
        VTRY_VALUE(converted,
                   initialize_with(
                       n, right,
                       qualified_type::make(left.type.unqualified(), cv_none),
                       false, false));
        right.type = qualified_type::make(left.type.unqualified(), cv_none);
        right.category = value_category::prvalue;
        right.node = converted.node;
    }
    /* [class.copy.assign]/2: the implicit operators take const X& and
       X&&, which bind no volatile X ([dcl.init.ref]/5) */
    if (right.type.cv() & cv_volatile)
        return ill_formed(n,
                          "overload resolution fails when there is no viable "
                          "function, and the invocation is ill-formed",
                          "over.match");
    /* [class.copy.assign]/12, [over.ics.rank]/3.2.3: the implicit move
       assignment moves each subobject from an xvalue, which a subobject
       class's operator= template taking U&& binds better than its
       defaulted copy: an operator function, not followed */
    if (right.category != value_category::lvalue &&
        !(right.type.cv() & cv_const) && subobject_moved_by_template(c))
        return not_supported_because(
            n, "class.copy.assign",
            "an implicit move assignment whose subobject is moved by an "
            "operator= template");
    /* [class.copy.assign]/7.2: a const non-static data member of a class
       (or of a subobject's class) defines the implicit operator deleted */
    /* [over.ics.rank]/3.2.3: an rvalue is assigned by a defaulted move
       assignment operator, whatever became of the copy */
    bool by_move = right.category != value_category::lvalue &&
                   !(right.type.cv() & cv_const) &&
                   entity_table[c].defaulted_move_assignment;
    if ((!by_move && copy_assignment_deleted(c)) || bytewise_const_member(c)) {
        /* [impl.clang] -fms-compatibility keeps the copy assignment
           operator beside a user-declared move constructor */
        if (tokens.files.behavior.microsoft_compatibility)
            return not_supported_because(
                n, "class.copy.assign",
                "a deleted copy assignment under Microsoft compatibility");
        return ill_formed(n,
                          "the implicitly-declared copy assignment operator "
                          "is defined as deleted",
                          "class.copy.assign");
    }
    /* [class.copy.assign]/12: the implicitly-defined copy assignment
       operator "performs memberwise copy assignment of its subobjects":
       one that calls an operator function is not analysed */
    /* [class.copy.assign]/2: a user-declared copy assignment operator
       leaves no implicit one, and none declared was viable
       (binary_operator_function): "overload resolution fails when there is
       no viable function" ([over.match]/3) */
    if (!assigned_bitwise(c)) {
        lookup_result declared =
            lookup_qualified(c, operator_name(preprocessing_op_or_punc::EQUAL),
                             lookup_filter::any);
        bool user_declared = false;
        if (!declared.unknown && !declared.ambiguous)
            for (entity_index o = declared.entity; o;
                 o = entity_table[o].details().next_overload)
                if (entity_table[o].kind == entity_kind::function &&
                    !entity_table[o].constraint_unsatisfied &&
                    !entity_table[o].trivial_assignment &&
                    !entity_table[o].deleted && copy_assignment_operator(o, c))
                    user_declared = true;
        if (user_declared && !entity_table[c].defaulted_move_assignment &&
            !entity_table[c].defaulted_move_constructor)
            return ill_formed(n,
                              "overload resolution fails when there is no "
                              "viable function, and the invocation is "
                              "ill-formed",
                              "over.match");
    }
    bool copied = (right.category == value_category::lvalue ||
                   (right.type.cv() & cv_const)) &&
                  copied_bitwise(c);
    if (!unevaluated && !assigned_bitwise(c) && !copied &&
        !(right.category != value_category::lvalue && moved_bitwise(c)))
        return not_supported_because(
            n, "class.copy.assign",
            "an implicit class assignment that calls an operator function");
    /* [over.match.viable]: the implicit object parameter of the copy
       assignment operator, which is not const, binds only to a non-const
       object; an rvalue binds to it too ([over.match.funcs]/5) */
    if (left.type.cv() & cv_const)
        return ill_formed(n,
                          "the copy assignment operator of a class cannot be "
                          "called on a const object",
                          "over.match.viable");
    if (left.type.cv() & cv_volatile)
        return not_supported_because(
            n, "class.copy.assign",
            "a class assignment to a volatile or non-lvalue left operand");
    /* [class.copy.assign]/12 (a member function, [over.match.oper]/3.2),
       [basic.lval]/7: a prvalue left operand (getFlags() = Flags::Err) is
       the object expression of the call: the temporary materialization
       conversion makes it an xvalue, and the operator returns an lvalue:
       the object's address, and the object through it */
    if (left.category == value_category::prvalue) {
        expression_meaning address;
        address.type =
            qualified_type::make(type_table.pointer_to(left.type), cv_none);
        address.category = value_category::prvalue;
        address.evaluation = constness::not_constant;
        address.node = expression_node(semantic_kind::address, address,
                                       n.first_token(), left.node);
        left.category = value_category::lvalue;
        left.evaluation = constness::not_constant;
        left.node = expression_node(semantic_kind::indirection, left,
                                    n.first_token(), address.node);
    }
    if (left.category == value_category::xvalue)
        left.category = value_category::lvalue;
    if (left.category != value_category::lvalue)
        return not_supported_because(
            n, "class.copy.assign",
            "a class assignment to a volatile or non-lvalue left operand");
    VTRY(r, operand_value(n, right));
    uint32_t assigned = left.node;
    m = left;
    m.evaluation = constness::not_constant;
    m.entity = 0;
    m.beyond_integral_constant = true;
    m.node = expression_node(semantic_kind::assignment, m, n.first_token(),
                             assigned, right.node, static_cast<uint8_t>(op));
    semantics[m.node].computation = left.type;
    return analysis_result::well_formed;
}

} // namespace cplusplus
