/*
 * jump-statement.cpp: [stmt.jump] Jump statements, with [stmt.break],
 * [stmt.cont], [stmt.return] and [stmt.goto].
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 *
 * coroutine-return-statement is coroutine-return-statement.cpp's.
 */
#include "frontend/cplusplus/sema.h"
#include "ambiguity-resolution.h"

namespace cplusplus
{

node_index parser::jump_statement()
{
    size_t mark = begin_node();
    token_index first = position;
    standard_keyword k = keyword_of(peek());
    add_token();
    if (k == standard_keyword::return_ &&
        !at(preprocessing_op_or_punc::SEMICOLON)) {
        /* expr-or-braced-init-list ([dcl.init]) */
        if (at(preprocessing_op_or_punc::LEFT_BRACE)) {
            if (list_initialization_missing())
                return 0;
            braced_init_list();
        } else {
            expression();
        }
        if (failed())
            return 0;
    } else if (k == standard_keyword::goto_) {
        if (at(preprocessing_op_or_punc::STAR)) {
            /* [ext:gnu_labels_as_values] */
            if (tokens.files.behavior.has(extension::gnu_labels_as_values))
                return gnu_computed_goto(mark, first);
            return beyond_this_step();
        }
        if (!at_identifier())
            return expected("an identifier after goto", "stmt.goto");
        add_token();
    }
    if (!accept(preprocessing_op_or_punc::SEMICOLON))
        return expected("';' after the jump-statement", "stmt.jump");
    return finish_node(syntax_kind::jump_statement, mark, first);
}

/* ---- semantic analysis ---------------------------------------------- */

/*
 * [stmt.jump]/1:
 *
 *     jump-statement:
 *         break ;
 *         continue ;
 *         return expr-or-braced-init-list_opt ;
 *         coroutine-return-statement
 *         goto identifier ;
 */
analysis_result semantic_analysis::jump_statement(JumpStatement n,
                                                  uint32_t &built)
{
    if (!n.size() || !n[0].is_token())
        return not_supported_because(n, "stmt.jump",
                                     "a jump statement with no keyword");
    token_index at = n[0].token();
    switch (syntax_parser.keyword_of(tokens[at])) {
    case standard_keyword::break_:
        /* [stmt.break]/1: "The break statement shall occur only in an
           iteration-statement or a switch statement" */
        if (!function_state.breakable)
            return ill_formed(n,
                              "the break statement shall occur only in an "
                              "iteration-statement or a switch statement",
                              "stmt.break");
        built = statement_node(semantic_kind::break_statement, at);
        return analysis_result::well_formed;
    case standard_keyword::continue_:
        /* [stmt.cont]/1: "The continue statement shall occur only in an
           iteration-statement" */
        if (!function_state.loops)
            return ill_formed(n,
                              "the continue statement shall occur only in an "
                              "iteration-statement",
                              "stmt.cont");
        built = statement_node(semantic_kind::continue_statement, at);
        return analysis_result::well_formed;
    case standard_keyword::goto_: {
        if (n.size() != 3 || !n[1].is_identifier())
            /* GNU's computed goto */
            return not_supported_because(n, "stmt.goto",
                                         "a goto that is not to an identifier");
        goto_record g;
        g.name = tokens.identifier(n[1].token());
        g.point.scope = current_scope;
        g.point.at = n[0].token();
        g.point.region = jump_region;
        g.node = n;
        function_state.gotos.append(g);
        built = statement_node(semantic_kind::goto_statement, at);
        semantics[built].value = g.name;
        return analysis_result::well_formed;
    }
    case standard_keyword::return_: {
        uint32_t operand = 0;
        analysis_result r = return_statement(n, operand);
        built = statement_node(semantic_kind::return_statement, at, operand);
        return r;
    }
    default:
        return not_supported_because(n, "stmt.jump",
                                     "a jump keyword with no rules");
    }
}

/*
 * [stmt.return]/2: "A return statement with no operand shall be used only
 * in a function whose return type is cv void, a constructor, or a
 * destructor.  A return statement with an operand of type void shall be
 * used only in a function whose return type is cv void.  A return statement
 * with any other operand shall be used only in a function whose return type
 * is not cv void; the return statement initializes the glvalue result or
 * prvalue result object of the (explicit or implicit) function call by
 * copy-initialization from the operand."  clang's -Wreturn-mismatch for
 * the first and the last, an error by default.
 */
analysis_result semantic_analysis::return_statement(SyntaxRef n,
                                                    uint32_t &operand_node)
{
    if (function_state.returns_argument_dependent)
        argument_named = true;
    /* [except.handle]/13: "If a return statement appears in a handler of the function-try-block of a
       constructor, the program is ill-formed" */
    if (function_state.constructor_handler)
        return ill_formed(n,
                          "a return statement shall not appear in a handler "
                          "of the function-try-block of a constructor",
                          "except.handle");
    qualified_type returns = function_state.returns;
    bool returns_void = fundamental_of(returns) == fundamental_type::void_;
    /* [stmt.if]/2, [dcl.spec.auto]: a discarded return statement neither
       deduces nor, where the type is not deduced yet, is checked against
       it */
    if (function_state.deducing && function_state.discarded) {
        expression_meaning dropped;
        if (n.size() != 3 || n[1].is(syntax_kind::braced_init_list))
            return analysis_result::well_formed;
        return expression(n[1], dropped);
    }
    if (function_state.deducing && n.size() == 2) {
        /* [dcl.type.auto.deduct]/2: "If the return statement has no
           operand, then E is void()" */
        VTRY(r, deduce_return(n, none_value, false));
        returns_void = true;
    }
    if (function_state.deducing && n.size() == 3 &&
        n[1].is(syntax_kind::braced_init_list))
        /* [dcl.type.auto.deduct]/3 */
        return ill_formed(n,
                          "if the deduction is for a return statement and E "
                          "is a braced-init-list, the program is ill-formed",
                          "dcl.type.auto.deduct");
    if (n.size() == 2) {
        if (returns_void)
            return analysis_result::well_formed;
        return extension_used(diagnostic_id::sema_return_without_value,
                              n[0].token());
    }
    if (n.size() != 3)
        return not_supported_because(n, "stmt.return",
                                     "a return statement of unexpected shape");
    SyntaxElement operand = n[1];
    initialized_value result;
    if (operand.is(syntax_kind::braced_init_list)) {
        if (returns_void)
            return ill_formed(n,
                              "a return statement with any other operand "
                              "shall be used only in a function whose return "
                              "type is not cv void",
                              "stmt.return");
        qualified_type type = returns;
        analysis_result r = list_initialization(operand, type, false, result);
        operand_node = result.node;
        return r;
    }
    /* [class.copy.elision]/3: "An implicitly movable entity is a variable
       of automatic storage duration that is either a non-volatile object
       or an rvalue reference to a non-volatile object type."  Returned by
       name it is an xvalue in C++23 and is first tried as an rvalue in
       C++11 to C++20; for a reference result that decides whether the
       initialization is well-formed, which analysis does not follow */
    expression_meaning m;
    bool decltype_auto = false;
    if (function_state.deducing &&
        contains_placeholder(function_state.declared_returns, decltype_auto) &&
        decltype_auto && !operand.is_token() && implicitly_movable(operand))
        /* decltype(auto) of a parenthesized implicitly movable entity: an
           xvalue in C++23 (P2266R3), so decltype((x)) is T&&; an
           unparenthesized name yields its declared type ([dcl.type.decltype]
           /1.3) whatever its category */
        return not_supported_because(
            n, "class.copy.elision",
            "decltype(auto) returning a parenthesized movable entity");
    if (function_state.deducing) {
        analysis_result r = expression(operand, m);
        if (r == analysis_result::well_formed)
            VTRY_SET(r, deduce_return(n, m, names_entity(operand)));
        returns = function_state.returns;
        returns_void = fundamental_of(returns) == fundamental_type::void_;
    }
    /* [stmt.return]/2: "the destructor for the returned object is
       potentially invoked ([class.dtor], [except.ctor])": a private or
       protected one is named from the function, even when copy elision
       leaves it uncalled */
    if (is_class_type(returns)) {
        entity_index record = type_table[returns.unqualified()].entity;
        if (is_class_entity(record) && require_complete(returns) &&
            entity_table[record].details().destructor &&
            !accessible(entity_table[record].details().destructor))
            return ill_formed(n,
                              "the destructor for the returned object is "
                              "potentially invoked and it is private or "
                              "protected",
                              "stmt.return");
    }
    type_kind result_kind = type_table[returns.unqualified()].kind;
    entity_index movable = implicitly_movable(operand);
    bool reference_result = result_kind == type_kind::lvalue_reference ||
                            result_kind == type_kind::rvalue_reference;
    /* a dependent reference type is bound when instantiated, and clang
       accepts an instantiation of a forwarding function (std::move) in the
       old modes that a plain function is refused in: not analysed */
    if (movable && reference_result &&
        (instantiating || entity_table[function_state.function].instantiation ||
         depends_on_template_parameter(returns) ||
         depends_on_template_parameter(entity_table[movable].type)))
        return not_supported_because(
            n, "class.copy.elision",
            "an implicit move into a dependent or instantiated reference");
    /* [over.over]/1: "the return value of a function" */
    analysis_result r = analysis_result::well_formed;
    if (!function_state.deducing)
        VTRY_SET(r, target_expression(operand, returns, m));
    const struct type &object = type_table[m.type.unqualified()];
    /* [ext.clang] before C++11, where an rvalue reference is an extension,
       clang's rvalue treatment of a returned name follows neither C++03
       nor C++11 exactly: not analysed where a class involved takes an
       rvalue (a move constructor, or a constructor template) */
    if (movable && object.kind == type_kind::class_type &&
        !tokens.files.behavior.has(language_feature::rvalue_references)) {
        auto takes_rvalue = [&](entity_index c) {
            owned_array<entity_index> classes;
            subobject_classes(c, classes);
            classes.append(c);
            for (entity_index k : classes) {
                if (entity_table[k].defaulted_move_constructor ||
                    entity_table[k].details().constructor_templates)
                    return true;
                /* a constructor whose first parameter is an rvalue
                   reference, the move constructor or another */
                for (entity_index f =
                         entity_table[k].details().first_constructor;
                     f; f = entity_table[f].details().next_constructor) {
                    auto p = type_table.parameters(
                        entity_table[f].type.unqualified());
                    if (p.size() && type_table[p[0].unqualified()].kind ==
                                        type_kind::rvalue_reference)
                        return true;
                }
            }
            return false;
        };
        if (takes_rvalue(object.entity) ||
            (result_kind == type_kind::class_type &&
             takes_rvalue(type_table[returns.unqualified()].entity)))
            return not_supported_because(
                n, "ext.clang",
                "an implicit move before C++11 of a class that takes an "
                "rvalue");
    }
    if (movable && reference_result) {
        /* [class.copy.elision]/3 (C++23, P2266R3): the name of an implicitly
           movable entity is an xvalue, whatever the result's type: a
           reference to it binds as to any xvalue.  Before C++23 it is the
           lvalue it names (the rvalue treatment chooses a constructor, and
           a reference has none).  C++23's feature set is that of
           multidimensional_subscript */
        if (tokens.files.behavior.has(
                language_feature::multidimensional_subscript) &&
            m.category == value_category::lvalue)
            m.category = value_category::xvalue;
    } else if (movable && m.category == value_category::lvalue &&
               object.kind == type_kind::class_type &&
               result_kind == type_kind::class_type &&
               tokens.files.behavior.has(language_feature::rvalue_references) &&
               m.type.unqualified() != returns.unqualified()) {
        VTRY_SET(r, move_to_other_class(n, m, returns));
    } else if (movable && m.category == value_category::lvalue &&
               object.kind == type_kind::class_type &&
               (declares_move_constructor(object.entity) ||
                /* (X(X&&) = default: no entity when trivial) */
                entity_table[object.entity].defaulted_move_constructor ||
                /* ... or, where the copy constructor is deleted, a
                   constructor template may take the rvalue (X(Y<U>&&) with
                   U such that Y<U> is X); the lvalue could only choose the
                   deleted one */
                template_beside_deleted_copy(object.entity))) {
        /* the first overload resolution, as an rvalue, finds the move
           constructor viable: it is chosen ([over.ics.rank]/3.2.3), deleted
           or not.  (Another class result is move_to_other_class's; a
           result that is no class, by a conversion function, is not
           analysed) */
        if (m.type.unqualified() == returns.unqualified())
            m.category = value_category::xvalue;
        else if (!conversion_ignores_value_category(object.entity))
            return not_supported_because(
                n, "class.copy.elision",
                "an implicit move that converts to another type");
    } else if (movable && m.category == value_category::lvalue &&
               object.kind == type_kind::class_type &&
               tokens.files.behavior.has(language_feature::rvalue_references) &&
               !copies_bytes(object.entity) &&
               !declares_copy_constructor(object.entity) &&
               !entity_table[object.entity].defaulted_copy_constructor &&
               !entity_table[object.entity].details().user_copy_assignments &&
               !entity_table[object.entity].defaulted_copy_assignment &&
               !declares_move_assignment(object.entity) &&
               !(entity_table[object.entity].details().destructor &&
                 !entity_table[entity_table[object.entity].details().destructor]
                      .implicit)) {
        /* [class.copy.elision]/3, [class.copy.ctor]/8: an implicitly-declared
           move constructor is selected for an xvalue of the same class type. */
        if (m.type.unqualified() == returns.unqualified())
            m.category = value_category::xvalue;
        else if (!conversion_ignores_value_category(object.entity))
            return not_supported_because(
                n, "class.copy.elision",
                "an implicit move with an implicit move constructor");
    }
    /* a void operand, or (an extension) one in a function returning void,
       is evaluated and discarded */
    operand_node = m.node;
    bool void_operand = m.category == value_category::prvalue &&
                        fundamental_of(m.type) == fundamental_type::void_;
    if (returns_void) {
        if (void_operand)
            return analysis_result::well_formed;
        return extension_used(diagnostic_id::sema_return_with_value,
                              n[0].token());
    }
    if (void_operand)
        return ill_formed(n,
                          "a return statement with an operand of type void "
                          "shall be used only in a function whose return "
                          "type is cv void",
                          "stmt.return");
    r = initialize_with(n, m, returns, false, false).into(result);
    operand_node = result.node;
    return r;
}

bool semantic_analysis::template_beside_deleted_copy(entity_index c) const
{
    const entity &x = entity_table[c];
    if (!x.details().constructor_template && !x.details().constructor_templates)
        return false;
    for (entity_index k = x.details().first_constructor; k;
         k = entity_table[k].details().next_constructor)
        if (entity_table[k].deleted && copy_or_move_constructor(c, k))
            return true;
    return false;
}

/*
 * [class.copy.elision]/3: "overload resolution to select the constructor
 * for the copy ... is first performed as if the expression or operand were
 * an rvalue.  If the first overload resolution fails or was not performed,
 * overload resolution is performed again, considering the expression or
 * operand as an lvalue."  For a returned entity of another class than the
 * result's, in every mode before C++23 as clang applies it ([impl.clang]
 * P1825R0 as a defect report): m becomes an xvalue where the conversion
 * from the rvalue exists, a deleted or ambiguous one included.  C++23's
 * operand is an xvalue and has no second resolution (P2266R3).
 */
analysis_result semantic_analysis::move_to_other_class(SyntaxRef n,
                                                       expression_meaning &m,
                                                       qualified_type returns)
{
    expression_meaning rvalue = m;
    rvalue.category = value_category::xvalue;
    if (!tokens.files.behavior.has(
            language_feature::multidimensional_subscript)) {
        conversion_sequence first =
            implicit_conversion_sequence(rvalue, returns, true);
        if (first.kind == conversion_sequence::form::bad)
            return analysis_result::well_formed;
        if (first.kind == conversion_sequence::form::unknown)
            return not_supported_because(
                n, "class.copy.elision",
                "an implicit move whose first overload resolution is unknown");
    }
    m = rvalue;
    return analysis_result::well_formed;
}

/*
 * [class.copy.elision]/3: "An implicitly movable entity is a variable of
 * automatic storage duration that is either a non-volatile object or an
 * rvalue reference to a non-volatile object type."  The entity an operand
 * names by an id-expression (in parentheses or not), or none.
 */
entity_index semantic_analysis::implicitly_movable(SyntaxElement operand)
{
    SyntaxElement named = operand;
    while (!named.is_token() && named.is(syntax_kind::primary_expression) &&
           named.size() == 3)
        named = named[1];
    if (!named.is_token() ||
        tokens[named.token()].kind != token_kind::identifier)
        return 0;
    entity_index e = lookup(tokens.identifier(named.token()));
    if (!e || !entity_table[e].automatic)
        return 0;
    /* [class.copy.elision]/3: the variable must be declared in the
       innermost function or lambda. A captured local belongs to the
       enclosing function. */
    entity_index owner = entity_table[e].enclosing;
    while (owner && entity_table[owner].kind != entity_kind::function)
        owner = entity_table[owner].enclosing;
    if (owner != function_state.function)
        return 0;
    qualified_type t = entity_table[e].type;
    const struct type &k = type_table[t.unqualified()];
    if (k.kind == type_kind::lvalue_reference)
        return 0;
    if (k.kind == type_kind::rvalue_reference)
        t = k.operand;
    if (t.cv() & cv_volatile)
        return 0;
    return e;
}

} // namespace cplusplus
