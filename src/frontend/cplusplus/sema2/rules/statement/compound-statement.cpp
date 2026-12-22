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
StatementRules::compound_statement(syntax::CompoundStatement written)
{
    BlockScope block(context);
    ScratchFrame<sema2::Statement> statements(context.scratch);
    uint32_t operators = context.binary_count();
    /* (after an ill-formed expression-statement or declaration, whose names
       it did not declare are refused, the statements after it are analysed
       too, for their errors: the block is ill-formed) */
    Optional<Failed> failed;
    Optional<sema2::Statement> last;
    for (syntax::Statement s : written.statement_seq().statements()) {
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
            last = none_value;
            continue;
        }
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
        last = *analysed;
    }
    if (failed) {
        /* (a switch's body, whose end the switch does not check now) */
        Optional<Scope> outer = context.scope().enclosing();
        if (last && outer && context.nesting.switch_outer &&
            outer->enclosing() == context.nesting.switch_outer)
            (void)fallthrough_not_last(*last);
        return *failed;
    }
    if (context.binary_count() != operators)
        unused_values(statements);
    Statement compound =
        new (context) CompoundNode(context.location(written), statements);
    if (Checked checked = fallthrough_precedes_label(compound, false); !checked)
        return checked.failure();
    return compound;
}

} // namespace cplusplus::sema2
