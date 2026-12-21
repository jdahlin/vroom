/*
 * statements.h: the rules of [stmt] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class StatementRules
{
  public:
    explicit StatementRules(Context &context) : context(context)
    {
    }
    /* [stmt.pre]/1 */
    Analysed<Statement> statement(syntax::Statement written);
    /* [stmt.block] */
    Analysed<Statement> compound_statement(syntax::CompoundStatement written);

  private:
    /* [stmt.jump] */
    Analysed<Statement> jump_statement(syntax::Jump written);
    /* [stmt.return] */
    Analysed<Statement> return_statement(syntax::Jump written);
    /* [stmt.select] */
    Analysed<Statement> selection_statement(SelectionStatement written);
    Analysed<Statement> substatement(SyntaxElement written);
    Analysed<Statement> switch_statement(SelectionStatement written,
                                         syntax::SelectionParts parts);
    Checked distinct_cases(Statement body, Type type);
    Analysed<Statement> labeled_statement(LabeledStatement written);
    /* [dcl.attr.grammar]/5: the attributes that appertain to a statement */
    Analysed<Statement> attributed_statement(AttributedStatement written);
    Checked fallthrough_precedes_label(Statement block, bool last);
    Checked fallthrough_not_last(Statement body);
    Failed fallthrough_misplaced(Statement fallthrough);
    Checked jump_into_scope(LabeledStatement written);
    Checked case_fits(SyntaxElement operand, Expression value,
                      Type switch_type);
    /* [stmt.iter] */
    Analysed<Statement> iteration_statement(IterationStatement written);
    Analysed<Statement> loop_body(SyntaxElement written);
    Analysed<Expression> bool_condition(SyntaxElement written);
    Analysed<Statement> break_or_continue(syntax::Jump written, bool is_break);
    /* [stmt.expr] */
    Analysed<Statement> expression_statement(ExpressionStatement written);
    void unused_result(Expression discarded);
    void unused_values(const ScratchFrame<Statement> &statements);
    /* [stmt.dcl] */
    Analysed<Statement>
    declaration_statement(syntax::SimpleDeclaration written);
    Analysed<Statement> alias_statement(syntax::AliasDeclaration written);

    Context &context;
};

} // namespace cplusplus::sema2
