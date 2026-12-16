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
AnalysisResult SemanticAnalysis::expression_statement(ExpressionStatement n,
                                                      SemanticIndex &built)
{
    if (n.size() == 1) {
        built =
            statement_node(SemanticNode::Kind::NullStatement, n.first_token());
        return AnalysisResult::WellFormed;
    }
    if (n.size() != 2)
        return not_supported_because(
            n, "stmt.expr", "an expression statement of unexpected shape");
    ExpressionMeaning m;
    AnalysisResult r = expression(first_element(n.elements()), m);
    /* [expr.mptr.oper]/6: "If the result of .* or ->* is a function, then
       that result can be used only as the operand for the function call
       operator ()" */
    SyntaxElement operand = first_element(n.elements());
    while (operand.is(SyntaxKind::PrimaryExpression) && operand.size() == 3 &&
           first_element(operand.elements())
               .is(PreprocessingOpOrPunc::LeftParenthesis))
        operand = first_element(operand.elements(1));
    if (r == AnalysisResult::WellFormed &&
        operand.is(SyntaxKind::PmExpression) &&
        type_table[m.type.unqualified()].kind == Type::Kind::Function)
        return ill_formed(n,
                          "a bound member function can be used only as the "
                          "operand of a call",
                          "expr.mptr.oper");
    if (r == AnalysisResult::WellFormed && in_constexpr_function() &&
        destroyed_temporary(m))
        return not_supported_because(
            n, "class.temporary",
            "a discarded temporary that needs destruction in a constexpr "
            "function");
    /* as written: its value is discarded (the lowering materializes a
       class prvalue), unlike a statement that initializes a subobject */
    built = statement_node(SemanticNode::Kind::ExpressionStatement,
                           n.first_token(), m.node, 0, 1);
    if (r == AnalysisResult::WellFormed)
        return temporary_destroyed(n.first_token(), m);
    return r;
}

} // namespace cplusplus
