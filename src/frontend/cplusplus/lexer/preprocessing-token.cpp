/*
 * preprocessing-token.cpp: [lex.pptoken] Preprocessing tokens: translation
 * phase 3.
 *
 *     preprocessing-token:
 *         header-name
 *         import-keyword
 *         module-keyword
 *         export-keyword
 *         identifier
 *         pp-number
 *         character-literal
 *         user-defined-character-literal
 *         string-literal
 *         user-defined-string-literal
 *         preprocessing-op-or-punc
 *         each non-white-space character that cannot be one of the above
 *
 * [lex.phases]/1.3: "The source file is decomposed into preprocessing tokens
 * and sequences of white-space characters (including comments)."  The
 * import-keyword, module-keyword and export-keyword are made by phase 4
 * ([lex.pptoken]/4), never here.
 */
#include <array>
#include <stdio.h>

#include "../cplusplus-internal.h"
#include "simd-search.h"

namespace cplusplus
{

Lexer::Lexer(const SourceFile &f, const ImplementationDefinedBehavior &b,
             DiagnosticConsumer &d, LexerOptions o)
    : file(f), behavior(b), diagnostics(d), options(o)
{
    true_keyword = keyword_of_spelling("true");
    false_keyword = keyword_of_spelling("false");
    nullptr_keyword = keyword_of_spelling("nullptr");
    null_keyword = keyword_of_spelling("__null");
    microsoft_nullptr_keyword = keyword_of_spelling("__nullptr");
}

PreprocessingToken Lexer::next()
{
    return lex(false);
}
PreprocessingToken Lexer::next_allowing_header_name()
{
    return lex(true);
}

namespace
{

/* [lex.ccon]/1, [lex.string]: encoding-prefix: one of 'u8' 'u' 'U' 'L' */
struct LiteralStart {
    EncodingPrefix prefix;
    bool raw;
    unsigned char quote; /* ' or " */
    uint32_t quote_at;   /* position of the quote */
};

} // namespace

/*
 * Whether a character or string literal starts at `at` with an
 * encoding-prefix or R: [lex.pptoken]/3.1, "If the next character begins a
 * sequence of characters that could be the prefix and initial double quote
 * of a raw string literal, such as R", the next preprocessing token shall be
 * a raw string literal."  The prefixes are C++11's (N2442), except L; u8
 * character literals are C++17's (N4267).
 */
static bool find_literal_start(const Lexer &l, uint32_t at, LiteralStart *start)
{
    std::array<char, 4> letters;
    std::array<uint32_t, 4> positions;
    uint32_t p = at;
    for (size_t i = 0; i < 4; i++) {
        Lexer::TranslationCharacter t = l.peek(p);
        letters[i] = 0;
        positions[i] = p;
        if (t.extent) {
            letters[i] = static_cast<char>(t.character);
            /* where the character itself is: after any splices before it
               (a quote is never a trigraph) */
            positions[i] = p + t.extent - 1;
        }
        p += t.extent;
    }
    bool unicode_and_raw =
        l.behavior.has(LanguageFeature::UnicodeAndRawStringLiterals);
    int i = 0;
    EncodingPrefix prefix = EncodingPrefix::None;
    if (letters[0] == 'u' && letters[1] == '8' && unicode_and_raw)
        prefix = EncodingPrefix::U8, i = 2;
    else if (letters[0] == 'u' && unicode_and_raw)
        prefix = EncodingPrefix::Utf16, i = 1;
    else if (letters[0] == 'U' && unicode_and_raw)
        prefix = EncodingPrefix::U, i = 1;
    else if (letters[0] == 'L')
        prefix = EncodingPrefix::L, i = 1;
    bool raw = false;
    if (letters[static_cast<size_t>(i)] == 'R' &&
        letters[static_cast<size_t>(i + 1)] == '"' && unicode_and_raw)
        raw = true, i++;
    if (letters[static_cast<size_t>(i)] != '"' &&
        letters[static_cast<size_t>(i)] != '\'')
        return false;
    if (i == 0)
        return false;
    if (letters[static_cast<size_t>(i)] == '\'' &&
        prefix == EncodingPrefix::U8 &&
        !l.behavior.has(LanguageFeature::Utf8CharacterLiterals))
        return false;
    *start = {.prefix = prefix,
              .raw = raw,
              .quote =
                  static_cast<unsigned char>(letters[static_cast<size_t>(i)]),
              .quote_at = positions[static_cast<size_t>(i)]};
    return true;
}

/* a character-literal (') or a string-literal (") by its quote */
static PreprocessingTokenKind quoted_literal_kind(unsigned char quote)
{
    if (quote == '"')
        return PreprocessingTokenKind::StringLiteral;
    return PreprocessingTokenKind::CharacterLiteral;
}

/* the new-line (or the file's end) that ends the line at `at`, or UINT32_MAX
   when something on the line may carry it on: a splice, a block comment, a
   raw string literal, a trigraph */
static uint32_t plain_line_end(const SourceFile &file, uint32_t at)
{
    const unsigned char *p = file.physical_characters;
    for (;;) {
        at = lex_search(LexStop::PlainLine, p, at);
        if (at >= file.size)
            return file.size;
        unsigned char c = p[at];
        if (c == '\n' || c == '\r')
            return at;
        if (c == '\\' || (c == '/' && p[at + 1] == '*') ||
            (c == '"' && at > 0 && p[at - 1] == 'R') ||
            (c == '?' && p[at + 1] == '?'))
            return UINT32_MAX;
        at++;
    }
}

bool Lexer::skip_rest_of_plain_line()
{
    if (options.retain_white_space || options.retain_comments)
        return false;
    uint32_t end = plain_line_end(file, position);
    if (end == UINT32_MAX)
        return false;
    position = end;
    previous_end = UINT32_MAX;
    previous_identifier = false;
    return true;
}

void Lexer::skip_plain_lines()
{
    if (options.retain_white_space || options.retain_comments)
        return;
    const unsigned char *p = file.physical_characters;
    for (;;) {
        /* the next line that has something on it */
        uint32_t at = position;
        bool new_line = false;
        while (p[at] == '\n' || p[at] == '\r' || p[at] == ' ' ||
               p[at] == '\t') {
            new_line |= p[at] == '\n' || p[at] == '\r';
            at++;
        }
        /* a '#' or '%:' may start a directive; a '/' a comment before one */
        if (!new_line || at >= file.size || p[at] == '#' || p[at] == '%' ||
            (p[at] == '/' && p[at + 1] != '/'))
            return;
        uint32_t end = plain_line_end(file, at);
        if (end == UINT32_MAX)
            return;
        position = end;
        previous_end = UINT32_MAX;
        previous_identifier = false;
    }
}

/*
 * [lex.pptoken]/3: "If the input stream has been parsed into preprocessing
 * tokens up to a given character: ..."  The three cases are in the order the
 * paragraph gives them; the third, "the longest sequence of characters that
 * could constitute a preprocessing token", tries the categories in the order
 * in which a first character decides between them.
 */
void Lexer::restart(uint32_t at)
{
    position = at;
    at_start_of_line = true;
    after_white_space = false;
    previous_end = UINT32_MAX;
    previous_identifier = false;
}

PreprocessingToken Lexer::lex(bool header_name_permitted)
{
    PreprocessingToken token;
    const unsigned char *p = file.physical_characters;
    /* [lex.phases]/1.1 maps the physical characters in an
       implementation-defined manner: [impl.clang] a UTF-8 byte order mark
       (EF BB BF) at the start of a file is no character */
    if (position == 0 && file.size >= 3 && p[0] == 0xEF && p[1] == 0xBB &&
        p[2] == 0xBF)
        position = 3;

    for (;;) {
        /* OPTIMIZATION: the white space phases 1 and 2 leave as written */
        while (!options.retain_white_space) {
            unsigned char w = p[position];
            if (w == ' ' || w == '\t') {
                after_white_space = true;
            } else if (w == '\n' || w == '\r') {
                at_start_of_line = true;
                after_white_space = false;
            } else {
                break;
            }
            position++;
        }
        uint32_t start = position;
        TranslationCharacter t = peek(start);
        token = PreprocessingToken();
        token.location = start;
        token.at_start_of_line = at_start_of_line;
        token.after_white_space = after_white_space;

        if (!t.extent || start >= file.size) {
            token.kind = PreprocessingTokenKind::EndOfFile;
            token.location = file.size;
            return token;
        }

        /* white space ([lex.pptoken]/2): new-lines are kept track of, since a
           directive is a line ([cpp.pre]/1) */
        if (is_white_space_character(t.character)) {
            /* as clang: a new-line starts a line, and only white space after
               the last new-line counts as leading white space */
            uint32_t end = start;
            bool new_line = false, space = after_white_space;
            for (;;) {
                TranslationCharacter w = peek(end);
                if (!w.extent || !is_white_space_character(w.character))
                    break;
                if (w.character == '\n' || w.character == '\r')
                    new_line = true, space = false;
                else
                    space = true;
                end += w.extent;
            }
            position = end;
            if (options.retain_white_space) {
                token.kind = PreprocessingTokenKind::WhiteSpace;
                token.extent = end - start;
                at_start_of_line = new_line;
                after_white_space = false;
                return token;
            }
            at_start_of_line |= new_line;
            after_white_space = space;
            continue;
        }

        /* [lex.comment]: "Each comment is replaced by one space character"
           ([lex.phases]/1.3) */
        if (t.character == '/') {
            unsigned char second = peek(start + t.extent).character;
            if (second == '/' || second == '*') {
                position = scan_comment(start);
                after_white_space = true;
                /* a splice or trigraph inside: the spelling is the comment
                   after phases 1 and 2 */
                for (uint32_t q = start; q < position;) {
                    TranslationCharacter c = peek(q);
                    if (!c.extent)
                        break;
                    token.spelling_differs |= c.extent != 1;
                    q += c.extent;
                }
                if (options.retain_comments) {
                    token.kind = PreprocessingTokenKind::Comment;
                    token.extent = position - start;
                    at_start_of_line = false;
                    return token;
                }
                continue;
            }
        }
        if (t.character >= 0x80) {
            uint32_t code_point = 0,
                     n = decode_utf8(p + start + t.extent - 1,
                                     file.size - start, &code_point);
            /* [ext:clang_unicode_white_space] */
            if (n && is_unicode_white_space(code_point) &&
                !options.preprocessed_input &&
                behavior.has(Extension::ClangUnicodeWhiteSpace)) {
                diagnostics.issue(DiagnosticId::ExtUnicodeWhitespace, start);
                position = start + t.extent - 1 + n;
                after_white_space = true;
                if (options.retain_white_space) {
                    /* a token of its own, as the character is no white space
                       of [lex.charset]/1 */
                    token.kind = PreprocessingTokenKind::WhiteSpace;
                    token.extent = position - start;
                    at_start_of_line = false;
                    after_white_space = false;
                    return token;
                }
                continue;
            }
        }
        break;
    }

    uint32_t start = position, end = 0;
    TranslationCharacter t = peek(start);
    unsigned char c = t.character;
    bool differs = t.extent != 1;
    LiteralStart literal;
    uint32_t code_point = c;
    uint32_t ucn = 0;

    if (c == '\\')
        ucn = scan_universal_character_name(start, &code_point, false);
    else if (c >= 0x80 && !decode_utf8(p + start + t.extent - 1,
                                       file.size - start, &code_point))
        code_point = 0xFFFD + 1; /* not UTF-8: no identifier */

    if (header_name_permitted && (c == '<' || c == '"')) {
        /* [lex.pptoken]/3.3: a header-name "is only formed after the include
           or import preprocessing token in an #include or import directive,
           or within a has-include-expression" */
        bool ok = false;
        end = scan_header_name(start, &ok);
        if (ok)
            token.kind = PreprocessingTokenKind::HeaderName;
        else
            end = 0;
    }
    if (end) {
    } else if ((c == 'u' || c == 'U' || c == 'L' || c == 'R') &&
               find_literal_start(*this, start, &literal)) {
        /* [lex.pptoken]/3.1, and the prefixed character and string literals */
        token.prefix = literal.prefix;
        for (uint32_t q = start; q < literal.quote_at;) {
            TranslationCharacter r = read(q);
            differs |= r.extent != 1;
            q += r.extent;
        }
        token.spelling_differs = differs;
        if (literal.raw) {
            bool ok = false;
            end = scan_raw_string(literal.quote_at, token, &ok);
            if (ok)
                token.kind = PreprocessingTokenKind::StringLiteral;
            else {
                token.kind = PreprocessingTokenKind::OtherCharacter;
                token.raw = false;
            }
        } else {
            token.kind = quoted_literal_kind(literal.quote);
            end = scan_character_or_string_literal(literal.quote_at, token);
        }
    } else if (c == '\'' || c == '"') {
        token.kind = quoted_literal_kind(c);
        end = scan_character_or_string_literal(start, token);
    } else if (is_nondigit(c) /* OPTIMIZATION: the basic ones */ ||
               (is_identifier_start(code_point) &&
                (c != '\\' || (ucn && code_point >= 0xA0)))) {
        token.kind = PreprocessingTokenKind::Identifier;
        end = scan_identifier(start, &differs);
        token.spelling_differs = differs;
    } else if (is_digit(c) ||
               (c == '.' && is_digit(peek(start + t.extent).character))) {
        token.kind = PreprocessingTokenKind::PpNumber;
        end = scan_pp_number(start, &differs);
        token.spelling_differs = differs;
    } else if (PreprocessingOpOrPunc op{};
               (end = scan_preprocessing_op_or_punc(start, &op,
                                                    &token.spelling_differs))) {
        token.kind = PreprocessingTokenKind::PreprocessingOpOrPunc;
        if (c == '?')
            diagnose_ignored_trigraph(start);
        token.op_or_punc = op;
    } else {
        /* "each non-white-space character that cannot be one of the above":
           an extended character is one character, the bytes of its UTF-8 */
        token.kind = PreprocessingTokenKind::OtherCharacter;
        uint32_t n = 0;
        if (c >= 0x80)
            n = decode_utf8(p + start + t.extent - 1, file.size - start,
                            &code_point);
        end = start + t.extent;
        if (n)
            end += n - 1;
        if (c == '\\' && !ucn)
            scan_universal_character_name(start, &code_point, true);
        else if (c == '\\') {
            /* [lex.charset]/2: "If a universal-character-name outside the
               c-char-sequence, s-char-sequence, or r-char-sequence of a
               character-literal or string-literal ... corresponds to a
               control character or to a character in the basic source
               character set, the program is ill-formed." */
            end = start + ucn;
            scan_universal_character_name(start, &code_point, true);
            if (code_point >= 0x20 && code_point < 0x7F) {
                char basic = static_cast<char>(code_point);
                diagnostics.issue(DiagnosticId::ErrUcnEscapeBasicScs, start)
                    .text(&basic, 1);
            } else if (code_point < 0xA0)
                diagnostics.issue(DiagnosticId::ErrUcnControlCharacter, start);
        }
        /* clang does not diagnose it in phase 4's output */
        if (n && !options.preprocessed_input) {
            /* [lex.pptoken]/1: a character that is none of the forms makes
               the program ill-formed once it reaches phase 7; clang says
               why when it is next to an identifier or could only continue
               one */
            std::array<char, 12> hex;
            size_t length = format_code_point(code_point, hex.data());
            if (is_identifier_continue(code_point))
                diagnostics
                        .issue(DiagnosticId::ErrCharacterNotAllowedIdentifier,
                               start)
                        .text(hex.data(), length)
                    << 1;
            else if (previous_identifier && previous_end == start)
                diagnostics
                        .issue(DiagnosticId::ErrCharacterNotAllowedIdentifier,
                               start)
                        .text(hex.data(), length)
                    << 0;
            else
                diagnostics.issue(DiagnosticId::ErrCharacterNotAllowed, start)
                    .text(hex.data(), length);
        }
    }

    /* [lex.ext]: a user-defined-character-literal or -string-literal is the
       literal followed by a ud-suffix */
    if (token.kind == PreprocessingTokenKind::CharacterLiteral ||
        token.kind == PreprocessingTokenKind::StringLiteral) {
        uint32_t suffix_end = scan_ud_suffix(end, token);
        if (suffix_end != end) {
            token.ud_suffix_offset = end - start;
            if (token.kind == PreprocessingTokenKind::CharacterLiteral)
                token.kind =
                    PreprocessingTokenKind::UserDefinedCharacterLiteral;
            else
                token.kind = PreprocessingTokenKind::UserDefinedStringLiteral;
            end = suffix_end;
        }
    }

    token.location = start;
    token.extent = end - start;
    position = end;
    previous_end = end;
    previous_identifier = token.kind == PreprocessingTokenKind::Identifier;
    at_start_of_line = false;
    after_white_space = false;
    return token;
}

const char *clang_token_name(const Lexer &l, const PreprocessingToken &token)
{
    static constexpr auto character_literals =
        enum_table<EncodingPrefix, const char *>(
            {"char_constant", "utf8_char_constant", "utf16_char_constant",
             "utf32_char_constant", "wide_char_constant"});
    static constexpr auto string_literals =
        enum_table<EncodingPrefix, const char *>(
            {"string_literal", "utf8_string_literal", "utf16_string_literal",
             "utf32_string_literal", "wide_string_literal"});
    (void)l;
    switch (token.kind) {
    case PreprocessingTokenKind::HeaderName:
        return "header_name";
    case PreprocessingTokenKind::Identifier:
        return "raw_identifier";
    case PreprocessingTokenKind::PpNumber:
        return "numeric_constant";
    case PreprocessingTokenKind::CharacterLiteral:
    case PreprocessingTokenKind::UserDefinedCharacterLiteral:
        return character_literals[token.prefix];
    case PreprocessingTokenKind::StringLiteral:
    case PreprocessingTokenKind::UserDefinedStringLiteral:
        return string_literals[token.prefix];
    case PreprocessingTokenKind::PreprocessingOpOrPunc:
        return preprocessing_op_or_punc_clang_name(token.op_or_punc);
    case PreprocessingTokenKind::Comment:
        return "comment";
    case PreprocessingTokenKind::EndOfFile:
        return "eof";
    default:
        return "unknown";
    }
}

} // namespace cplusplus
