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
#include "frontend/cplusplus/sema.h"
#include "../../parser/statement/ambiguity-resolution.h"

namespace cplusplus
{

/*
 * [stmt.block]/1: "A compound statement (also known as a block) groups a
 * sequence of statements into a single statement."  [basic.scope.block]/1:
 * "A name declared in a block is local to that block".
 */
AnalysisResult SemanticAnalysis::compound_statement(CompoundStatement n,
                                                    EntityIndex conflicts,
                                                    uint32_t &built)
{
    ScopedValue outer(walk_state.current_scope);
    open_scope(conflicts, false);
    AnalysisResult r = block_items(n, built);
    return r;
}

/* the statements of a block, each with the place for the claims about its
   expressions just after it */
AnalysisResult SemanticAnalysis::block_items(SyntaxRef n, uint32_t &built)
{
    OwnedArray<SyntaxElement> items;
    for (auto c : n.elements()) {
        if (c.is(PreprocessingOpOrPunc::LeftBrace,
                 PreprocessingOpOrPunc::RightBrace))
            continue;
        if (c.is(SyntaxKind::StatementSeq)) {
            for (auto child : c.elements())
                items.append(child);
            continue;
        }
        items.append(c);
    }
    AnalysisResult result = AnalysisResult::WellFormed;
    ScopedValue<EntityIndex> defaults_scope(block_defaults_scope,
                                            walk_state.current_scope);
    ScopedValue place(claim_place);
    ScopedValue place_scope(claim_scope);
    OwnedArray<uint32_t> statements;
    for (size_t i = 0; i < items.size(); i++) {
        SyntaxElement s = items[i];
        claim_place = s.token();
        if (!s.is_token())
            claim_place = s.end_token() - 1;
        claim_scope = walk_state.current_scope;
        uint32_t one = 0;
        /* [dcl.attr.fallthrough]/1: "The next statement that would be
           executed after a fallthrough statement shall be a labeled
           statement whose label is a case label or default label for the
           same switch statement": the next one of the block, else not
           analysed (clang: "fallthrough annotation does not directly
           precede switch label") */
        /* (a static_assert-declaration is not executed: libc++'s visit
           has one between the fallthrough and default) */
        size_t next = i + 1;
        while (next < items.size() &&
               items[next].is(SyntaxKind::StaticAssertDeclaration))
            next++;
        if (fallthrough_statement(s) &&
            ((next < items.size() && !case_or_default_label(items[next])) ||
             (next == items.size() && function_state.switches.empty()))) {
            result = worse(
                result, not_supported_because(
                            s, "dcl.attr.fallthrough",
                            "a fallthrough not directly before a case label"));
            statements.append(one);
            continue;
        }
        result = worse(result, statement(s, one));
        statements.append(one);
    }
    block_defaults_restore(walk_state.current_scope);
    built = block_statement(n.first_token(), statements);
    return result;
}

} // namespace cplusplus
