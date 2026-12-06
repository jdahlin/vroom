/*
 * stringize-operator.cpp: [cpp.stringize] The # operator.
 *
 * [cpp.stringize]/2: "A character string literal is a string-literal with
 * no prefix.  If, in the replacement list, a parameter is immediately
 * preceded by a # preprocessing token, both are replaced by a single
 * character string literal preprocessing token that contains the spelling
 * of the preprocessing token sequence for the corresponding argument
 * (excluding placemarker tokens)."
 */
#include "../cplusplus-internal.h"
#include "common/span.h"

namespace cplusplus
{

/*
 * [cpp.stringize]/2: "Each occurrence of white space between the
 * stringizing argument's preprocessing tokens becomes a single space
 * character in the character string literal.  White space before the first
 * preprocessing token and after the last preprocessing token comprising the
 * stringizing argument is deleted.  Otherwise, the original spelling of
 * each preprocessing token in the stringizing argument is retained in the
 * character string literal, except for special handling for producing the
 * spelling of string-literals and character-literals: a \ character is
 * inserted before each " and \ character of a character-literal or
 * string-literal (including the delimiting " characters). ... The character
 * string literal corresponding to an empty stringizing argument is ""."
 */
PreprocessingToken Preprocessor::stringize(const PreprocessingToken *tokens,
                                           size_t count, source_location at)
{
    OwnedBuffer text, spelling;
    common::buffer_append(text.get(), "\"", 1);
    bool first = true;
    for (auto &token : common::vspan(tokens, count)) {
        const PreprocessingToken &t = token;
        if (t.kind == PreprocessingTokenKind::Placemarker)
            continue;
        if (!first && (t.after_white_space || t.at_start_of_line))
            common::buffer_append(text.get(), " ", 1);
        first = false;
        spelling.clear();
        files.spelling(t, spelling.get());
        bool literal =
            t.kind == PreprocessingTokenKind::string_literal ||
            t.kind == PreprocessingTokenKind::UserDefinedStringLiteral ||
            t.kind == PreprocessingTokenKind::CharacterLiteral ||
            t.kind == PreprocessingTokenKind::UserDefinedCharacterLiteral;
        for (size_t k = 0; k < spelling.size(); k++) {
            char c = spelling.data()[k];
            if (literal && (c == '"' || c == '\\'))
                common::buffer_append(text.get(), "\\", 1);
            /* [impl.clang] a new-line (inside a raw string literal) is written
               as an escape sequence */
            if (c == '\n') {
                common::buffer_append(text.get(), "\\n", 2);
                continue;
            }
            common::buffer_append(text.get(), &c, 1);
        }
    }
    /* "If the replacement that results is not a valid character string
       literal, the behavior is undefined": [impl.clang] clang drops a final \ that
       would escape the closing quote */
    size_t backslashes = 0;
    while (backslashes < text.size() - 1 &&
           text.data()[text.size() - 1 - backslashes] == '\\')
        backslashes++;
    if (backslashes % 2) {
        diagnostics.issue(DiagnosticId::pp_invalid_string_literal, at);
        text.get()->n--;
    }
    common::buffer_append(text.get(), "\"", 1);
    PreprocessingToken result;
    spelled(text.data(), text.size(), &result);
    return result;
}

/* a preprocessing token phase 4 makes from its spelling, lexed from a
   piece of clang's "scratch space"; false unless the spelling is exactly
   one preprocessing token ([cpp.concat]/3) */
bool Preprocessor::spelled(const char *text, size_t length,
                           PreprocessingToken *out)
{
    SourceFiles::Entry &e = files.scratch_text(text, length);
    source_location start =
        e.base + e.file.size - static_cast<uint32_t>(length);
    DiagnosticsSuppressed quiet(diagnostics);
    *out = files.next(e);
    out->at_start_of_line = false;
    out->after_white_space = false;
    if (out->kind == PreprocessingTokenKind::EndOfFile ||
        out->location != start || out->extent != length)
        return false;
    return files.next(e).kind == PreprocessingTokenKind::EndOfFile;
}

} // namespace cplusplus
