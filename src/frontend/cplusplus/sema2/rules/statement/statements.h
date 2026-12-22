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
    /* [stmt.if]/2: a constexpr if's value, and the statement it is */
    Analysed<bool> constexpr_if_value(Expression condition);
    Statement constexpr_if_taken(Location at, Optional<Statement> init,
                                 Optional<Statement> taken);

    /* [except.pre]/1: the handlers of `handler_seq` for `body`, a
       try-block's or a function-try-block's */
    Analysed<Statement> guarded(Location at, Statement body,
                                SyntaxElement handler_seq);

    /* [stmt.return]/2 of an analysed operand, which a placeholder return
       type is deduced from (return-type-deduction.cpp) */
    Analysed<Statement> return_value(Location at, Expression value);
    /* [dcl.spec.auto]/3: a return statement without an operand, or the end
       of a function that has none */
    Checked deduce_void_return(Location at);

    /* [except.handle]/1: what a handler catches (none: ...), a dependent
       type as written, and the variable it declares */
    struct Caught {
        Optional<Type> type;
        Optional<Variable> variable;
    };
    Analysed<Caught> caught(Location at, Type type, Optional<Name> name);

  private:
    Variable caught_variable(Location at, Name name, Type type);
    Checked deduce_return_type(Location at, Type type);
    /* [except.pre] (rules/exception/try-block.cpp) */
    Analysed<Statement> try_block(TryBlock written);
    Analysed<Statement> handler(syntax::Handler written, bool last);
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
