/*
 * await-expression.cpp: [expr.await] Await.
 *
 *     await-expression:
 *         co_await cast-expression
 *
 * The operand's awaiter (/3.2: the operand itself, or what its
 * operator co_await gives) and the type of the expression, the result of
 * the awaiter's await_resume ([expr.await]/3.5).  Not analysed yet: the
 * promise's await_transform (/3.2), await_ready and await_suspend, and
 * where the expression may appear ([expr.await]/2).
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/*
 * [expr.await]/3.2: "a is the cast-expression if the await-expression was
 * implicitly produced by a yield-expression, an initial suspend point, or
 * a final suspend point.  Otherwise, the unevaluated operand of a
 * co_await is a ... a class member access of operator co_await, or the
 * name's ADL function, is o"; /3.5: "the await-expression has the same
 * type and value category as the await_resume call expression".
 */
AnalysisResult SemanticAnalysis::await_expression(AwaitExpression n,
                                                  ExpressionMeaning &m)
{
    ExpressionMeaning operand;
    VTRY(r, expression(first_element(n.elements(1)), operand));
    ExpressionMeaning awaiter = operand;
    TokenIndex at = n.first_token();
    if (type_table[operand.type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(n, "expr.await",
                                     "an operand that is no class object");
    require_complete(operand.type);
    bool ambiguous = false;
    const sema::Class c = class_of(operand.type);
    if (class_member_lookup(c, operator_identifier(" co_await", 9),
                            ambiguous) &&
        !ambiguous) {
        VTRY_SET(r,
                 range_call(n, at, operand, operator_identifier(" co_await", 9),
                            true, awaiter));
    }
    if (type_table[awaiter.type.unqualified()].kind != Type::Kind::ClassType)
        return not_supported_because(n, "expr.await",
                                     "an awaiter that is no class object");
    require_complete(awaiter.type);
    uint32_t resume = tokens.files.identifiers.intern("await_resume", 12) + 1;
    ExpressionMeaning value;
    VTRY_SET(r, range_call(n, at, awaiter, resume, true, value));
    m = value;
    m.node = expression_node(SemanticNode::Kind::Await, m, at, awaiter.node,
                             value.node);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
