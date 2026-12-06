/*
 * postfix-expression.cpp: [expr.post] Postfix expressions, with the subclauses
 * that give its alternatives their meaning: [expr.sub], [expr.call],
 * [expr.type.conv], [expr.ref], [expr.post.incr], [expr.dynamic.cast],
 * [expr.typeid], [expr.static.cast], [expr.reinterpret.cast],
 * [expr.const.cast].
 *
 *     postfix-expression:
 *         primary-expression
 *         postfix-expression [ expr-or-braced-init-list ]
 *         postfix-expression ( expression-list_opt )
 *         simple-type-specifier ( expression-list_opt )
 *         typename-specifier ( expression-list_opt )
 *         simple-type-specifier braced-init-list
 *         typename-specifier braced-init-list
 *         postfix-expression . template_opt id-expression
 *         postfix-expression -> template_opt id-expression
 *         postfix-expression ++
 *         postfix-expression --
 *         dynamic_cast < type-id > ( expression )
 *         static_cast < type-id > ( expression )
 *         reinterpret_cast < type-id > ( expression )
 *         const_cast < type-id > ( expression )
 *         typeid ( expression )
 *         typeid ( type-id )
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/builtin-registry.h"

namespace cplusplus
{

/*
 * [expr.post]/1: "Postfix expressions group left-to-right": what begins
 * one (a primary-expression, a type with its initializer, a named cast,
 * typeid) is the operand of the first suffix, and each suffix makes the
 * operand of the next.  With no suffix, the primary-expression passes
 * through.
 *
 * [expr.type.conv]/1: "A simple-type-specifier or typename-specifier
 * followed by a parenthesized optional expression-list or by a
 * braced-init-list (the initializer) constructs a value of the specified
 * type given the initializer."  A name begins this alternative when lookup
 * finds a type; otherwise it is a primary-expression.
 *
 * typename-specifier is P7's, as are the template after . and -> and a
 * member's template-id; a placeholder for a deduced type (auto(x),
 * P0849R8, C++23) is not n4861's.
 */
NodeIndex Parser::postfix_expression()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    NodeIndex n = 0;
    StandardKeyword k = keyword_of(peek());
    bool type = false;
    switch (k) {
    case StandardKeyword::dynamic_cast_:
    case StandardKeyword::static_cast_:
    case StandardKeyword::reinterpret_cast_:
    case StandardKeyword::const_cast_:
        add_token();
        if (!accept(PreprocessingOpOrPunc::LESS))
            return expected("'<' after the cast's keyword", "expr.post");
        {
            FlagSet closing(greater_is_operator, false);
            /* [temp.res]/5: the type-id of a static_cast ... */
            FlagSet only(type_id_only, true);
            type_id();
        }
        if (failed())
            return 0;
        if (!accept_closing_angle())
            return expected("'>' after the type-id", "expr.post");
        if (!accept(PreprocessingOpOrPunc::LEFT_PARENTHESIS))
            return expected("'(' before the cast's operand", "expr.post");
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
            return expected("')' after the cast's operand", "expr.post");
        n = finish_node(SyntaxKind::postfix_expression, mark, first);
        break;
    case StandardKeyword::typeid_:
        add_token();
        if (!at(PreprocessingOpOrPunc::LEFT_PARENTHESIS))
            return expected("'(' after typeid", "expr.typeid");
        /* typeid ( type-id ) when the operand can be one
           ([dcl.ambig.res]/2) */
        if (!parenthesized_type_id(false)) {
            if (failed())
                return 0;
            add_token();
            expression();
            if (failed())
                return 0;
            if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
                return expected("')' after the operand of typeid",
                                "expr.typeid");
        }
        n = finish_node(SyntaxKind::postfix_expression, mark, first);
        break;
    case StandardKeyword::typename_:
        /* [expr.type.conv]: typename-specifier ( expression-list_opt ) or
           braced-init-list */
        typename_specifier();
        type = true;
        break;
    case StandardKeyword::auto_:
        /* P0849R8 (C++23), [expr.type.conv]: auto ( expression-list_opt )
           and auto braced-init-list, a simple-type-specifier that is the
           placeholder; any other use of auto here is not an expression */
        if (!at(PreprocessingOpOrPunc::LEFT_PARENTHESIS, 1) &&
            !at(PreprocessingOpOrPunc::LEFT_BRACE, 1))
            return beyond_this_step();
        add_token();
        type = true;
        break;
    case StandardKeyword::decltype_:
        /* decltype-specifier :: begins a qualified-id */
        if (!at(PreprocessingOpOrPunc::COLON_COLON, group_end(1))) {
            if (at(StandardKeyword::auto_, 2))
                return beyond_this_step(); /* decltype(auto)(x): P0849R8 */
            decltype_specifier();
            type = true;
        }
        break;
    default:
        if (is_simple_type_keyword(k)) {
            add_token();
            type = true;
        } else if (at_identifier() || at(PreprocessingOpOrPunc::COLON_COLON)) {
            unsigned length = 0;
            if (classify_name(0, &length, false) == NameClass::Type &&
                !at(PreprocessingOpOrPunc::COLON_COLON, length)) {
                if (at(PreprocessingOpOrPunc::LESS, length))
                    return beyond_this_step(); /* a template-id: P7 */
                if (at(PreprocessingOpOrPunc::LEFT_PARENTHESIS, length) ||
                    at(PreprocessingOpOrPunc::LEFT_BRACE, length)) {
                    simple_type_specifier_with_name();
                    type = true;
                }
            }
        }
        break;
    }
    if (failed())
        return 0;
    if (type) {
        if (at(PreprocessingOpOrPunc::LEFT_PARENTHESIS)) {
            if (!parenthesized_expression_list(
                    "')' to close the expression-list", "expr.type.conv"))
                return 0;
        } else if (at(PreprocessingOpOrPunc::LEFT_BRACE)) {
            if (list_initialization_missing())
                return 0;
            braced_init_list();
            if (failed())
                return 0;
        } else {
            return expected("'(' or a braced-init-list after the "
                            "simple-type-specifier",
                            "expr.type.conv");
        }
        n = finish_node(SyntaxKind::postfix_expression, mark, first);
    } else if (!n) {
        n = primary_expression();
        if (failed())
            return 0;
    }
    return postfix_expression_suffixes(mark, first, n);
}

