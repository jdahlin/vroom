/*
 * binary-expression.cpp: [expr.compound] Compound expressions: the binary
 * operators of [expr.mptr.oper] to [expr.log.or], each subclause one
 * production of the same form, and [expr.comma] and [expr.const], which are
 * too small for a file of their own.
 *
 *     pm-expression:
 *         cast-expression
 *         pm-expression .* cast-expression
 *         pm-expression ->* cast-expression
 *
 *     multiplicative-expression:
 *         pm-expression
 *         multiplicative-expression * pm-expression
 *         multiplicative-expression / pm-expression
 *         multiplicative-expression % pm-expression
 *
 *     additive-expression:
 *         multiplicative-expression
 *         additive-expression + multiplicative-expression
 *         additive-expression - multiplicative-expression
 *
 *     shift-expression:
 *         additive-expression
 *         shift-expression << additive-expression
 *         shift-expression >> additive-expression
 *
 *     compare-expression:
 *         shift-expression
 *         compare-expression <=> shift-expression
 *
 *     relational-expression:
 *         compare-expression
 *         relational-expression < compare-expression
 *         relational-expression > compare-expression
 *         relational-expression <= compare-expression
 *         relational-expression >= compare-expression
 *
 *     equality-expression:
 *         relational-expression
 *         equality-expression == relational-expression
 *         equality-expression != relational-expression
 *
 *     and-expression:
 *         equality-expression
 *         and-expression & equality-expression
 *
 *     exclusive-or-expression:
 *         and-expression
 *         exclusive-or-expression ^ and-expression
 *
 *     inclusive-or-expression:
 *         exclusive-or-expression
 *         inclusive-or-expression | exclusive-or-expression
 *
 *     logical-and-expression:
 *         inclusive-or-expression
 *         logical-and-expression && inclusive-or-expression
 *
 *     logical-or-expression:
 *         logical-and-expression
 *         logical-or-expression || logical-and-expression
 */
#include <array>
#include "../../cplusplus-internal.h"

#include <math.h>

