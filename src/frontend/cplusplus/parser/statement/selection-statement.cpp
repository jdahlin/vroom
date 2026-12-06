/*
 * selection-statement.cpp: [stmt.select] Selection statements, with [stmt.if]
 * and [stmt.switch].
 *
 *     selection-statement:
 *         if constexpr_opt ( init-statement_opt condition ) statement
 *         if constexpr_opt ( init-statement_opt condition ) statement else statement
 *         switch ( init-statement_opt condition ) statement
 *
 * [stmt.select]/1: "In clause [stmt.stmt], the term substatement refers to
 * the contained statement or statements": an else belongs to the innermost
 * if that has none ([stmt.if]/1's "the second substatement").  The names
 * the init-statement and the condition declare are local to the statement
 * ([basic.scope.block]/3).  The init-statement is P0305R1's (C++17) and if
 * constexpr P0292R2's; before them both are [ext.clang] clang's extensions,
 * P9's, as is P1938R3's if consteval (C++23).
 */
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::selection_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    const ImplementationDefinedBehavior &b = tokens.files.behavior;
    bool if_ = at(StandardKeyword::if_);
    add_token();
    if (if_ && at(StandardKeyword::constexpr_)) {
        if (!b.has(LanguageFeature::constexpr_if))
            return beyond_this_step();
        add_token();
    } else if (if_ && (at(StandardKeyword::consteval_) ||
                       at(PreprocessingOpOrPunc::EXCLAMATION))) {
        /* P1938R3 (C++23), [stmt.if]: if !_opt consteval compound-statement
           (else compound-statement)_opt: no parentheses, and both
           substatements are compound-statements (clang: "expected { after
           else"); n4861 has not got it yet */
        accept(PreprocessingOpOrPunc::EXCLAMATION);
        if (!accept(StandardKeyword::consteval_))
            return expected("'consteval' after 'if !'", "stmt.if");
        if (!at(PreprocessingOpOrPunc::LEFT_BRACE))
            return expected("a compound-statement after 'if consteval'",
                            "stmt.if");
        compound_statement();
        if (failed())
            return 0;
        if (accept(StandardKeyword::else_)) {
            if (!at(PreprocessingOpOrPunc::LEFT_BRACE))
                return expected("a compound-statement after else of an "
                                "if consteval",
                                "stmt.if");
            compound_statement();
            if (failed())
                return 0;
        }
        return finish_node(SyntaxKind::selection_statement, mark, first);
    }
    if (!accept(PreprocessingOpOrPunc::LEFT_PARENTHESIS)) {
        if (if_)
            return expected("'(' after if", "stmt.if");
        return expected("'(' after switch", "stmt.switch");
    }
    DeclarativeRegion statement_scope(names, ScopeKind::Block);
    if (scan_parenthesized(*this).semicolons) {
        if (!b.has(LanguageFeature::selection_init_statement))
            return beyond_this_step();
        init_statement();
        if (failed())
            return 0;
    }
    condition(PreprocessingOpOrPunc::RIGHT_PARENTHESIS);
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RIGHT_PARENTHESIS))
        return expected("')' after the condition", "stmt.select");
    substatement();
    if (failed())
        return 0;
    if (if_ && accept(StandardKeyword::else_)) {
        substatement();
        if (failed())
            return 0;
    }
    return finish_node(SyntaxKind::selection_statement, mark, first);
}

} // namespace cplusplus
