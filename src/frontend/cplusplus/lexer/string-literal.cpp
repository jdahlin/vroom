/*
 * string-literal.cpp: [lex.string] String literals and, since they end the same
 * way, [lex.ccon] Character literals, as preprocessing tokens: where each
 * ends.  Their values (phases 5 to 7) are not converted yet.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module cplusplus;

import :internal;

extern "C++" {

namespace cplusplus
{

/*
 * [lex.ccon]:
 *
 *     character-literal:
 *         encoding-prefix_opt ''' c-char-sequence '''
 *
 *     c-char:
 *         any member of the basic source character set except the single-quote ''', backslash '\', or new-line character
 *         escape-sequence
 *         universal-character-name
 *
 * [lex.string]:
 *
 *     string-literal:
 *         encoding-prefix_opt '"' s-char-sequence_opt '"'
 *         encoding-prefix_opt 'R' raw-string
 *
 * For the end of the token an escape-sequence matters only in that '\'
 * escapes the next character: "\"" does not end at its second quote.  `at`
 * is the opening quote.  Without a closing quote before the end of the line,
 * [lex.pptoken]/2 makes the behavior undefined ("If a ' or a " character
 * matches the last category, the behavior is undefined"); clang warns and
 * makes the rest of the line one token of that last category, as here.
 */
uint32_t Lexer::scan_character_or_string_literal(uint32_t at,
                                                 PreprocessingToken &token)
{
    TranslationCharacter open = peek(at);
    unsigned char quote = open.character;
    uint32_t p = at + open.extent;
    for (;;) {
        TranslationCharacter t = peek(p);
        if (!t.extent || t.character == '\n' || t.character == '\r') {
            diagnostics.issue(DiagnosticId::ExtUnterminatedCharOrString, at)
                << static_cast<int>(quote == '"');
            token.kind = PreprocessingTokenKind::OtherCharacter;
            return p;
        }
        if (t.extent != 1) {
            token.spelling_differs = true;
            read(p);
        } else if (t.character == '?')
            diagnose_ignored_trigraph(p);
        p += t.extent;
        if (t.character == quote)
            break;
        if (t.character == '\\') {
            TranslationCharacter e = peek(p);
            if (e.extent && e.character != '\n' && e.character != '\r') {
                if (e.extent != 1) {
                    token.spelling_differs = true;
                    read(p);
                }
                p += e.extent;
            }
        }
    }
    /* [lex.ccon]/7 and [lex.string] leave '' undefined; clang accepts it */
    if (quote == '\'' && p - at == 2)
        diagnostics.issue(DiagnosticId::ExtEmptyCharacter, at);
    return p;
}

/*
 * [lex.string]:
 *
 *     raw-string:
 *         '"' d-char-sequence_opt '(' r-char-sequence_opt ')' d-char-sequence_opt '"'
 *
 *     d-char:
 *         any member of the basic source character set except:
 *             space, the left parenthesis '(', the right parenthesis ')', the backslash '\', and the control characters
 *             representing horizontal tab, vertical tab, form feed, and newline.
 *
 * [lex.pptoken]/3.1: "Between the initial and final double quote characters
 * of the raw string, any transformations performed in phases 1 and 2
 * (universal-character-names and line splicing) are reverted": everything
 * after the opening quote is read as physical characters.  [lex.string]/1:
 * "A d-char-sequence shall consist of at most 16 characters."
 *
 * `quote` is the opening double quote.  Returns the end; *ok is false if
 * the delimiter is invalid, after a diagnostic.
 */