namespace cplusplus
{
namespace
{

/*
 * The twelve productions as a table: each nonterminal is its own operators
 * between operands of the next row's nonterminal, and the first alternative
 * passes that operand on.  A row's index is its level: logical-or-expression
 * is the lowest, pm-expression the highest, and above it is cast-expression.
 */
struct BinaryProduction {
    SyntaxKind kind;
    std::array<PreprocessingOpOrPunc, 4> operators;
    unsigned operator_count;
};

constexpr auto binary_productions = std::to_array<BinaryProduction>({
    {.kind = SyntaxKind::LogicalOrExpression,
     .operators = {PreprocessingOpOrPunc::BarBar},
     .operator_count = 1},
    {.kind = SyntaxKind::LogicalAndExpression,
     .operators = {PreprocessingOpOrPunc::AmpersandAmpersand},
     .operator_count = 1},
    {.kind = SyntaxKind::InclusiveOrExpression,
     .operators = {PreprocessingOpOrPunc::Bar},
     .operator_count = 1},
    {.kind = SyntaxKind::ExclusiveOrExpression,
     .operators = {PreprocessingOpOrPunc::Caret},
     .operator_count = 1},
    {.kind = SyntaxKind::AndExpression,
     .operators = {PreprocessingOpOrPunc::Ampersand},
     .operator_count = 1},
    {.kind = SyntaxKind::EqualityExpression,
     .operators = {PreprocessingOpOrPunc::EqualEqual,
                   PreprocessingOpOrPunc::ExclamationEqual},
     .operator_count = 2},
    {.kind = SyntaxKind::RelationalExpression,
     .operators = {PreprocessingOpOrPunc::Less, PreprocessingOpOrPunc::Greater,
                   PreprocessingOpOrPunc::LessEqual,
                   PreprocessingOpOrPunc::GreaterEqual},
     .operator_count = 4},
    {.kind = SyntaxKind::CompareExpression,
     .operators = {PreprocessingOpOrPunc::Spaceship},
     .operator_count = 1},
    {.kind = SyntaxKind::ShiftExpression,
     .operators = {PreprocessingOpOrPunc::LessLess,
                   PreprocessingOpOrPunc::GreaterGreater},
     .operator_count = 2},
    {.kind = SyntaxKind::AdditiveExpression,
     .operators = {PreprocessingOpOrPunc::Plus, PreprocessingOpOrPunc::Minus},
     .operator_count = 2},
    {.kind = SyntaxKind::MultiplicativeExpression,
     .operators = {PreprocessingOpOrPunc::Star, PreprocessingOpOrPunc::Slash,
                   PreprocessingOpOrPunc::Percent},
     .operator_count = 3},
    {.kind = SyntaxKind::PmExpression,
     .operators = {PreprocessingOpOrPunc::DotStar,
                   PreprocessingOpOrPunc::ArrowStar},
     .operator_count = 2},
});
constexpr unsigned binary_production_count =
    sizeof binary_productions / sizeof binary_productions[0];

/* the level whose operator the token is; binary_production_count if it is none */
unsigned level_of_operator(const Token &t);
} // namespace

bool Parser::binary_operator_follows()
{
    return level_of_operator(peek()) != binary_production_count;
}
namespace
{

/* the level whose operator the token is; binary_production_count if it is none */
unsigned level_of_operator(const Token &t)
{
    if (t.kind != TokenKind::OperatorOrPunctuator)
        return binary_production_count;
    PreprocessingOpOrPunc op = preprocessing_op_or_punc_primary(t.op_or_punc);
    for (unsigned level = 0; level < binary_production_count; level++)
        for (unsigned i = 0; i < binary_productions[level].operator_count; i++)
            if (binary_productions[level].operators[i] == op)
                return level;
    return binary_production_count;
}
} // namespace

/*
 * The nonterminal of lowest_level: operands of the next level between its
 * operators, grouped as the left-recursive productions say ([expr.mul]/1:
 * "The multiplicative operators *, /, and % group left-to-right", and the
 * same sentence in each of the other subclauses).  An operand that is
 * followed by an operator of a higher level is first the left operand of
 * that one.  With no operator, the cast-expression passes through.
 *
 * A '>' is the greater-than operator except where it ends a
 * template-argument-list ([temp.names]/3: greater_is_operator).  A
 * fold-operator before '...' is only in a fold-expression's parentheses
 * ([expr.prim.fold]).
 */
NodeIndex Parser::binary_expression(unsigned lowest_level)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    NodeIndex n = cast_expression();
    if (failed())
        return 0;
    for (;;) {
        unsigned level = level_of_operator(peek());
        if (level == binary_production_count || level < lowest_level)
            break;
        /* [temp.names]/3: in a template-argument-list the first
           non-nested > ends it (and a >> or >>= from C++11 on); a >= is
           still the operator after an expression, [impl.clang] as clang takes
           it (only after a type-id is it split: accept_closing_angle) */
        if (!greater_is_operator && at_closing_angle() &&
            !at(PreprocessingOpOrPunc::GreaterEqual))
            break;
        /* [expr.prim.fold]/1: a fold-expression is parenthesized */
        if (at(PreprocessingOpOrPunc::Ellipsis, 1))
            return expected("'(' around the fold-expression", "expr.prim.fold");
        add_token();
        binary_expression(level + 1);
        if (failed())
            return 0;
        n = finish_node(binary_productions[level].kind, mark, first);
    }
    return n;
}

/*
 * [expr.comma]:
 *
 *     expression:
 *         assignment-expression
 *         expression , assignment-expression
 *
 * [expr.comma]/1: "The comma operator groups left-to-right."
 */
NodeIndex Parser::expression()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    NodeIndex n = assignment_expression();
    if (failed())
        return 0;
    while (at(PreprocessingOpOrPunc::Comma)) {
        /* , ... ends a pack's list (an initializer-list, a
           template-argument-list): its caller's */
        if (at(PreprocessingOpOrPunc::Ellipsis, 1))
            break;
        add_token();
        assignment_expression();
        if (failed())
            return 0;
        n = finish_node(SyntaxKind::Expression, mark, first);
    }
    return n;
}

/*
 * [expr.const]:
 *
 *     constant-expression:
 *         conditional-expression
 *
 * [expr.const]/1: "Certain contexts require expressions that satisfy
 * additional requirements as detailed in this subclause": the requirements
 * are semantic; the grammar only leaves out the assignment and comma
 * operators.
 */
NodeIndex Parser::constant_expression()
{
    return conditional_expression();
}

} // namespace cplusplus
