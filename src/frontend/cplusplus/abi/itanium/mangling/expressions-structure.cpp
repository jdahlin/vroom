/*
 * mangling/expressions-structure.cpp: [abi:expressions] of a value-dependent expression of a template's own
 * declaration, from its structure (expression_structure).
 */
#include <array>
#include "mangling-internal.h"

namespace cplusplus
{

/*
 * [abi:expressions] of a value-dependent expression in a template's own
 * declaration, from its structure (expression_structure: an array bound
 * N + 1), as clang mangles it: parentheses dropped,

 *     <expression> ::= <unary operator-name> <expression>
 *                  ::= <binary operator-name> <expression> <expression>
 *                  ::= <ternary operator-name> <expression> <expression> <expression>
 *                  ::= <template-param>
 *                  ::= <expr-primary>
 *     <expr-primary> ::= L <type> <value number> E
 *
 * a non-type template parameter its <template-param>, an integer,
 * character or boolean literal its type and value.  Anything else: not
 * mangled yet.
 */
bool ItaniumMangler::expression_of_structure(uint32_t s)
{
    using Sa = SemanticAnalysis;
    uint32_t tag = 0, a = 0, b = 0;
    uint64_t word = 0;
    analysis.expression_structure_parts(s, tag, word, a, b);
    if (tag == Sa::TagParameter) {
        template_param(word);
        return true;
    }
    if (tag == Sa::TagSizeofParameter) {
        enc.write(Terminal::StSizeofType);
        template_param(word);
        return true;
    }
    if (tag == Sa::TagAlignofParameter) {
        enc.write(Terminal::AtAlignofType);
        template_param(word);
        return true;
    }
    if (tag == Sa::TagLiteral +
                   static_cast<uint32_t>(LiteralKind::IntegerLiteral) ||
        tag == Sa::TagLiteral +
                   static_cast<uint32_t>(LiteralKind::CharacterLiteral) ||
        tag == Sa::TagLiteral +
                   static_cast<uint32_t>(LiteralKind::BooleanLiteral)) {
        return expr_primary_value(static_cast<FundamentalType>(a), false, word);
    }
    if (tag ==
        Sa::TagLiteral + static_cast<uint32_t>(LiteralKind::PointerLiteral)) {
        /* [abi:mangling.literal]: nullptr is its type alone */
        expr_primary_nullptr();
        return true;
    }
    if (tag != Sa::TagNode)
        return false;
    /* the children, and each one that is a token its op_or_punc */
    std::array<uint32_t, 5> children = {};
    std::array<PreprocessingOpOrPunc, 5> ops = {};
    uint32_t count = 0;
    for (uint32_t c = a; c; count++) {
        uint32_t ct = 0, ca = 0, cb = 0;
        uint64_t cw = 0;
        analysis.expression_structure_parts(c, ct, cw, ca, cb);
        if (count == 5)
            return false;
        children[count] = ca;
        ops[count] = PreprocessingOpOrPunc::Count;
        uint32_t t = 0, ta = 0, tb = 0;
        uint64_t tw = 0;
        analysis.expression_structure_parts(ca, t, tw, ta, tb);
        if (t == Sa::TagToken &&
            static_cast<TokenKind>(tw >> 48) == TokenKind::OperatorOrPunctuator)
            ops[count] = preprocessing_op_or_punc_primary(
                static_cast<PreprocessingOpOrPunc>(tw & 0xffffff));
        c = cb;
    }
    auto kind = static_cast<SyntaxKind>(word);
    if (count == 3)
        ops[1] = syntax_operator(kind, ops[1]);
    if (kind == SyntaxKind::PrimaryExpression && count == 3 &&
        ops[0] == PreprocessingOpOrPunc::LeftParenthesis &&
        ops[2] == PreprocessingOpOrPunc::RightParenthesis)
        return expression_of_structure(children[1]);
    if (kind == SyntaxKind::ConditionalExpression && count == 5 &&
        ops[1] == PreprocessingOpOrPunc::Question &&
        ops[3] == PreprocessingOpOrPunc::Colon) {
        enc.write(ItaniumOperator::QuConditional);
        return expression_of_structure(children[0]) &&
               expression_of_structure(children[2]) &&
               expression_of_structure(children[4]);
    }
    if (kind == SyntaxKind::UnaryExpression && count == 2) {
        ItaniumOperator o = prefix_operator(operator_written(ops[0], 1));
        if (o != ItaniumOperator::None) {
            enc.write(o);
            return expression_of_structure(children[1]);
        }
    }
    bool binary_kind = kind == SyntaxKind::AdditiveExpression ||
                       kind == SyntaxKind::MultiplicativeExpression ||
                       kind == SyntaxKind::ShiftExpression ||
                       kind == SyntaxKind::RelationalExpression ||
                       kind == SyntaxKind::EqualityExpression ||
                       kind == SyntaxKind::AndExpression ||
                       kind == SyntaxKind::ExclusiveOrExpression ||
                       kind == SyntaxKind::InclusiveOrExpression ||
                       kind == SyntaxKind::LogicalAndExpression ||
                       kind == SyntaxKind::LogicalOrExpression;
    if (binary_kind && count == 3) {
        ItaniumOperator o = operator_written(ops[1], 2);
        if (o != ItaniumOperator::None) {
            enc.write(o);
            return expression_of_structure(children[0]) &&
                   expression_of_structure(children[2]);
        }
    }
    return false;
}

} // namespace cplusplus