uint32_t Lexer::scan_raw_string(uint32_t quote, PreprocessingToken &token,
                                bool *ok)
{
    const unsigned char *p = file.physical_characters;
    uint32_t delimiter = quote + 1, length = 0;
    token.raw = true;
    diagnostics.issue(DiagnosticId::WarnCxx98CompatRawStringLiteral,
                      token.location);

    /* "d-char: any member of the basic source character set except: space,
       the left parenthesis (, the right parenthesis ), the backslash \, and
       the control characters representing horizontal tab, vertical tab, form
       feed, and newline."  C++26 adds $ @ ` (P2558R2), which clang takes in
       every edition with a warning before C++26. */
    for (;;) {
        unsigned char c = p[delimiter + length];
        bool d_char = c > ' ' && c < 0x7f && c != '(' && c != ')' && c != '\\';
        if (!d_char || length == 16)
            break;
        if (c == '$' || c == '@' || c == '`') {
            char text = static_cast<char>(c);
            DiagnosticId id =
                DiagnosticId::ExtCxx26RawStringLiteralCharacterSet;
            if (behavior.has(LanguageFeature::RawStringDelimiterDollarAtGrave))
                id = DiagnosticId::WarnCxx26CompatRawStringLiteralCharacterSet;
            diagnostics.issue(id, delimiter + length).text(&text, 1);
        }
        length++;
    }
    uint32_t prefix_end = delimiter + length;
    if (p[prefix_end] != '(' || prefix_end >= file.size) {
        /* [lex.string]/1: "A d-char-sequence shall consist of at most 16
           characters." */
        if (length == 16)
            diagnostics.issue(DiagnosticId::ErrRawDelimTooLong, prefix_end);
        else if (p[prefix_end] == '\n')
            diagnostics.issue(DiagnosticId::ErrInvalidNewlineRawDelim,
                              prefix_end);
        else {
            char text = static_cast<char>(p[prefix_end]);
            diagnostics.issue(DiagnosticId::ErrInvalidCharRawDelim, prefix_end)
                .text(&text, 1);
        }
        /* clang's recovery: the token runs to the next double quote */
        uint32_t r = delimiter;
        while (r < file.size && p[r] != '"')
            r++;
        *ok = false;
        if (r < file.size)
            return r + 1;
        return r;
    }
    /* "r-char: any member of the source character set, except a right
       parenthesis ) followed by the initial d-char-sequence (which may be
       empty) followed by a double quote ".": the first ) delimiter " ends
       the raw string */
    for (uint32_t r = prefix_end + 1; r < file.size; r++)
        if (p[r] == ')' && !memcmp(p + r + 1, p + delimiter, length) &&
            p[r + 1 + length] == '"') {
            *ok = true;
            return r + 2 + length;
        }
    /* [lex.phases]/1.3: "A source file shall not end in a partial
       preprocessing token" */
    diagnostics.issue(DiagnosticId::ErrUnterminatedRawString, token.location)
        .text(chars_of(p + delimiter), length);
    *ok = false;
    return file.size;
}

void Lexer::append_code_unit(uint32_t unit)
{
    code_units.append(unit);
}

/*
 * A code point in the execution character set of an encoding-prefix
 * ([lex.string]/5-10): "each successive element of the object representation
 * has the value of the corresponding code unit of the UTF-8 encoding" (also
 * for an ordinary string literal here), UTF-16 for u (with "surrogate pairs",
 * [lex.string]/8 Note 3), UTF-32 for U and a 32-bit wchar_t.
 */
void Lexer::append_encoded(uint32_t code_point, EncodingPrefix prefix)
{
    switch (prefix) {
    case EncodingPrefix::None:
    case EncodingPrefix::U8:
        if (code_point < 0x80)
            append_code_unit(code_point);
        else if (code_point < 0x800) {
            append_code_unit(0xC0 | code_point >> 6);
            append_code_unit(0x80 | (code_point & 0x3F));
        } else if (code_point < 0x10000) {
            append_code_unit(0xE0 | code_point >> 12);
            append_code_unit(0x80 | (code_point >> 6 & 0x3F));
            append_code_unit(0x80 | (code_point & 0x3F));
        } else {
            append_code_unit(0xF0 | code_point >> 18);
            append_code_unit(0x80 | (code_point >> 12 & 0x3F));
            append_code_unit(0x80 | (code_point >> 6 & 0x3F));
            append_code_unit(0x80 | (code_point & 0x3F));
        }
        break;
    case EncodingPrefix::L:
        if (behavior.wchar_t_width >= 32) {
            append_code_unit(code_point);
            break;
        }
        [[fallthrough]];
    case EncodingPrefix::Utf16:
        if (code_point < 0x10000)
            append_code_unit(code_point);
        else {
            append_code_unit(0xD800 + ((code_point - 0x10000) >> 10));
            append_code_unit(0xDC00 + ((code_point - 0x10000) & 0x3FF));
        }
        break;
    case EncodingPrefix::U:
        append_code_unit(code_point);
        break;
    }
}

