/*
 * assignment-expression.cpp: [expr.ass] Assignment and compound assignment
 * operators, with [expr.cond] Conditional operator, whose production is the
 * other half of assignment-expression.
 *
 *     assignment-expression:
 *         conditional-expression
 *         yield-expression
 *         throw-expression
 *         logical-or-expression assignment-operator initializer-clause
 *
 *     assignment-operator: one of
 *         = *= /= %= += -= >>= <<= &= ^= |=
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [expr.cond]:
 *
 *     conditional-expression:
 *         logical-or-expression
 *         logical-or-expression ? expression : assignment-expression
 *
 * [expr.cond]/1: "Conditional expressions group right-to-left": the third
 * operand is an assignment-expression, which a conditional-expression is.
 * *conditional says which alternative matched.
 */
NodeIndex Parser::conditional_expression(Optional<bool &> conditional)
{
    size_t mark = begin_node();
    TokenIndex first = position;
    if (conditional)
        conditional.value() = false;
    NodeIndex n = binary_expression(0);
    if (failed())
        return 0;
    if (!at(PreprocessingOpOrPunc::Question))
        return n;
    add_token();
    if (at(PreprocessingOpOrPunc::Colon)) {
        /* [ext:gnu_conditional_omitted] a ? : c */
        if (tokens.files.behavior.has(Extension::GnuConditionalOmitted))
            return gnu_conditional_omitted(mark, first, conditional);
        return beyond_this_step();
    }
    expression();
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::Colon))
        return expected("':' of the conditional-expression", "expr.cond");
    assignment_expression();
    if (failed())
        return 0;
    if (conditional)
        conditional.value() = true;
    return finish_node(SyntaxKind::ConditionalExpression, mark, first);
}

/*
 * [expr.ass]/1: "The assignment operator (=) and the compound assignment
 * operators all group right-to-left": the right operand is an
 * initializer-clause, an assignment-expression or a braced-init-list.  The
 * left operand is a logical-or-expression, so a conditional-expression
 * with a '?' is not followed by an assignment-operator.
 *
 * Its other alternatives, yield-expression and throw-expression, are
 * yield-expression.cpp's and throw-expression.cpp's.
 */
NodeIndex Parser::assignment_expression()
{
    NestingLevel level(*this);
    if (!nesting_within_limit("an expression nested no deeper than this "
                              "implementation's limit"))
        return 0;
    if (at(StandardKeyword::Throw))
        return throw_expression();
    if (at(StandardKeyword::CoYield))
        return yield_expression();
    size_t mark = begin_node();
    TokenIndex first = position;
    bool conditional = false;
    NodeIndex n = conditional_expression(conditional);
    if (failed())
        return 0;
    if (conditional || !is_assignment_operator(peek()))
        return n;
    add_token();
    if (list_initialization_missing())
        return 0;
    initializer_clause();
    if (failed())
        return 0;
    return finish_node(SyntaxKind::AssignmentExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
