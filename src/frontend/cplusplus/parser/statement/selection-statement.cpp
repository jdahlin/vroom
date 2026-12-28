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
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {
#include "ambiguity-resolution.h"

namespace cplusplus
{

NodeIndex Parser::selection_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    bool if_ = at(StandardKeyword::If);
    add_token();
    if (if_ && at(StandardKeyword::Constexpr)) {
        /* [stmt.if]/2; before C++17 clang's extension, as libc++ uses it
           in C++14 ([ext:clang_later_edition_features]) */
        if (later_edition_extension(LanguageFeature::ConstexprIf, position))
            diagnostics.issue(DiagnosticId::ExtConstexprIf,
                              tokens.location(position));
        add_token();
    } else if (if_ && (at(StandardKeyword::Consteval) ||
                       at(PreprocessingOpOrPunc::Exclamation))) {
        /* P1938R3 (C++23), [stmt.if]: if !_opt consteval compound-statement
           (else compound-statement)_opt: no parentheses, and both
           substatements are compound-statements (clang: "expected { after
           else"); n4861 has not got it yet */
        accept(PreprocessingOpOrPunc::Exclamation);
        if (!accept(StandardKeyword::Consteval))
            return expected("'consteval' after 'if !'", "stmt.if");
        if (!at(PreprocessingOpOrPunc::LeftBrace))
            return expected("a compound-statement after 'if consteval'",
                            "stmt.if");
        compound_statement();
        if (failed())
            return 0;
        if (accept(StandardKeyword::Else)) {
            if (!at(PreprocessingOpOrPunc::LeftBrace))
                return expected("a compound-statement after else of an "
                                "if consteval",
                                "stmt.if");
            compound_statement();
            if (failed())
                return 0;
        }
        return finish_node(SyntaxKind::SelectionStatement, mark, first);
    }
    if (!accept(PreprocessingOpOrPunc::LeftParenthesis)) {
        if (if_)
            return expected("'(' after if", "stmt.if");
        return expected("'(' after switch", "stmt.switch");
    }
    DeclarativeRegion statement_scope(names, ScopeKind::Block);
    if (scan_parenthesized(*this).semicolons) {
        /* [stmt.select]'s init-statement; before C++17 clang's
           extension ([ext:clang_later_edition_features]) */
        if (later_edition_extension(LanguageFeature::SelectionInitStatement,
                                    position)) {
            int which = 1;
            if (if_)
                which = 0;
            diagnostics.issue(DiagnosticId::ExtInitStatement,
                              tokens.location(position))
                << which;
        }
        init_statement();
        if (failed())
            return 0;
    }
    condition(PreprocessingOpOrPunc::RightParenthesis);
    if (failed())
        return 0;
    if (!accept(PreprocessingOpOrPunc::RightParenthesis))
        return expected("')' after the condition", "stmt.select");
    substatement();
    if (failed())
        return 0;
    if (if_ && accept(StandardKeyword::Else)) {
        substatement();
        if (failed())
            return 0;
    }
    return finish_node(SyntaxKind::SelectionStatement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