/*
 * Phase 5 for one piece of a string literal ([lex.phases]/1.5): its s-chars,
 * or the r-chars of a raw string literal, appended as code units of the
 * encoding of `prefix`, which is the concatenation's ([lex.string]/11), not
 * necessarily the piece's own.  `length` ends at the closing quote's end (a
 * ud-suffix excluded).  Returns false after an error.
 */
bool Lexer::append_string_literal_piece(const char *spelling, size_t length,
                                        const PreprocessingToken &piece,
                                        EncodingPrefix prefix)
{
    SourceLocation at = piece.location;
    bool error = false;
    bool is_encoding_reported = false; /* once for a piece, as clang */
    size_t i = 0;
    while (i < length && spelling[i] != '"')
        i++;
    size_t end = length - 1; /* the closing quote */

    if (piece.raw) {
        /* [lex.string]: raw-string: '"' d-char-sequence_opt '('
           r-char-sequence_opt ')' d-char-sequence_opt '"'.  [lex.string]/3
           Note 2: "A source-file new-line in a raw string literal results in
           a new-line in the resulting execution string literal." */
        size_t open = i + 1;
        while (open < length && spelling[open] != '(')
            open++;
        size_t delimiter = open - (i + 1);
        size_t close = end - delimiter - 1; /* the ')' */
        for (size_t r = open + 1; r < close;) {
            uint32_t code_point = 0;
            uint32_t n = common::utf8_decode(bytes_of(spelling + r),
                                             static_cast<uint32_t>(close - r),
                                             &code_point);
            if (!n) {
                if (!is_encoding_reported)
                    diagnostics.issue(prefix == EncodingPrefix::None
                                          ? DiagnosticId::WarnBadStringEncoding
                                          : DiagnosticId::ErrBadStringEncoding,
                                      at);
                is_encoding_reported = true;
                error |= prefix != EncodingPrefix::None;
                append_code_unit(static_cast<unsigned char>(spelling[r++]));
                continue;
            }
            append_encoded(code_point, prefix);
            r += n;
        }
    } else {
        i++;
        while (i < end) {
            /* OPTIMIZATION: a character of ASCII is one code unit, its own
               value, in every encoding */
            auto plain = static_cast<unsigned char>(spelling[i]);
            if (plain < 0x80 && plain != '\\') {
                append_code_unit(plain);
                i++;
                continue;
            }
            CChar c = evaluate_c_char(spelling, end, &i, at, prefix);
            error |= c.error;
            if (c.invalid_encoding) {
                if (!is_encoding_reported)
                    diagnostics.issue(prefix == EncodingPrefix::None
                                          ? DiagnosticId::WarnBadStringEncoding
                                          : DiagnosticId::ErrBadStringEncoding,
                                      at);
                is_encoding_reported = true;
                error |= prefix != EncodingPrefix::None;
                append_code_unit(c.value);
            } else if (c.is_code_point)
                append_encoded(c.value, prefix);
            else
                /* [lex.ccon]/6: "An escape sequence specifies a single
                   character", one code unit */
                append_code_unit(c.value);
        }
    }
    return !error;
}

/* [lex.string]/5-10: the element type of a string literal of an encoding */
static FundamentalType element_type(const ImplementationDefinedBehavior &b,
                                    EncodingPrefix prefix)
{
    switch (prefix) {
    case EncodingPrefix::U8:
        /* [lex.string]/6: "array of n const char8_t"; char before C++20
           ([diff.cpp17.lex]/5) */
        if (b.char8_t_keyword)
            return FundamentalType::Char8T;
        return FundamentalType::Char;
    case EncodingPrefix::Utf16:
        return FundamentalType::Char16T;
    case EncodingPrefix::U:
        return FundamentalType::Char32T;
    case EncodingPrefix::L:
        return FundamentalType::WcharT;
    default:
        return FundamentalType::Char;
    }
}

