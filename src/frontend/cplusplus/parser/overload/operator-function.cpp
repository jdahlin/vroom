/*
 * operator-function.cpp: [over.oper] Overloaded operators and [over.literal]
 * User-defined literals: the unqualified-ids that begin with operator
 * ([expr.prim.id.unqual]), with [class.conv.fct]'s conversion-function-id
 * (conversion-function.cpp).
 *
 *     operator-function-id:
 *         operator operator
 *
 *     operator: one of
 *         new delete new[] delete[] co_await () [] -> ->*
 *         ~ ! + - * / % ^ &
 *         | = += -= *= /= %= ^= &=
 *         |= == != < > <= >= <=> &&
 *         || << >> <<= >>= ++ -- ,
 *
 *     literal-operator-id:
 *         operator string-literal identifier
 *         operator user-defined-string-literal
 *
 * [over.oper]/1: "Both the unary and binary forms of + - * & can be
 * overloaded"; "The following operators cannot be overloaded: . .* :: ?:".
 * A template-id of an operator-function-id or literal-operator-id is P7's.
 */
#include "../../cplusplus-internal.h"
#include "common/span.h"

namespace cplusplus
{
namespace
{

/* [over.oper]/1's operator, the tokens that are one */
bool is_overloadable_operator(const Token &t)
{
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return false;
    switch (preprocessing_op_or_punc_primary(t.op_or_punc)) {
    case PreprocessingOpOrPunc::ARROW:
    case PreprocessingOpOrPunc::ARROW_STAR:
    case PreprocessingOpOrPunc::TILDE:
    case PreprocessingOpOrPunc::EXCLAMATION:
    case PreprocessingOpOrPunc::PLUS:
    case PreprocessingOpOrPunc::MINUS:
    case PreprocessingOpOrPunc::STAR:
    case PreprocessingOpOrPunc::SLASH:
    case PreprocessingOpOrPunc::PERCENT:
    case PreprocessingOpOrPunc::CARET:
    case PreprocessingOpOrPunc::AMPERSAND:
    case PreprocessingOpOrPunc::BAR:
    case PreprocessingOpOrPunc::EQUAL:
    case PreprocessingOpOrPunc::PLUS_EQUAL:
    case PreprocessingOpOrPunc::MINUS_EQUAL:
    case PreprocessingOpOrPunc::STAR_EQUAL:
    case PreprocessingOpOrPunc::SLASH_EQUAL:
    case PreprocessingOpOrPunc::PERCENT_EQUAL:
    case PreprocessingOpOrPunc::CARET_EQUAL:
    case PreprocessingOpOrPunc::AMPERSAND_EQUAL:
    case PreprocessingOpOrPunc::BAR_EQUAL:
    case PreprocessingOpOrPunc::EQUAL_EQUAL:
    case PreprocessingOpOrPunc::EXCLAMATION_EQUAL:
    case PreprocessingOpOrPunc::LESS:
    case PreprocessingOpOrPunc::GREATER:
    case PreprocessingOpOrPunc::LESS_EQUAL:
    case PreprocessingOpOrPunc::GREATER_EQUAL:
    case PreprocessingOpOrPunc::SPACESHIP:
    case PreprocessingOpOrPunc::AMPERSAND_AMPERSAND:
    case PreprocessingOpOrPunc::BAR_BAR:
    case PreprocessingOpOrPunc::LESS_LESS:
    case PreprocessingOpOrPunc::GREATER_GREATER:
    case PreprocessingOpOrPunc::LESS_LESS_EQUAL:
    case PreprocessingOpOrPunc::GREATER_GREATER_EQUAL:
    case PreprocessingOpOrPunc::PLUS_PLUS:
    case PreprocessingOpOrPunc::MINUS_MINUS:
    case PreprocessingOpOrPunc::COMMA:
        return true;
    default:
        return false;
    }
}
} // namespace

/*
 * The unqualified-id at operator: which of the three it is follows from the
 * token after operator.  [over.literal]/1: "The string-literal or
 * user-defined-string-literal in a literal-operator-id shall have no
 * encoding-prefix and shall contain no characters other than the implicit
 * terminating '\0'."  User-defined literals are C++11's (N2765).
 */
NodeIndex Parser::operator_unqualified_id()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* operator */
    const Token &t = peek();
    if (t.literal == LiteralKind::StringLiteral ||
        (t.literal == LiteralKind::UserDefinedLiteral &&
         t.preprocessing_kind ==
             PreprocessingTokenKind::UserDefinedStringLiteral)) {
        if (!tokens.files.behavior.has(LanguageFeature::user_defined_literals))
            return beyond_this_step();
        /* [lex.phases]/1.6: the token is the concatenation of adjacent
           string-literals; each of them has to be empty and without
           encoding-prefix (R is none, [lex.string]/1), the last may be the
           user-defined one */
        bool suffixed = t.literal == LiteralKind::UserDefinedLiteral;
        size_t count = 0;
        const PreprocessingToken *pieces = tokens.pieces(position, &count);
        for (auto &piece : common::vspan(pieces, count)) {
            OwnedBuffer spelling;
            tokens.files.spelling(piece, spelling.get());
            const char *text = spelling.data();
            bool prefixed =
                spelling.size() < 2 ||
                (text[0] != '"' && !(text[0] == 'R' && text[1] == '"'));
            if (prefixed)
                return violates("an empty string-literal with no "
                                "encoding-prefix after operator",
                                "over.literal", position);
        }
        if (tokens.files.value_of(t).string_length != 0)
            return violates("an empty string-literal with no "
                            "encoding-prefix after operator",
                            "over.literal", position);
        add_token();
        if (!suffixed) {
            if (!at_identifier())
                return expected("an identifier after the string-literal",
                                "over.literal");
            add_token();
        }
        NodeIndex n = finish_node(SyntaxKind::literal_operator_id, mark, first);
        /* template-id: literal-operator-id < template-argument-list_opt > */
        if (at(PreprocessingOpOrPunc::LESS))
            return template_id_rest(mark, first, SyntaxKind::template_id);
        return n;
    }
    if (at(StandardKeyword::new_) || at(StandardKeyword::delete_)) {
        add_token();
        if (at(PreprocessingOpOrPunc::LEFT_BRACKET) &&
            at(PreprocessingOpOrPunc::RIGHT_BRACKET, 1)) {
            add_token();
            add_token();
        }
    } else if (at(StandardKeyword::co_await_)) {
        add_token();
    } else if ((at(PreprocessingOpOrPunc::LEFT_PARENTHESIS) &&
                at(PreprocessingOpOrPunc::RIGHT_PARENTHESIS, 1)) ||
               (at(PreprocessingOpOrPunc::LEFT_BRACKET) &&
                at(PreprocessingOpOrPunc::RIGHT_BRACKET, 1))) {
        add_token();
        add_token();
    } else if (is_overloadable_operator(t)) {
        add_token();
    } else {
        /* conversion-function-id: operator conversion-type-id */
        conversion_type_id();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::conversion_function_id, mark, first);
    }
    NodeIndex n = finish_node(SyntaxKind::operator_function_id, mark, first);
    /* template-id: operator-function-id < template-argument-list_opt > */
    if (at(PreprocessingOpOrPunc::LESS))
        return template_id_rest(mark, first, SyntaxKind::template_id);
    return n;
}

} // namespace cplusplus
