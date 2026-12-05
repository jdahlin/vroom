/*
 * expression-statement.cpp: [stmt.expr] Expression statement.
 *
 *     expression-statement:
 *         expression_opt ;
 *
 * [stmt.expr]/1: "An expression statement with the expression missing is
 * called a null statement."
 */
#include "frontend/cplusplus/sema.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/* [stmt.expr]/1: "The expression is a discarded-value expression"; an
   expression-statement without the expression is a null statement */
analysis_result semantic_analysis::expression_statement(ExpressionStatement n,
                                                        uint32_t &built)
{
    if (n.size() == 1) {
        built = statement_node(semantic_node::Kind::null_statement,
                               n.first_token());
        return analysis_result::well_formed;
    }
    if (n.size() != 2)
        return not_supported_because(
            n, "stmt.expr", "an expression statement of unexpected shape");
    expression_meaning m;
    analysis_result r = expression(n[0], m);
    /* [expr.mptr.oper]/6: "If the result of .* or ->* is a function, then
       that result can be used only as the operand for the function call
       operator ()" */
    SyntaxElement operand = n[0];
    while (operand.is(syntax_kind::primary_expression) && operand.size() == 3 &&
           operand[0].is(preprocessing_op_or_punc::LEFT_PARENTHESIS))
        operand = operand[1];
    if (r == analysis_result::well_formed &&
        operand.is(syntax_kind::pm_expression) &&
        type_table[m.type.unqualified()].kind == type::Kind::function)
        return ill_formed(n,
                          "a bound member function can be used only as the "
                          "operand of a call",
                          "expr.mptr.oper");
    if (r == analysis_result::well_formed && in_constexpr_function() &&
        destroyed_temporary(m))
        return not_supported_because(
            n, "class.temporary",
            "a discarded temporary that needs destruction in a constexpr "
            "function");
    built = statement_node(semantic_node::Kind::expression_statement,
                           n.first_token(), m.node);
    /* as written: its value is discarded (the lowering materializes a
       class prvalue), unlike a statement that initializes a subobject */
    if (built)
        semantics[built].c = 1;
    return r;
}

} // namespace cplusplus