/*
 * Phases 5 and 6 for adjacent string literals ([lex.phases]/1.5-1.6): one
 * string-literal token.
 *
 * [lex.string]/11: "In translation phase 6, adjacent string-literals are
 * concatenated.  If both string-literals have the same encoding-prefix, the
 * resulting concatenated string-literal has that encoding-prefix.  If one
 * string-literal has no encoding-prefix, it is treated as a string-literal of
 * the same encoding-prefix as the other operand.  If a UTF-8 string literal
 * token is adjacent to a wide string literal token, the program is
 * ill-formed.  Any other concatenations are conditionally-supported with
 * implementation-defined behavior."  This implementation does not support the
 * others.  "Characters in concatenated strings are kept distinct": each piece
 * is converted on its own, after its encoding is known.
 *
 * [lex.ext]/8: "During concatenation, ud-suffixes are removed and ignored
 * ... all the participating user-defined-string-literals shall have the same
 * ud-suffix and that suffix is applied to the result of the concatenation."
 */
Token Lexer::convert_string_literals(const PreprocessingToken *pieces,
                                     size_t count)
{
    return concatenate({.pieces = pieces, .c_first = {}}, count);
}

Token Lexer::concatenate(const SpellingSource &source, size_t count)
{
    const PreprocessingToken *pieces = source.pieces;
    Token out;
    out.kind = TokenKind::Literal;
    out.literal = LiteralKind::StringLiteral;
    out.take(pieces[0]);

    EncodingPrefix prefix = EncodingPrefix::None;
    bool error = false;
    for (const auto &entry : common::vspan(pieces, count)) {
        EncodingPrefix p = entry.prefix;
        if (p == EncodingPrefix::None || p == prefix)
            continue;
        if (prefix == EncodingPrefix::None)
            prefix = p;
        else if (!error) {
            diagnostics.issue(DiagnosticId::ErrUnsupportedStringConcat,
                              entry.location);
            error = true;
        }
    }
    out.prefix = prefix;
    out.set_type(element_type(behavior, prefix));

    OwnedBuffer spelling_buffer, suffix;
    size_t suffix_piece = count;
    auto offset = code_units.size();
    for (size_t k = 0; k < count; k++) {
        const PreprocessingToken &piece = pieces[k];
        spelling_buffer.clear();
        spelled(source, k, spelling_buffer.get());
        size_t length = spelling_buffer.size();
        if (piece.kind == PreprocessingTokenKind::UserDefinedStringLiteral) {
            /* the ud-suffix follows the closing quote */
            size_t close = length;
            while (close > 0 && spelling_buffer.data()[close - 1] != '"')
                close--;
            const char *s = spelling_buffer.data() + close;
            size_t n = length - close;
            if (suffix_piece == count) {
                common::buffer_append(suffix.get(), s, n);
                suffix_piece = k;
            } else if (suffix.size() != n || memcmp(suffix.data(), s, n)) {
                diagnostics
                    .issue(DiagnosticId::ErrStringConcatMixedSuffix,
                           piece.location)
                    .text(suffix.data(), suffix.size())
                    .text(s, n);
                error = true;
            }
            length = close;
        }
        /* every piece is converted, so that each one's errors are reported */
        if (!append_string_literal_piece(spelling_buffer.data(), length, piece,
                                         prefix))
            error = true;
    }
    if (suffix_piece != count) {
        out.literal = LiteralKind::UserDefinedLiteral;
        out.preprocessing_kind =
            PreprocessingTokenKind::UserDefinedStringLiteral;
    }
    LiteralValue &v = add_value(out);
    v.string_offset = offset;
    v.string_length = (code_units.size() - offset);
    v.ud_suffix_offset = pieces[0].ud_suffix_offset;
    out.value_known = !error;
    return out;
}

} // namespace cplusplus

} // extern "C++"
