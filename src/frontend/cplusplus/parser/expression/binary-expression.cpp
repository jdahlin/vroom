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
struct binary_production {
    syntax_kind kind;
    std::array<preprocessing_op_or_punc, 4> operators;
    unsigned operator_count;
};

constexpr auto binary_productions = std::to_array<binary_production>({
    {.kind = syntax_kind::logical_or_expression,
     .operators = {preprocessing_op_or_punc::BAR_BAR},
     .operator_count = 1},
    {.kind = syntax_kind::logical_and_expression,
     .operators = {preprocessing_op_or_punc::AMPERSAND_AMPERSAND},
     .operator_count = 1},
    {.kind = syntax_kind::inclusive_or_expression,
     .operators = {preprocessing_op_or_punc::BAR},
     .operator_count = 1},
    {.kind = syntax_kind::exclusive_or_expression,
     .operators = {preprocessing_op_or_punc::CARET},
     .operator_count = 1},
    {.kind = syntax_kind::and_expression,
     .operators = {preprocessing_op_or_punc::AMPERSAND},
     .operator_count = 1},
    {.kind = syntax_kind::equality_expression,
     .operators = {preprocessing_op_or_punc::EQUAL_EQUAL,
                   preprocessing_op_or_punc::EXCLAMATION_EQUAL},
     .operator_count = 2},
    {.kind = syntax_kind::relational_expression,
     .operators = {preprocessing_op_or_punc::LESS,
                   preprocessing_op_or_punc::GREATER,
                   preprocessing_op_or_punc::LESS_EQUAL,
                   preprocessing_op_or_punc::GREATER_EQUAL},
     .operator_count = 4},
    {.kind = syntax_kind::compare_expression,
     .operators = {preprocessing_op_or_punc::SPACESHIP},
     .operator_count = 1},
    {.kind = syntax_kind::shift_expression,
     .operators = {preprocessing_op_or_punc::LESS_LESS,
                   preprocessing_op_or_punc::GREATER_GREATER},
     .operator_count = 2},
    {.kind = syntax_kind::additive_expression,
     .operators = {preprocessing_op_or_punc::PLUS,
                   preprocessing_op_or_punc::MINUS},
     .operator_count = 2},
    {.kind = syntax_kind::multiplicative_expression,
     .operators = {preprocessing_op_or_punc::STAR,
                   preprocessing_op_or_punc::SLASH,
                   preprocessing_op_or_punc::PERCENT},
     .operator_count = 3},
    {.kind = syntax_kind::pm_expression,
     .operators = {preprocessing_op_or_punc::DOT_STAR,
                   preprocessing_op_or_punc::ARROW_STAR},
     .operator_count = 2},
});
constexpr unsigned binary_production_count =
    sizeof binary_productions / sizeof binary_productions[0];

/* the level whose operator the token is; binary_production_count if it is none */
unsigned level_of_operator(const token &t);
} // namespace

bool parser::binary_operator_follows()
{
    return level_of_operator(peek()) != binary_production_count;
}
namespace
{

/* the level whose operator the token is; binary_production_count if it is none */
unsigned level_of_operator(const token &t)
{
    if (t.kind != token_kind::operator_or_punctuator)
        return binary_production_count;
    preprocessing_op_or_punc op =
        preprocessing_op_or_punc_primary(t.op_or_punc);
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
node_index parser::binary_expression(unsigned lowest_level)
{
    size_t mark = begin_node();
    token_index first = position;
    node_index n = cast_expression();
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
            !at(preprocessing_op_or_punc::GREATER_EQUAL))
            break;
        /* [expr.prim.fold]/1: a fold-expression is parenthesized */
        if (at(preprocessing_op_or_punc::ELLIPSIS, 1))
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
node_index parser::expression()
{
    size_t mark = begin_node();
    token_index first = position;
    node_index n = assignment_expression();
    if (failed())
        return 0;
    while (at(preprocessing_op_or_punc::COMMA)) {
        /* , ... ends a pack's list (an initializer-list, a
           template-argument-list): its caller's */
        if (at(preprocessing_op_or_punc::ELLIPSIS, 1))
            break;
        add_token();
        assignment_expression();
        if (failed())
            return 0;
        n = finish_node(syntax_kind::expression, mark, first);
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
node_index parser::constant_expression()
{
    return conditional_expression();
}

} // namespace cplusplus
