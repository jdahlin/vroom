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
module;

#include <stddef.h>
#include <stdint.h>

module cplusplus;

import :internal;

extern "C++" {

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
    case PreprocessingOpOrPunc::Arrow:
    case PreprocessingOpOrPunc::ArrowStar:
    case PreprocessingOpOrPunc::Tilde:
    case PreprocessingOpOrPunc::Exclamation:
    case PreprocessingOpOrPunc::Plus:
    case PreprocessingOpOrPunc::Minus:
    case PreprocessingOpOrPunc::Star:
    case PreprocessingOpOrPunc::Slash:
    case PreprocessingOpOrPunc::Percent:
    case PreprocessingOpOrPunc::Caret:
    case PreprocessingOpOrPunc::Ampersand:
    case PreprocessingOpOrPunc::Bar:
    case PreprocessingOpOrPunc::Equal:
    case PreprocessingOpOrPunc::PlusEqual:
    case PreprocessingOpOrPunc::MinusEqual:
    case PreprocessingOpOrPunc::StarEqual:
    case PreprocessingOpOrPunc::SlashEqual:
    case PreprocessingOpOrPunc::PercentEqual:
    case PreprocessingOpOrPunc::CaretEqual:
    case PreprocessingOpOrPunc::AmpersandEqual:
    case PreprocessingOpOrPunc::BarEqual:
    case PreprocessingOpOrPunc::EqualEqual:
    case PreprocessingOpOrPunc::ExclamationEqual:
    case PreprocessingOpOrPunc::Less:
    case PreprocessingOpOrPunc::Greater:
    case PreprocessingOpOrPunc::LessEqual:
    case PreprocessingOpOrPunc::GreaterEqual:
    case PreprocessingOpOrPunc::Spaceship:
    case PreprocessingOpOrPunc::AmpersandAmpersand:
    case PreprocessingOpOrPunc::BarBar:
    case PreprocessingOpOrPunc::LessLess:
    case PreprocessingOpOrPunc::GreaterGreater:
    case PreprocessingOpOrPunc::LessLessEqual:
    case PreprocessingOpOrPunc::GreaterGreaterEqual:
    case PreprocessingOpOrPunc::PlusPlus:
    case PreprocessingOpOrPunc::MinusMinus:
    case PreprocessingOpOrPunc::Comma:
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
NodeIndex Parser::operator_unqualified_id(bool template_keyword)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* operator */
    const Token &t = peek();
    if (t.literal == LiteralKind::StringLiteral ||
        (t.literal == LiteralKind::UserDefinedLiteral &&
         t.preprocessing_kind ==
             PreprocessingTokenKind::UserDefinedStringLiteral)) {
        if (!tokens.files.behavior.has(LanguageFeature::UserDefinedLiterals))
            return beyond_this_step();
        /* [lex.phases]/1.6: the token is the concatenation of adjacent
           string-literals; each of them has to be empty and without
           encoding-prefix (R is none, [lex.string]/1), the last may be the
           user-defined one */
        bool suffixed = t.literal == LiteralKind::UserDefinedLiteral;
        size_t count = 0;
        tokens.pieces(position, &count);
        for (size_t k = 0; k < count; k++) {
            OwnedBuffer spelling;
            tokens.piece_spelling(position, k, spelling.get());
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
            /* [lex.ext]: the suffix is an identifier; [impl.clang]
               operator""if and operator""il (<complex>) spell a keyword,
               which clang reads as the suffix */
            if (!at_identifier() && peek().kind != TokenKind::Keyword)
                return expected("an identifier after the string-literal",
                                "over.literal");
            add_token();
        }
        NodeIndex n = finish_node(SyntaxKind::LiteralOperatorId, mark, first);
        /* template-id: literal-operator-id < template-argument-list_opt > */
        if (at(PreprocessingOpOrPunc::Less))
            return template_id_rest(mark, first, SyntaxKind::TemplateId);
        return n;
    }
    if (at(StandardKeyword::New) || at(StandardKeyword::Delete)) {
        add_token();
        if (at(PreprocessingOpOrPunc::LeftBracket) &&
            at(PreprocessingOpOrPunc::RightBracket, 1)) {
            add_token();
            add_token();
        }
    } else if (at(StandardKeyword::CoAwait)) {
        add_token();
    } else if ((at(PreprocessingOpOrPunc::LeftParenthesis) &&
                at(PreprocessingOpOrPunc::RightParenthesis, 1)) ||
               (at(PreprocessingOpOrPunc::LeftBracket) &&
                at(PreprocessingOpOrPunc::RightBracket, 1))) {
        add_token();
        add_token();
    } else if (is_overloadable_operator(t)) {
        add_token();
    } else {
        /* conversion-function-id: operator conversion-type-id */
        conversion_type_id();
        if (failed())
            return 0;
        return finish_node(SyntaxKind::ConversionFunctionId, mark, first);
    }
    NodeIndex n = finish_node(SyntaxKind::OperatorFunctionId, mark, first);
    /* [temp.names]/2: before C++20 an operator-function-id refers to a
       template only if lookup finds one: here, if an operator function
       template of this operator was declared (punctuators only; the
       keyword operators are always taken as templates).  (Only before
       C++11 so far: a generic lambda's operator() relies on the
       template-id) */
    const Token &op = tokens[first + 1];
    bool punct = op.kind == TokenKind::OperatorOrPunctuator;
    uint32_t key = 0;
    if (punct)
        key = static_cast<uint32_t>(
                  preprocessing_op_or_punc_primary(op.op_or_punc)) &
              255;
    if (punct && template_scope == names.declaring_scope())
        operator_templates[key] = true;
    /* template-id: operator-function-id < template-argument-list_opt > */
    if (at(PreprocessingOpOrPunc::Less) &&
        (!punct || template_keyword || operator_templates[key] ||
         tokens.files.behavior.has(LanguageFeature::RvalueReferences)))
        return template_id_rest(mark, first, SyntaxKind::TemplateId);
    return n;
}

} // namespace cplusplus

} // extern "C++"
