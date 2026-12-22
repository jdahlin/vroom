/*
 * compound-statement.cpp: [stmt.block] Compound statement or block.
 *
 *     compound-statement:
 *         { statement-seq_opt }
 */
#include "../../context/statement-nodes.h"
#include "statements.h"

namespace cplusplus::sema2
{

/* [stmt.block]/1: "A compound statement (also known as a block) groups a
   sequence of statements"; [basic.scope.block]/1: it is a block scope */
Analysed<Statement>
StatementRules::compound_statement(syntax::CompoundStatement written,
                                   bool value)
{
    BlockScope block(context);
    ScratchFrame<sema2::Statement> statements(context.scratch);
    uint32_t operators = context.binary_count();
    /* (after an ill-formed expression-statement or declaration, whose names
       it did not declare are refused, the statements after it are analysed
       too, for their errors: the block is ill-formed) */
    Optional<Failed> failed;
    Optional<sema2::Statement> previous;
    Optional<ExpressionStatement> last;
    if (value)
        last = syntax::last_expression_statement(written);
    for (syntax::Statement s : written.statement_seq().statements()) {
        if (last && s == *last)
            break;
        auto analysed = statement(s);
        if (!analysed && analysed.failure().why == Failure::Diagnosed &&
            (ExpressionStatement::accepts(s.kind()) ||
             LabeledStatement::accepts(s.kind()) ||
             IterationStatement::accepts(s.kind()) ||
             SelectionStatement::accepts(s.kind()) ||
             CompoundStatement::accepts(s.kind()) ||
             SimpleDeclaration::accepts(s.kind()))) {
            if (SimpleDeclaration::accepts(s.kind()))
                context.names_refused(s);
            failed = analysed.failure();
            previous = none_value;
            continue;
        }
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
        previous = *analysed;
    }
    if (failed) {
        /* (a switch's body, whose end the switch does not check now) */
        Optional<Scope> outer = context.scope().enclosing();
        if (previous && outer && context.nesting.switch_outer &&
            outer->enclosing() == context.nesting.switch_outer)
            (void)fallthrough_not_last(*previous);
        return *failed;
    }
    if (context.binary_count() != operators)
        unused_values(statements);
    if (last) {
        auto analysed = value_statement(*last);
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
    }
    Statement compound =
        new (context) CompoundNode(context.location(written), statements);
    if (Checked checked = fallthrough_precedes_label(compound, false); !checked)
        return checked.failure();
    /* (the function's body, directly in its parameters' scope) */
    if (context.scope().enclosing()->kind() == ScopeKind::FunctionParameters)
        if (Checked checked = check_jumps(); !checked)
            return checked.failure();
    return compound;
}

} // namespace cplusplus::sema2