/* the suffixes after what begins a postfix-expression n, which starts at
   mark and first */
NodeIndex Parser::postfix_expression_suffixes(size_t mark, TokenIndex first,
                                              NodeIndex n)
{
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    for (;;) {
        if (at(PreprocessingOpOrPunc::LEFT_BRACKET)) {
            /* [dcl.attr.grammar]/7: "Two consecutive left square bracket
               tokens shall appear only when introducing an
               attribute-specifier": a[[]{ return 0; }()] is ill-formed */
            if (at(PreprocessingOpOrPunc::LEFT_BRACKET, 1))
                return misplaced_attribute_brackets();
            add_token();
            if (b.has(LanguageFeature::multidimensional_subscript)) {
                /* P2128R6 (C++23):
                       postfix-expression [ expression-list_opt ] */
                if (!at(PreprocessingOpOrPunc::RIGHT_BRACKET))
                    expression_list();
            } else if (at(PreprocessingOpOrPunc::LEFT_BRACE)) {
                if (!list_initialization_missing())
                    braced_init_list();
            } else {
                expression();
            }
            if (failed())
                return 0;
            if (!accept(PreprocessingOpOrPunc::RIGHT_BRACKET))
                return expected("']' to close the subscript", "expr.sub");
        } else if (at(PreprocessingOpOrPunc::LEFT_PARENTHESIS)) {
            if (!parenthesized_expression_list(
                    "')' to close the expression-list", "expr.call"))
                return 0;
        } else if (at(PreprocessingOpOrPunc::DOT) ||
                   at(PreprocessingOpOrPunc::ARROW)) {
            add_token();
            id_expression(true);
            if (failed())
                return 0;
        } else if (at(PreprocessingOpOrPunc::PLUS_PLUS) ||
                   at(PreprocessingOpOrPunc::MINUS_MINUS)) {
            add_token();
        } else {
            break;
        }
        n = finish_node(SyntaxKind::postfix_expression, mark, first);
    }
    return n;
}

/*
 *     expression-list:
 *         initializer-list
 */
NodeIndex Parser::expression_list()
{
    return initializer_list(false);
}

bool Parser::parenthesized_expression_list(const char *what,
                                           const char *subclause)
{
    add_token(); /* ( */
    if (!at(PreprocessingOpOrPunc::RIGHT_PARENTHESIS)) {
        expression_list();
        if (failed())
            return false;
    }
    if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS)) {
        expected(what, subclause);
        return false;
    }
    return true;
}

} // namespace cplusplus
