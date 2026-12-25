/*
 * expression-statement.cpp: [stmt.expr] Expression statement.
 *
 *     expression-statement:
 *         expression_opt ;
 */
#include "../template/unexpanded-packs.h"
#include "../../context/statement-nodes.h"
#include "statements.h"
#include "../../context/expression-nodes.h"
#include "../expression/expressions.h"
#include "../initialization/initialization.h"
#include "../overload/overloaded-address.h"

namespace cplusplus::sema2
{

/* [stmt.expr]/1: "The expression is a discarded-value expression"; "An
   expression statement with the expression missing is called a null
   statement." */
Analysed<Statement>
StatementRules::expression_statement(ExpressionStatement written)
{
    Location at = context.location(written);
    SyntaxElement operand = syntax::expression_statement_operand(written);
    if (!operand)
        return new (context) ExpressionStatementNode(at, none_value);
    ExpressionRules expressions(context);
    uint32_t binaries = context.binary_count();
    auto value = expressions.expression(operand);
    if (!value)
        return value.failure();
    if (Checked used = expressions.not_member_function(*value); !used)
        return used.failure();
    if (Checked checked =
            expanded(context, *value, value->where(), "expression");
        !checked)
        return checked.failure();
    /* [over.over]/1: a set of overloaded functions without a target */
    if (value->kind() == ExpressionKind::OverloadSet &&
        !value->is_type_dependent()) {
        value = OverloadedAddress(context).without_target(*value);
        if (!value)
            return value.failure();
    }
    if (Checked used = expressions.discarded(*value); !used)
        return used.failure();
    if (context.binary_count() != binaries) {
        InitializationRules(context).check_full_expression(*value);
        unused_result(*value);
    }
    /* [expr.context]/2: "If the (possibly converted) expression is a
       glvalue of volatile-qualified type and it is one of" an
       id-expression or an indirection (of the model's), "the
       lvalue-to-rvalue conversion is applied": the object is read (an
       array is not: [conv.lval]/1 takes a non-array type, and clang reads
       none; [impl.clang]: nor of a class, which it does not copy) */
    Expression discarded = *value;
    if (!discarded.is_prvalue() && discarded.type().is_volatile() &&
        !discarded.type().as_array() && !discarded.type().as_class() &&
        (discarded.kind() == ExpressionKind::Name ||
         discarded.kind() == ExpressionKind::Indirection)) {
        discarded = new (context) LvalueToRvalue{discarded};
    }
    return new (context) ExpressionStatementNode(at, discarded);
}

/* [impl.clang] -Wunused-comparison: a comparison's result discarded,
   reported with its statement (the other operators' results are
   -Wunused-value's, reported with their block: unused_values) */
void StatementRules::unused_result(Expression discarded)
{
    if (discarded.kind() != ExpressionKind::Binary)
        return;
    switch (discarded.binary_operator()) {
    case BinaryOperator::Equal:
    case BinaryOperator::NotEqual:
        context.warning(discarded.where(), "unused-comparison",
                        "equality comparison result unused");
        return;
    case BinaryOperator::Less:
    case BinaryOperator::Greater:
    case BinaryOperator::LessEqual:
    case BinaryOperator::GreaterEqual:
        context.warning(discarded.where(), "unused-comparison",
                        "relational comparison result unused");
        return;
    default:
        return;
    }
}

/* [impl.clang] -Wunused-value: an expression statement whose operator's
   result is discarded, at the end of its block as clang reports it */
void StatementRules::unused_values(const ScratchFrame<Statement> &statements)
{
    for (Statement s : statements) {
        if (s.kind() != StatementKind::Expression || !s.operand())
            continue;
        Expression e = *s.operand();
        bool compares = e.kind() == ExpressionKind::Binary &&
                        e.binary_operator() >= BinaryOperator::Less &&
                        e.binary_operator() <= BinaryOperator::NotEqual;
        if ((e.kind() == ExpressionKind::Binary && !compares) ||
            e.kind() == ExpressionKind::Unary)
            context.warning(e.where(), "unused-value",
                            "expression result unused");
    }
}

} // namespace cplusplus::sema2
