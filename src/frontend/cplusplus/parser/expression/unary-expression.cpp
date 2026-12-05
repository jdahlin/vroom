/*
 * unary-expression.cpp: [expr.unary] Unary expressions, with [expr.unary.op],
 * [expr.pre.incr], [expr.sizeof], [expr.alignof] and [expr.unary.noexcept],
 * which are alternatives of the one production or a production of one line.
 *
 *     unary-expression:
 *         postfix-expression
 *         unary-operator cast-expression
 *         ++ cast-expression
 *         -- cast-expression
 *         await-expression
 *         sizeof unary-expression
 *         sizeof ( type-id )
 *         sizeof ... ( identifier )
 *         alignof ( type-id )
 *         noexcept-expression
 *         new-expression
 *         delete-expression
 *
 *     unary-operator: one of
 *         * & + - ! ~
 */
#include "../../cplusplus-internal.h"

namespace cplusplus
{
namespace
{

bool is_unary_operator(const token &t)
{
    if (t.kind != token_kind::operator_or_punctuator)
        return false;
    switch (preprocessing_op_or_punc_primary(t.op_or_punc)) {
    case preprocessing_op_or_punc::STAR:
    case preprocessing_op_or_punc::AMPERSAND:
    case preprocessing_op_or_punc::PLUS:
    case preprocessing_op_or_punc::MINUS:
    case preprocessing_op_or_punc::EXCLAMATION:
    case preprocessing_op_or_punc::TILDE:
        return true;
    default:
        return false;
    }
}
} // namespace

/*
 * [ext:gnu_alignof_expression] (GCC manual 6.46):
 *
 *     unary-expression:
 *         alignof unary-expression
 */

/*
 * [ext:clang_datasizeof] (clang's __datasizeof):
 *
 *     unary-expression:
 *         __datasizeof ( type-id )
 *         __datasizeof unary-expression
 */

/*
 * [expr.unary]/1: "Expressions with unary operators group right-to-left":
 * the operand of an operator is a cast-expression.
 *
 * [expr.unary.op]/10: "There is an ambiguity in the grammar when ~ is
 * followed by a type-name or decltype-specifier. The ambiguity is resolved
 * by treating ~ as the unary complement operator rather than as the start
 * of an unqualified-id naming a destructor."  So '~' here is always the
 * operator.
 *
 * [expr.sizeof]/1: "The operand is either an expression, which is an
 * unevaluated operand, or a parenthesized type-id"; which of the two a '('
 * begins is [dcl.ambig.res]/2's rule.  [expr.alignof]/1: "The operand shall
 * be a type-id".
 *
 * await-expression is await-expression.cpp's and sizeof ... ( identifier )
 * P7's.  The first alternative passes its postfix-expression on.
 */
node_index parser::unary_expression()
{
    size_t mark = begin_node();
    token_index first = position;
    if (at(extension_keyword::extension)) /* [ext.gnu] */
        return gnu_extension_expression();
    /* [ext:gnu_labels_as_values] */
    if (at(preprocessing_op_or_punc::AMPERSAND_AMPERSAND) && at_identifier(1) &&
        tokens.files.behavior.has(extension::gnu_labels_as_values))
        return gnu_label_address();
    if (is_unary_operator(peek()) || at(preprocessing_op_or_punc::PLUS_PLUS) ||
        at(preprocessing_op_or_punc::MINUS_MINUS) ||
        at(extension_keyword::real_) || at(extension_keyword::imag_)) {
        add_token();
        cast_expression();
        if (failed())
            return 0;
        return finish_node(syntax_kind::unary_expression, mark, first);
    }
    /* [ext:clang_datasizeof] __datasizeof has sizeof's operands, but
       sizeof... */
    bool data_size = at(extension_keyword::datasizeof_);
    if (at(standard_keyword::sizeof_) || data_size) {
        add_token();
        if (!data_size && at(preprocessing_op_or_punc::ELLIPSIS)) {
            /* [expr.sizeof]/5: sizeof ... ( identifier ) (C++11) */
            if (!tokens.files.behavior.has(
                    language_feature::variadic_templates))
                return beyond_this_step();
            add_token();
            if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
                return expected("'(' after sizeof...", "expr.sizeof");
            if (!at_identifier())
                return expected("an identifier in sizeof...", "expr.sizeof");
            add_token();
            if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
                return expected("')' after the identifier", "expr.sizeof");
            return finish_node(syntax_kind::unary_expression, mark, first);
        }
        bool type = false;
        if (at(preprocessing_op_or_punc::LEFT_PARENTHESIS)) {
            type = parenthesized_type_id(false);
            if (failed())
                return 0;
        }
        if (!type) {
            /* sizeof sizeof ...: nesting without a cast-expression */
            nesting_level level(*this);
            if (!nesting_within_limit("an expression nested no deeper than "
                                      "this implementation's limit"))
                return 0;
            unary_expression();
            if (failed())
                return 0;
        }
        return finish_node(syntax_kind::unary_expression, mark, first);
    }
    if (at(standard_keyword::alignof_)) {
        add_token();
        if (!at(preprocessing_op_or_punc::LEFT_PARENTHESIS))
            return expected("'(' after alignof", "expr.alignof");
        if (!parenthesized_type_id(false)) {
            if (failed())
                return 0;
            /* [ext:gnu_alignof_expression] the alignment of the
               expression's type (clang's -Wgnu-alignof-expression) */
            if (!tokens.files.behavior.has(extension::gnu_alignof_expression))
                return expected("a type-id after alignof (", "expr.alignof");
            nesting_level level(*this);
            if (!nesting_within_limit("an expression nested no deeper than "
                                      "this implementation's limit"))
                return 0;
            unary_expression();
            if (failed())
                return 0;
        }
        return finish_node(syntax_kind::unary_expression, mark, first);
    }
    if (at(standard_keyword::noexcept_))
        return noexcept_expression();
    if (at(standard_keyword::new_) ||
        (at(preprocessing_op_or_punc::COLON_COLON) &&
         at(standard_keyword::new_, 1)))
        return new_expression();
    if (at(standard_keyword::delete_) ||
        (at(preprocessing_op_or_punc::COLON_COLON) &&
         at(standard_keyword::delete_, 1)))
        return delete_expression();
    if (at(standard_keyword::co_await_))
        return await_expression();
    return postfix_expression();
}

/*
 * [expr.unary.noexcept]:
 *
 *     noexcept-expression:
 *         noexcept ( expression )
 *
 * [expr.unary.noexcept]/1: "The noexcept operator determines whether the
 * evaluation of its operand, which is an unevaluated operand, can throw an
 * exception".
 */
node_index parser::noexcept_expression()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    flag_set greater(greater_is_operator, true);
    size_t mark = begin_node();
    token_index first = position;
    add_token();
    if (!accept(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        return expected("'(' after noexcept", "expr.unary.noexcept");
    expression();
    if (failed())
        return 0;
    if (!accept(preprocessing_op_or_punc::RIGHT_PARENTHESIS))
        return expected("')' to close the operand of noexcept",
                        "expr.unary.noexcept");
    return finish_node(syntax_kind::noexcept_expression, mark, first);
}

} // namespace cplusplus
