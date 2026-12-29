/*
 * compound-statement.cpp: [stmt.block] Compound statement or block.
 *
 *     compound-statement:
 *         { statement-seq_opt }
 *
 *     statement-seq:
 *         statement
 *         statement-seq statement
 *
 * [basic.scope.block]/1: "A name declared in a block ([stmt.block]) is
 * local to that block; it has block scope."  A statement-seq of one
 * statement passes it on.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::compound_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* { */
    DeclarativeRegion block(names, ScopeKind::Block);
    size_t sequence_mark = begin_node();
    TokenIndex sequence_first = position;
    unsigned count = 0;
    while (!at(PreprocessingOpOrPunc::RightBrace) && !at_end()) {
        statement();
        if (failed())
            return 0;
        count++;
    }
    if (count > 1)
        finish_node(SyntaxKind::StatementSeq, sequence_mark, sequence_first);
    if (!accept(PreprocessingOpOrPunc::RightBrace))
        return expected("'}' to end the compound-statement", "stmt.block");
    return finish_node(SyntaxKind::CompoundStatement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
