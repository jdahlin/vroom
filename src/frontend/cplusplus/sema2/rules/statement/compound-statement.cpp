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
    for (syntax::Statement s : written.statement_seq().statements()) {
        auto analysed = statement(s);
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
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
