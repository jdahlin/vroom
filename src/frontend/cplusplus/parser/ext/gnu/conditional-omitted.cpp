/*
 * conditional-omitted.cpp: [ext:gnu_conditional_omitted] (GCC manual 6.8,
 * Conditionals with Omitted Operands): "The middle operand in a
 * conditional expression may be omitted.  Then if the first operand is
 * nonzero, its value is the value of the conditional expression."
 *
 *     conditional-expression:
 *         logical-or-expression ? : assignment-expression
 *
 * "Therefore, the expression x ? : y has the value of x if that is
 * nonzero; otherwise, the value of y.  This example is perfectly
 * equivalent to x ? x : y.  In this simple case, the ability to omit the
 * middle operand is not especially useful.  When it becomes useful is when
 * the first operand does, or may (if it is a macro argument), contain a
 * side effect.  Then repeating the operand in the middle would perform the
 * side effect twice.  Omitting the middle operand uses the value already
 * computed without the undesirable effects of recomputing it."
 *
 * The first operand is the second operand of [expr.cond] too (clang's
 * opaque value): when x and y are lvalues of one type, so is the result;
 * else x is converted as the operand of a unary operator is (an integral
 * type or an unscoped enumeration promoted: char ? : char is an int).
 * The semantic node is a conditional with no b: a is x converted to bool,
 * d is x converted as the second operand is (the same operand, which
 * lowering evaluates once through d), c is y.
 *
 * Analysed for an arithmetic, enumeration or pointer first operand; a class
 * one (converted to bool by a function) is not.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* at the ':' after the '?' of the conditional-expression that began at
   mark and first */
NodeIndex Parser::gnu_conditional_omitted(size_t mark, TokenIndex first,
                                          Optional<bool &> conditional)
{
    add_token(); /* : */
    assignment_expression();
    if (failed())
        return 0;
    if (conditional)
        conditional.value() = true;
    return finish_node(SyntaxKind::ConditionalExpression, mark, first);
}

} // namespace cplusplus

} // extern "C++"
