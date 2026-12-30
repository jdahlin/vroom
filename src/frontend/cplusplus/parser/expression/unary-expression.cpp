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
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{
namespace
{

bool is_unary_operator(const Token &t)
{
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (t.op_or_punc) {
    case PreprocessingOpOrPunc::Star:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Exclamation:
    case PreprocessingOpOrPunc::Tilde:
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
NodeIndex Parser::unary_expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (at(ExtensionKeyword::Extension)) /* [ext.gnu] */
        return gnu_extension_expression();
    /* [ext:gnu_labels_as_values] */
    if (at(PreprocessingOpOrPunc::AmpersandAmpersand) && at_identifier(1) &&
        tokens.files.behavior.has(Extension::GnuLabelsAsValues))
        return gnu_label_address();
    if (is_unary_operator(peek()) || at(PreprocessingOpOrPunc::PlusPlus) ||
        at(PreprocessingOpOrPunc::MinusMinus) || at(ExtensionKeyword::Real) ||
        at(ExtensionKeyword::Imag)) {
        add_token();
        cast_expression();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::UnaryExpression, mark, first);
    }
    /* [ext:clang_datasizeof] __datasizeof has sizeof's operands, but
       sizeof... */
    bool data_size = at(ExtensionKeyword::Datasizeof);
    if (at(StandardKeyword::Sizeof) || data_size) {
        add_token();
        if (!data_size && at(PreprocessingOpOrPunc::Ellipsis)) {
            /* [expr.sizeof]/5: sizeof ... ( identifier ) (C++11) */
            add_token();
            if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
                return expected("'(' after sizeof...", "expr.sizeof");
            if (!at_identifier())
                return expected("an identifier in sizeof...", "expr.sizeof");
            add_token();
            if (!accept(PreprocessingOpOrPunc::RightParenthesis))
                return expected("')' after the identifier", "expr.sizeof");
            return finish_node(SyntaxKind::UnaryExpression, mark, first);
        }
        bool type = false;
        if (at(PreprocessingOpOrPunc::LeftParenthesis)) {
            size_t literal_mark = begin_node();
            TokenIndex literal_first = position;
            type = parenthesized_type_id(false, true);
            if (failed())
                return 0;
            /* [ext:gnu_compound_literals]: sizeof (T){1, 2}, of the object */
            if (type && at(PreprocessingOpOrPunc::LeftBrace) &&
                has(Extension::GnuCompoundLiterals)) {
                gnu_compound_literal(literal_mark, literal_first);
                if (failed())
                    return 0;
            }
        }
        if (!type) {
            /* sizeof sizeof ...: nesting without a cast-expression */
            NestingLevel level(*this);
            if (!nesting_within_limit("an expression nested no deeper than "
                                      "this implementation's limit"))
                return 0;
            unary_expression();
            if (failed())
                return 0;
        }
        return finish_node(SyntaxKind::UnaryExpression, mark, first);
    }
    if (at(StandardKeyword::Alignof)) {
        add_token();
        if (!at(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' after alignof", "expr.alignof");
        if (!parenthesized_type_id(false, true)) {
            if (failed())
                return 0;
            /* [ext:gnu_alignof_expression] the alignment of the
               expression's type (clang's -Wgnu-alignof-expression) */
            if (!tokens.files.behavior.has(Extension::GnuAlignofExpression))
                return expected("a type-id after alignof (", "expr.alignof");
            NestingLevel level(*this);
            if (!nesting_within_limit("an expression nested no deeper than "
                                      "this implementation's limit"))
                return 0;
            unary_expression();
            if (failed())
                return 0;
        }
        return finish_node(SyntaxKind::UnaryExpression, mark, first);
    }
    if (at(StandardKeyword::Noexcept))
        return noexcept_expression();
    if (at(StandardKeyword::New) ||
        (at(PreprocessingOpOrPunc::ColonColon) && at(StandardKeyword::New, 1)))
        return new_expression();
    if (at(StandardKeyword::Delete) || (at(PreprocessingOpOrPunc::ColonColon) &&
                                        at(StandardKeyword::Delete, 1)))
        return delete_expression();
    if (at(StandardKeyword::CoAwait))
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
NodeIndex Parser::noexcept_expression()
{
    /* [temp.names]/3: a > in brackets nested in a template-argument-list
       is an operator */
    FlagSet greater(greater_is_operator, true);
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token();
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
        return expected("'(' after noexcept", "expr.unary.noexcept");
    expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' to close the operand of noexcept",
                        "expr.unary.noexcept");
    return finish_node(SyntaxKind::NoexceptExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
