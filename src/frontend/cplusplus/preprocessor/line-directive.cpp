/*
 * line-directive.cpp: [cpp.line] Line control.  GNU's line markers are
 * ext/gnu/line-marker.cpp.
 *
 * [cpp.line]/2: "The line number of the current source line is one greater
 * than the number of new-line characters read or introduced in translation
 * phase 1 while processing the source file to the current token."
 */
#include <stdio.h>
#include <stdlib.h>

#include "../cplusplus-internal.h"

namespace cplusplus
{

/* the diagnostic of a #line or line marker without a number */
static DiagnosticId requires_integer(bool gnu_marker)
{
    if (gnu_marker)
        return DiagnosticId::ErrPpLinemarkerRequiresInteger;
    return DiagnosticId::ErrPpLineRequiresInteger;
}

/* [cpp.line]/3: "If the digit sequence specifies zero or a number greater
   than 2147483647, the behavior is undefined"; clang allows both, with
   warnings.  False if the token is no digit-sequence. */
bool Preprocessor::line_number(const PreprocessingToken &t, bool gnu_marker,
                               uint32_t *value)
{
    if (t.kind != PreprocessingTokenKind::PpNumber) {
        diagnostics.issue(requires_integer(gnu_marker), t.location);
        return false;
    }
    OwnedBuffer s;
    files.spelling(t, s.get());
    uint32_t v = 0;
    for (size_t i = 0; i < s.size(); i++) {
        char c = s.data()[i];
        /* a digit separator ([lex.icon]) is not part of a digit-sequence */
        if (c < '0' || c > '9') {
            diagnostics.issue(DiagnosticId::ErrPpLineDigitSequence, t.location)
                << static_cast<int>(gnu_marker);
            return false;
        }
        uint32_t next = v * 10 + static_cast<uint32_t>(c - '0');
        if (next < v) {
            diagnostics.issue(requires_integer(gnu_marker), t.location);
            return false;
        }
        v = next;
    }
    if (s.data()[0] == '0' && v)
        diagnostics.issue(DiagnosticId::WarnPpLineDecimal, t.location)
            << static_cast<int>(gnu_marker);
    *value = v;
    return true;
}

/* the contents of a character string literal ([cpp.line]/4), its escape
   sequences replaced; false if the token is none */
bool Preprocessor::string_contents(const PreprocessingToken &t,
                                   OwnedBuffer &out)
{
    if (t.kind != PreprocessingTokenKind::StringLiteral ||
        t.prefix != EncodingPrefix::None)
        return false;
    LiteralValue string = files.value_of(files.convert(t));
    const uint32_t *units = files.phase7().string_code_units();
    out.clear();
    for (uint32_t i = 0; i < string.string_length; i++) {
        char c = static_cast<char>(units[string.string_offset + i]);
        common::buffer_append(out.get(), &c, 1);
    }
    return true;
}

/* the presumed line and name start at the line after the directive */
/* the offset in e of the new-line that ends the directive */
static uint32_t directive_line_end(const SourceFiles::Entry &e,
                                   SourceLocation directive_end)
{
    uint32_t next = directive_end - e.base;
    while (next < e.file.size && e.file.physical_characters[next] != '\n' &&
           e.file.physical_characters[next] != '\r')
        next++;
    if (next < e.file.size && e.file.physical_characters[next] == '\r' &&
        e.file.physical_characters[next + 1] == '\n')
        next++;
    return next;
}

void Preprocessor::set_presumed_line(uint32_t line, const char *name,
                                     size_t length)
{
    SourceFiles::Entry &e = *inclusions.back().file;
    uint32_t next = directive_line_end(e, directive_end);
    OwnedString copy(name, length);
    e.file.add_line_directive(next + 1, line, copy.c_str(), length);
}

/* the presumed name stays */
void Preprocessor::set_presumed_line(uint32_t line)
{
    const SourceFiles::Entry &e = *inclusions.back().file;
    const char *name =
        e.file.position(directive_line_end(e, directive_end)).file_name;
    set_presumed_line(line, name, strlen(name));
}

/*
 * [cpp.line]/3: "# line digit-sequence new-line causes the implementation
 * to behave as if the following sequence of source lines begins with a
 * source line that has a line number as specified by the digit sequence";
 * /4 with a string-literal "changes the presumed name of the source file";
 * /5 "The preprocessing tokens after line on the directive are processed
 * just as in normal text".
 */
void Preprocessor::directive_line(const PreprocessingToken &name)
{
    (void)name;
    OwnedArray<PreprocessingToken> line, operands;
    for (PreprocessingToken t = directive_token(); !is_end(t);
         t = directive_token())
        line.append(t);
    size_t depth = contexts.size();
    push_tokens(line.data(), line.size(), -1, true);
    for (PreprocessingToken t; read_expanded(t);)
        operands.append(t);
    while (contexts.size() > depth)
        pop_context();
    if (operands.empty()) {
        diagnostics.issue(DiagnosticId::ErrPpLineRequiresInteger,
                          directive_end);
        return;
    }
    uint32_t number = 0;
    if (!line_number(operands[0], false, &number))
        return;
    /* [cpp.line]/3: "If the digit sequence specifies zero or a number
       greater than 2147483647, the behavior is undefined": [impl.clang]
       both are accepted, with warnings, and C++98's limit is 32767 */
    if (number == 0)
        diagnostics.issue(DiagnosticId::ExtPpLineZero, operands[0].location);
    uint32_t limit = 32768u;
    if (behavior.has(LanguageFeature::LongLong))
        limit = 2147483648u;
    if (number >= limit)
        diagnostics.issue(DiagnosticId::ExtPpLineTooBig, operands[0].location)
            << static_cast<int64_t>(limit);
    else if (behavior.has(LanguageFeature::LongLong) && number >= 32768)
        diagnostics.issue(DiagnosticId::WarnCxx98CompatPpLineTooBig,
                          operands[0].location);
    OwnedBuffer presumed;
    if (operands.size() > 1 && !string_contents(operands[1], presumed)) {
        /* [cpp.line]/1: "The string-literal of a #line directive, if
           present, shall be a character string literal." */
        diagnostics.issue(DiagnosticId::ErrPpLineInvalidFilename,
                          operands[1].location);
        return;
    }
    if (operands.size() > 2)
        diagnostics.issue(DiagnosticId::ExtPpExtraTokensAtEol,
                          operands[2].location)
            << "line";
    if (operands.size() > 1)
        set_presumed_line(number, presumed.data(), presumed.size());
    else
        set_presumed_line(number);
}

} // namespace cplusplus
