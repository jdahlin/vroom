/*
 * coroutine-return-statement.cpp: [stmt.return.coroutine] CoroutineReturn.
 *
 *     coroutine-return-statement:
 *         co_return expr-or-braced-init-list_opt ;
 *
 * /2: "A coroutine returns to its caller or resumer by the
 * coroutine-return-statement or when suspended": it calls the promise's
 * return_void(), or return_value(expression), and is an expression
 * statement of that call.  Not analysed yet: a braced-init-list operand, the end of the body without a co_return (/3), and the
 * destruction of variables and final suspension that follow.
 */
#include "../../cplusplus-internal.h"
#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* [stmt.return.coroutine]/2 */
AnalysisResult
SemanticAnalysis::coroutine_return_statement(CoroutineReturnStatement n,
                                             SemanticIndex &built)
{
    /* the elements: co_return, the operand if any, ; */
    SyntaxElement operand;
    if (n.size() == 3)
        operand = first_element(n.elements(1));
    else if (n.size() != 2)
        return not_supported_because(n, "stmt.return.coroutine",
                                     "a coroutine return of unexpected shape");
    TokenIndex at = n.first_token();
    ExpressionMeaning promise;
    VTRY(r, coroutine_promise(n, promise));
    ExpressionMeaning call;
    if (operand && operand.is(SyntaxKind::BracedInitList)) {
        uint32_t name = tokens.files.identifiers.intern("return_value", 12) + 1;
        VTRY_SET(r, range_call(n, at, promise, name, true, call, {}, operand));
    } else if (operand) {
        ExpressionMeaning value;
        VTRY_SET(r, expression(operand, value));
        if (fundamental_of(value.type) == FundamentalType::Void) {
            /* /2: "If the operand is a void expression, it is evaluated as
               a discarded-value expression followed by a call to
               p.return_void()" */
            uint32_t name =
                tokens.files.identifiers.intern("return_void", 11) + 1;
            VTRY_SET(r, range_call(n, at, promise, name, true, call));
            call.node = expression_node(SemanticNode::Kind::Comma, call, at,
                                        value.node, call.node);
        } else {
            uint32_t name =
                tokens.files.identifiers.intern("return_value", 12) + 1;
            VTRY_SET(r, range_call(n, at, promise, name, true, call, value));
        }
    } else {
        uint32_t name = tokens.files.identifiers.intern("return_void", 11) + 1;
        VTRY_SET(r, range_call(n, at, promise, name, true, call));
    }
    built = statement_node(SemanticNode::Kind::CoroutineReturn, at, call.node);
    return AnalysisResult::WellFormed;
}

} // namespace cplusplus
