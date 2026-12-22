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
    /* (after an ill-formed statement the ones after it are analysed too,
       for their errors: the block is ill-formed; a name an ill-formed
       declaration would have declared is refused where it is used) */
    Optional<Failed> failed;
    for (syntax::Statement s : written.statement_seq().statements()) {
        auto analysed = statement(s);
        if (!analysed && analysed.failure().why == Failure::Diagnosed &&
            (ExpressionStatement::accepts(s.kind()) ||
             SimpleDeclaration::accepts(s.kind()))) {
            failed = analysed.failure();
            continue;
        }
        if (!analysed)
            return analysed.failure();
        statements.append(*analysed);
    }
    if (failed)
        return *failed;
    if (context.binary_count() != operators)
        unused_values(statements);
    Statement compound =
        new (context) CompoundNode(context.location(written), statements);
    if (Checked checked = fallthrough_precedes_label(compound, false); !checked)
        return checked.failure();
    return compound;
}

} // namespace cplusplus::sema2
