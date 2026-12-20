/*
 * compound-statement.cpp: [stmt.block] Compound statement or block.
 *
 *     compound-statement:
 *         { statement-seq_opt }
 */
#include "statements.h"

namespace cplusplus::sema2
{

/* [stmt.block]/1: "A compound statement defines a block scope"
   ([basic.scope.block]: no declarations in it yet, so no scope object) */
Analysed<Statement>
StatementRules::compound_statement(syntax::CompoundStatement written)
{
    OwnedArray<sema2::Statement> statements;
    for (syntax::Statement s : written.statement_seq().statements()) {
        auto analysed = statement(s);
        if (!analysed)
            return none_value;
        statements.append(*analysed);
    }
    return context.compound_statement(context.location(written), statements);
}

} // namespace cplusplus::sema2
