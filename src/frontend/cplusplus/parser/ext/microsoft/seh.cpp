/*
 * seh.cpp: [ext:microsoft_seh] (MSVC, try-except and try-finally
 * statements): structured exception handling, clang's ParseSEHTryBlock and
 * ParseSEHLeaveStatement under -fms-extensions:
 *
 *     statement:
 *         microsoft-seh-try-statement
 *
 *     microsoft-seh-try-statement:
 *         __try compound-statement microsoft-seh-handler
 *
 *     microsoft-seh-handler:
 *         __except ( expression ) compound-statement
 *         __finally compound-statement
 *
 *     jump-statement:
 *         microsoft-seh-leave-statement
 *
 *     microsoft-seh-leave-statement:
 *         __leave ;
 *
 * __try, __finally and __leave are keywords; __except is an identifier
 * that only this production reads as one.
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

NodeIndex Parser::microsoft_seh_try_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __try */
    if (!at(PreprocessingOpOrPunc::LeftBrace))
        return expected("'{' to begin the __try's compound-statement",
                        "ext.microsoft");
    compound_statement();
    if (failed())
        return {};
    size_t handler_mark = begin_node();
    TokenIndex handler_first = position;
    if (at_word("__except")) {
        add_token();
        if (!accept(PreprocessingOpOrPunc::LeftParenthesis))
            return expected("'(' after __except", "ext.microsoft");
        expression();
        if (failed())
            return {};
        if (!accept(PreprocessingOpOrPunc::RightParenthesis))
            return expected("')' after the filter expression", "ext.microsoft");
    } else if (at(ExtensionKeyword::SehFinally)) {
        add_token();
    } else {
        return expected("'__except' or '__finally' block", "ext.microsoft");
    }
    if (!at(PreprocessingOpOrPunc::LeftBrace))
        return expected("'{' to begin the handler's compound-statement",
                        "ext.microsoft");
    compound_statement();
    if (failed())
        return {};
    finish_node(SyntaxKind::MicrosoftSehHandler, handler_mark, handler_first);
    return finish_node(SyntaxKind::MicrosoftSehTryStatement, mark, first);
}

NodeIndex Parser::microsoft_seh_leave_statement()
{
    size_t mark = begin_node();
    TokenIndex first = position;
    add_token(); /* __leave */
    if (!accept(PreprocessingOpOrPunc::Semicolon))
        return expected("';' after __leave", "ext.microsoft");
    return finish_node(SyntaxKind::MicrosoftSehLeaveStatement, mark, first);
}

} // namespace cplusplus

} // extern "C++"
