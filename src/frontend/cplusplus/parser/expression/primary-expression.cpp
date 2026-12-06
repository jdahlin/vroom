/*
 * primary-expression.cpp: [expr.prim] Primary expressions, with
 * [expr.prim.literal], [expr.prim.this] and [expr.prim.paren]; the names are
 * id-expression.cpp.
 *
 *     primary-expression:
 *         literal
 *         this
 *         ( expression )
 *         id-expression
 *         lambda-expression
 *         fold-expression
 *         requires-expression
 */
#include <bit>
#include "../../cplusplus-internal.h"

#include <string.h>

namespace cplusplus
{

/*
 * A literal, this and an identifier are their token; a qualified-id is
 * its node; the third alternative is the primary-expression node.
 * [expr.prim.paren]/1: "A parenthesized expression (E) is a primary
 * expression whose type, value, and value category are identical to those
 * of E."
 *
 * lambda-expression is lambda-expression.cpp's, fold-expression and
 * requires-expression fold-expression.cpp's.
 */
NodeIndex Parser::primary_expression()
{
    /* a literal ([lex.literal.kinds]; true, false and nullptr are keywords
       that are literals) */
    if (peek().literal != LiteralKind::None || at(StandardKeyword::this_)) {
        add_token();
        return 0;
    }
    if (at(PreprocessingOpOrPunc::LEFT_PARENTHESIS)) {
        if (at(PreprocessingOpOrPunc::LEFT_BRACE, 1)) {
            /* [ext:gnu_statement_expressions]:
                 primary-expression:
                     ( compound-statement ) */
            size_t mark = begin_node();
            TokenIndex first = position;
            FlagSet greater(greater_is_operator, true);
            add_token();
            compound_statement();
            if (failed())
                return 0;
            if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
                return expected("')' to close the statement expression",
                                "expr.prim.paren");
            return finish_node(SyntaxKind::primary_expression, mark, first);
        }
        if (fold_expression_follows())
            return fold_expression();
        size_t mark = begin_node();
        TokenIndex first = position;
        FlagSet greater(greater_is_operator, true);
        add_token();
        expression();
        if (failed())
            return 0;
        if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
            return expected("')' to close the parenthesized expression",
                            "expr.prim.paren");
        return finish_node(SyntaxKind::primary_expression, mark, first);
    }
    if (at(PreprocessingOpOrPunc::LEFT_BRACKET)) {
        /* [dcl.attr.grammar]/7: [[ only for an attribute-specifier, and no
           expression begins with one */
        if (at(PreprocessingOpOrPunc::LEFT_BRACKET, 1))
            return misplaced_attribute_brackets();
        return lambda_expression();
    }
    if (pack_index_follows()) /* [ext:clang_pack_indexing] */
        return clang_pack_index(SyntaxKind::clang_pack_index_expression);
    if (at_identifier() || at(PreprocessingOpOrPunc::COLON_COLON) ||
        at(StandardKeyword::decltype_) || at(StandardKeyword::operator_))
        return id_expression(false);
    if (at(StandardKeyword::requires_))
        return requires_expression();
    if (at(ExtensionKeyword::TypeTrait)) /* [ext.clang] */
        return clang_type_trait_expression();
    if (at(ExtensionKeyword::Offsetof)) /* [ext.gnu] */
        return gnu_offsetof_expression();
    if (at(ExtensionKeyword::VaArg)) /* [ext.gnu] */
        return gnu_va_arg_expression();
    if (at(ExtensionKeyword::BitCast)) /* [ext.clang] */
        return clang_bit_cast_expression();
    if (at(ExtensionKeyword::Convertvector)) /* [ext.clang] */
        return clang_convertvector_expression();
    if (at(ExtensionKeyword::PredefinedName)) { /* [ext.clang] */
        add_token();
        return 0;
    }
    if (at(ExtensionKeyword::SourceLocation) || /* [ext.clang] */
        at(ExtensionKeyword::SourceLocationValue))
        return clang_source_location_expression();
    switch (keyword_of(peek())) {
    /* an extension's keyword (__builtin_va_arg, __is_same, ...): P9 */
    case StandardKeyword::template_:
    case StandardKeyword::Extension:
        return beyond_this_step();
    default:
        break;
    }
    return expected("an expression", "expr.prim");
}

} // namespace cplusplus
