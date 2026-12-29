/*
 * pragmas.cpp: the pragmas GCC and clang have that the front end acts on
 * ([cpp.pragma]: each behaves "in an implementation-defined manner"); the
 * C preprocessor (frontend/pp/) runs once, push_macro, pop_macro, GCC poison,
 * GCC dependency and GCC system_header itself:
 *
 *   [ext:gnu_pragmas] (GNU cpp manual 7, Pragmas)
 *     #pragma GCC diagnostic ...    pragma-diagnostic.cpp
 *     #pragma GCC warning "text"    a warning, an error
 *     #pragma GCC error "text"
 *   [ext:gnu_pragma_message] (GCC manual 6.62.11)
 *     #pragma message("text")       a warning
 *
 * clang spells GCC's also #pragma clang ...
 */
module;

#include <stddef.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/* #pragma message("..."), GCC warning "...", GCC error "...": the string
   literals, concatenated, are the message */
void Preprocessor::pragma_message(const PreprocessingToken *t, size_t count,
                                  int kind)
{
    size_t i = 1;
    bool parenthesized =
        i < count && is_operator(t[i], PreprocessingOpOrPunc::LeftParenthesis);
    if (parenthesized)
        i++;
    OwnedBuffer message, piece;
    size_t strings = 0;
    for (; i < count && is_string_literal(t[i]); i++, strings++) {
        if (!string_contents(t[i], piece))
            break;
        common::buffer_append(message.get(), piece.data(), piece.size());
    }
    if (!strings ||
        (parenthesized &&
         (i >= count ||
          !is_operator(t[i], PreprocessingOpOrPunc::RightParenthesis)))) {
        diagnostics.issue(DiagnosticId::ErrPragmaMessageMalformed,
                          location_of(t, count, i, pragma_end))
            << kind;
        return;
    }
    DiagnosticId id = DiagnosticId::WarnPragmaMessage;
    if (kind == 2)
        id = DiagnosticId::ErrPragmaMessage;
    diagnostics.issue(id, t[0].location).text(message.data(), message.size());
}

/* true if the pragma is one of these */
bool Preprocessor::gnu_pragma(const PreprocessingToken *t, size_t count)
{
    if (spelled_as(files, t[0], "message") &&
        behavior.has(Extension::GnuPragmaMessage)) {
        pragma_message(t, count, 0);
        return true;
    }
    bool gcc = spelled_as(files, t[0], "GCC"),
         clang = spelled_as(files, t[0], "clang");
    if (!(gcc || clang) || count < 2 || !behavior.has(Extension::GnuPragmas))
        return false;
    if (spelled_as(files, t[1], "diagnostic")) {
        gnu_pragma_diagnostic(t + 1, count - 1);
        return true;
    }
    if (gcc && (spelled_as(files, t[1], "warning") ||
                spelled_as(files, t[1], "error"))) {
        int kind = 2; /* GCC error */
        if (spelled_as(files, t[1], "warning"))
            kind = 1;
        pragma_message(t + 1, count - 1, kind);
        return true;
    }
    return false;
}

} // namespace cplusplus

} // extern "C++"
