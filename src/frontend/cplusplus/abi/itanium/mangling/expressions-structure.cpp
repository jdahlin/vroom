/*
 * mangling/expressions-structure.cpp: [abi:expressions] of a value-dependent expression of a template's own
 * declaration, from its structure (expression_structure) (doc/PLAN-mangling.md).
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
        enc.write(Terminal::st_sizeof_type);
        template_param(word);
        return true;
    }
    if (tag == Sa::TagAlignofParameter) {
        enc.write(Terminal::at_alignof_type);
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
    if (kind == SyntaxKind::primary_expression && count == 3 &&
        ops[0] == PreprocessingOpOrPunc::LEFT_PARENTHESIS &&
        ops[2] == PreprocessingOpOrPunc::RIGHT_PARENTHESIS)
        return expression_of_structure(children[1]);
    if (kind == SyntaxKind::conditional_expression && count == 5 &&
        ops[1] == PreprocessingOpOrPunc::QUESTION &&
        ops[3] == PreprocessingOpOrPunc::COLON) {
        enc.write(ItaniumOperator::qu_conditional);
        return expression_of_structure(children[0]) &&
               expression_of_structure(children[2]) &&
               expression_of_structure(children[4]);
    }
    if (kind == SyntaxKind::unary_expression && count == 2) {
        ItaniumOperator o = prefix_operator(operator_written(ops[0], 1));
        if (o != ItaniumOperator::None) {
            enc.write(o);
            return expression_of_structure(children[1]);
        }
    }
    bool binary_kind = kind == SyntaxKind::additive_expression ||
                       kind == SyntaxKind::multiplicative_expression ||
                       kind == SyntaxKind::shift_expression ||
                       kind == SyntaxKind::relational_expression ||
                       kind == SyntaxKind::equality_expression ||
                       kind == SyntaxKind::and_expression ||
                       kind == SyntaxKind::exclusive_or_expression ||
                       kind == SyntaxKind::inclusive_or_expression ||
                       kind == SyntaxKind::logical_and_expression ||
                       kind == SyntaxKind::logical_or_expression;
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
