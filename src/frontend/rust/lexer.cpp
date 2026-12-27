/*
 * lexer.cpp: a Rust source text as tokens (reference.tokens).
 *
 * Errors are reported where they are found and the lexer goes on: the parser
 * always gets a token array that ends in TokenKind::End.
 */
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <array>
#include <string_view>

#include "unit.h"

namespace rust
{

/* by TokenKind; the kinds with several spellings by what they are called */
static constexpr auto spellings = std::to_array<const char *>({
    "end of file",
    "an identifier",
    "a lifetime",
    "an integer",
    "a number",
    "a string",
    "a byte string",
    "a C string",
    "a character",
    "a byte",
    "a macro's fragment",
    "the end of a macro's fragment",
    "$crate",
    "(",
    ")",
    "{",
    "}",
    "[",
    "]",
    ",",
    ";",
    ":",
    "::",
    ".",
    "..",
    "...",
    "..=",
    "->",
    "=>",
    "#",
    "$",
    "?",
    "@",
    "~",
    "!",
    "=",
    "==",
    "!=",
    "<",
    "<=",
    ">",
    ">=",
    "+",
    "-",
    "*",
    "/",
    "%",
    "^",
    "&",
    "|",
    "&&",
    "||",
    "<<",
    ">>",
    "+=",
    "-=",
    "*=",
    "/=",
    "%=",
    "^=",
    "&=",
    "|=",
    "<<=",
    ">>=",
    "as",
    "break",
    "const",
    "continue",
    "crate",
    "else",
    "enum",
    "extern",
    "false",
    "fn",
    "for",
    "if",
    "impl",
    "in",
    "let",
    "loop",
    "match",
    "mod",
    "move",
    "mut",
    "pub",
    "ref",
    "return",
    "self",
    "Self",
    "static",
    "struct",
    "super",
    "trait",
    "true",
    "type",
    "unsafe",
    "use",
    "where",
    "while",
    "async",
    "await",
    "dyn",
});
static_assert(spellings.size() == static_cast<size_t>(TokenKind::Count));

static constexpr uint32_t keyword_count =
    static_cast<uint32_t>(TokenKind::Count) -
    static_cast<uint32_t>(TokenKind::As);

bool is_keyword(Name name)
{
    return name.id && name.id <= keyword_count;
}

/* the punctuation that begins with one character, the longest first */
struct Marks {
    struct Mark {
        char second = 0, third = 0;
        uint8_t length = 0;
        TokenKind kind = TokenKind::Count;
    };
    static constexpr size_t most = 4;
    std::array<Mark, most> marks{};
    uint8_t count = 0;
};
static constexpr size_t mark_characters = 128;

static consteval std::array<Marks, mark_characters> marks_by_character()
{
    std::array<Marks, mark_characters> made{};
    for (auto k = static_cast<size_t>(TokenKind::LeftParenthesis);
         k < static_cast<size_t>(TokenKind::As); k++) {
        const std::string_view text = spellings[k];
        Marks &of = made[static_cast<size_t>(text[0])];
        size_t at = of.count++;
        for (; at && of.marks[at - 1].length < text.size(); at--)
            of.marks[at] = of.marks[at - 1];
        of.marks[at] = {.length = static_cast<uint8_t>(text.size()),
                        .kind = static_cast<TokenKind>(k)};
        if (text.size() > 1)
            of.marks[at].second = text[1];
        if (text.size() > 2)
            of.marks[at].third = text[2];
    }
    return made;
}
static constexpr auto marks = marks_by_character();

const char *token_spelling(TokenKind kind)
{
    return spellings[static_cast<size_t>(kind)];
}

static bool is_name_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           (c & 0x80);
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool is_name_part(char c)
{
    return is_name_start(c) || is_digit(c);
}

/* c's value as a digit, 16 if it is none */
static uint32_t digit_value(char c)
{
    if (is_digit(c))
        return static_cast<uint32_t>(c - '0');
    if (c >= 'a' && c <= 'f')
        return static_cast<uint32_t>(c - 'a') + 10;
    if (c >= 'A' && c <= 'F')
        return static_cast<uint32_t>(c - 'A') + 10;
    return 16;
}

class Lexer
{
  public:
    Lexer(Unit &in, const SourceText &source, OwnedArray<Token> &tokens,
          const Tokenizing &options)
        : unit(in), text(source.text), length(source.length), base(source.base),
          out(tokens), how(options)
    {
    }
    void run();

  private:
    Location here() const
    {
        return {.at = base + at};
    }
    /* (the text ends in a NUL) */
    char next(uint32_t ahead = 1) const
    {
        if (at + ahead >= length)
            return 0;
        return text[at + ahead];
    }
    /* reference.tokens.reserved-prefix: a name right before a quote or # is
       part of one token */
    bool has_prefixes() const
    {
        return how.edition >= 2021;
    }
    void check_documented(TokenKind behind);
    void skip_blanks();
    bool at_shebang();
    void skip_frontmatter();
    bool at_name_part() const;
    bool is_documentation() const;
    void documentation();
    void follow_macro(const Token &t);
    void skip_block_comment();
    void token(Token &made);
    void word(Token &made);
    void number(Token &made);
    void quote(Token &made);
    void string(Token &made, TokenKind kind);
    void end_c_string(Location start);
    void raw_string(Token &made, TokenKind kind);
    uint32_t escape(bool bytes);
    uint32_t character();
    bool check_delimiters();
    void punctuation(Token &made);
    uint32_t wide_space(uint32_t from) const;

    Unit &unit;
    const char *text;
    uint32_t length, base;
    uint32_t at = 0;
    /* the last documentation comment that no macro is given, if nothing is
       behind it yet */
    Location documented;
    uint32_t in_macro = 0; /* the delimiters open since a macro's first */
    OwnedArray<Token> &out;
    const Tokenizing &how;
    OwnedArray<uint8_t> bytes;
};

/* reference.comments: a block comment nests */
void Lexer::skip_block_comment()
{
    Location start = here();
    uint32_t depth = 0;
    while (at < length) {
        if (text[at] == '/' && next() == '*') {
            depth++;
            at += 2;
        } else if (text[at] == '*' && next() == '/') {
            depth--;
            at += 2;
            if (!depth)
                return;
        } else {
            at++;
        }
    }
    unit.error(start, "E0758", "unterminated block comment");
}

/* how many bytes at `from` are a blank outside ASCII, or a file's byte order
   mark (reference.whitespace); 0: it is none */
uint32_t Lexer::wide_space(uint32_t from) const
{
    if (static_cast<uint8_t>(text[from]) < 0x80)
        return 0;
    for (const std::string_view space :
         {"\xC2\x85", "\xE2\x80\x8E", "\xE2\x80\x8F", "\xE2\x80\xA8",
          "\xE2\x80\xA9"})
        if (std::string_view(text + from, length - from).starts_with(space))
            return static_cast<uint32_t>(space.size());
    if (!from && std::string_view(text, length).starts_with("\xEF\xBB\xBF"))
        return 3;
    return 0;
}

/* at a comment's /: reference.comments.doc */
bool Lexer::is_documentation() const
{
    const char kind = next(2);
    if (next() == '/')
        return kind == '!' || (kind == '/' && next(3) != '/');
    return next() == '*' &&
           (kind == '!' || (kind == '*' && next(3) != '*' && next(3) != '/'));
}

/* ... which a macro is given as the attribute #[doc = "..."] */
void Lexer::documentation()
{
    constexpr uint32_t mark = 3;
    Token made;
    made.at = here();
    made.is_comment = true;
    const bool is_inner = next(2) == '!';
    const uint32_t start = at + mark;
    uint32_t end = length;
    if (next() == '*') {
        skip_block_comment();
        end = at - 2;
    } else {
        if (const void *line = memchr(text + at, '\n', length - at))
            end = static_cast<uint32_t>(static_cast<const char *>(line) - text);
        at = end;
    }
    made.length = at - (made.at.at - base);
    bytes.clear();
    for (uint32_t i = start; i < end; i++)
        bytes.push_back(static_cast<uint8_t>(text[i]));
    for (const TokenKind kind :
         {TokenKind::Hash, TokenKind::Not, TokenKind::LeftBracket,
          TokenKind::Identifier, TokenKind::Equal, TokenKind::String,
          TokenKind::RightBracket}) {
        if (kind == TokenKind::Not && !is_inner)
            continue;
        made.kind = kind;
        made.name = {};
        made.text = {};
        if (kind == TokenKind::Identifier)
            made.name = unit.intern("doc");
        if (kind == TokenKind::String)
            made.text = unit.pool.list(bytes);
        out.push_back(made);
    }
}

/* whether the delimiter that is next begins what a macro is given, or is one
   inside it */
void Lexer::follow_macro(const Token &t)
{
    switch (t.kind) {
    case TokenKind::LeftParenthesis:
    case TokenKind::LeftBrace:
    case TokenKind::LeftBracket:
        break;
    case TokenKind::RightParenthesis:
    case TokenKind::RightBrace:
    case TokenKind::RightBracket:
        if (in_macro)
            in_macro--;
        return;
    default:
        return;
    }
    const size_t before = out.size();
    /* name!(, macro_rules! name {, macro name { */
    const bool is_call = before > 1 && out[before - 1].kind == TokenKind::Not &&
                         out[before - 2].kind == TokenKind::Identifier;
    bool is_definition = false;
    if (before > 1 && out[before - 1].kind == TokenKind::Identifier) {
        const Token &word = out[before - 2];
        is_definition =
            word.kind == TokenKind::Not || unit.is_named(word.name, "macro");
    }
    if (in_macro || is_call || is_definition)
        in_macro++;
}

bool Lexer::at_name_part() const
{
    return at < length && is_name_part(text[at]) && !wide_space(at);
}

void Lexer::skip_blanks()
{
    while (at < length) {
        char c = text[at];
        if (const uint32_t wide = wide_space(at)) {
            at += wide;
            continue;
        }
        if (c == ' ' || (c >= '\t' && c <= '\r')) {
            at++;
        } else if (c == '/' && (in_macro || how.keeps_documentation) &&
                   is_documentation()) {
            documentation();
        } else if (c == '/' && next(2) != '!' && !documented.at &&
                   is_documentation()) {
            documented = here();
        } else if (c == '/' && next() == '/') {
            const void *end = memchr(text + at, '\n', length - at);
            if (!end) {
                at = length;
                return;
            }
            at = static_cast<uint32_t>(static_cast<const char *>(end) - text);
        } else if (c == '/' && next() == '*') {
            skip_block_comment();
        } else {
            return;
        }
    }
}

void Lexer::word(Token &made)
{
    /* r#name: an identifier though it spells a keyword */
    bool raw = text[at] == 'r' && next() == '#' && is_name_start(next(2));
    if (raw)
        at += 2;
    uint32_t start = at;
    while (at_name_part())
        at++;
    uint32_t n = at - start;
    made.kind = TokenKind::Identifier;
    made.name = unit.intern(text + start, n);
    made.is_raw = raw;
    if (raw)
        return;
    /* (the keywords are the first names: tokenize) */
    uint32_t keyword = made.name.id - 1;
    if (keyword < keyword_count)
        made.kind = static_cast<TokenKind>(
            static_cast<uint32_t>(TokenKind::As) + keyword);
}

void Lexer::number(Token &made)
{
    uint32_t start = at;
    uint32_t radix = 10;
    if (text[at] == '0' && next() == 'x')
        radix = 16;
    else if (text[at] == '0' && next() == 'o')
        radix = 8;
    else if (text[at] == '0' && next() == 'b')
        radix = 2;
    if (radix != 10)
        at += 2;
    made.kind = TokenKind::Integer;
    bool too_large = false;
    bytes.clear();
    for (; at < length; at++) {
        if (text[at] == '_')
            continue;
        uint32_t digit = digit_value(text[at]);
        if (digit >= radix)
            break;
        if (made.value > (~Bits{0} - digit) / radix)
            too_large = true;
        made.value = made.value * radix + digit;
        bytes.push_back(static_cast<uint8_t>(text[at]));
    }
    if (radix != 10 && bytes.empty())
        unit.error({.at = base + start}, "E0768",
                   "no valid digits in this number");
    /* 1.5, 1. (not 1..2, 1.max(2)) */
    if (radix == 10 && at < length && text[at] == '.' && next() != '.' &&
        !is_name_start(next())) {
        made.kind = TokenKind::Float;
        for (; at < length &&
               (text[at] == '.' || text[at] == '_' || is_digit(text[at]));
             at++) {
            if (text[at] == '.' && std::ranges::contains(bytes, '.'))
                break;
            if (text[at] != '_')
                bytes.push_back(static_cast<uint8_t>(text[at]));
        }
    }
    bool exponent = at < length && (text[at] == 'e' || text[at] == 'E') &&
                    (is_digit(next()) ||
                     ((next() == '-' || next() == '+') && is_digit(next(2))));
    if (radix == 10 && exponent) {
        made.kind = TokenKind::Float;
        bytes.push_back('e');
        at++;
        for (; at < length && (is_digit(text[at]) || text[at] == '_' ||
                               ((text[at] == '-' || text[at] == '+') &&
                                bytes[bytes.size() - 1] == 'e'));
             at++)
            if (text[at] != '_')
                bytes.push_back(static_cast<uint8_t>(text[at]));
    }
    uint32_t suffix = at;
    while (at_name_part())
        at++;
    if (at > suffix)
        made.suffix = unit.intern(text + suffix, at - suffix);
    bool float_suffix =
        unit.is_named(made.suffix, "f32") || unit.is_named(made.suffix, "f64");
    if (made.kind == TokenKind::Integer && float_suffix && radix == 10)
        made.kind = TokenKind::Float;
    if (made.kind == TokenKind::Float) {
        bytes.push_back(0);
        const char *digits =
            static_cast<const char *>(static_cast<void *>(bytes.data()));
        made.floating = strtod(digits, nullptr);
        made.single = strtof(digits, nullptr);
    } else if (too_large) {
        unit.error({.at = base + start}, nullptr,
                   "integer literal is too large");
    }
}

/* one character of the text, decoded from UTF-8 */
uint32_t Lexer::character()
{
    auto first = static_cast<uint8_t>(text[at]);
    uint32_t more = 0;
    uint32_t value = first;
    if (first >= 0xf0) {
        more = 3;
        value = first & 7U;
    } else if (first >= 0xe0) {
        more = 2;
        value = first & 15U;
    } else if (first >= 0xc0) {
        more = 1;
        value = first & 31U;
    }
    at++;
    for (; more && at < length; more--, at++)
        value = value << 6 | (static_cast<uint8_t>(text[at]) & 63U);
    return value;
}

/* reference.tokens.literal: the escape after a backslash at `at` */
uint32_t Lexer::escape(bool of_bytes)
{
    Location start = here();
    at++;
    if (at >= length)
        return 0;
    char c = text[at++];
    switch (c) {
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case '0':
        return 0;
    case '\\':
    case '\'':
    case '"':
        return static_cast<uint8_t>(c);
    case 'x': {
        uint32_t high = 16;
        uint32_t low = 16;
        if (at + 1 < length) {
            high = digit_value(text[at]);
            low = digit_value(text[at + 1]);
        }
        if (high > 15 || low > 15 || (!of_bytes && high > 7)) {
            unit.error(start, nullptr, "invalid \\x escape");
            return 0;
        }
        at += 2;
        return high * 16 + low;
    }
    case 'u': {
        uint32_t value = 0;
        bool good = !of_bytes && at < length && text[at] == '{';
        if (good) {
            at++;
            for (; at < length && text[at] != '}' && good; at++) {
                if (text[at] == '_')
                    continue;
                uint32_t digit = digit_value(text[at]);
                good = digit < 16 && value <= 0xfffff;
                value = value * 16 + digit;
            }
            at++;
        }
        if (!good || value > 0x10ffff || (value >= 0xd800 && value < 0xe000)) {
            unit.error(start, nullptr, "invalid unicode character escape");
            return 0;
        }
        return value;
    }
    default:
        unit.error(start, nullptr, "unknown character escape");
        return 0;
    }
}

void append_utf8(OwnedArray<uint8_t> &bytes, uint32_t c)
{
    if (c < 0x80) {
        bytes.push_back(static_cast<uint8_t>(c));
        return;
    }
    if (c >= 0x10000) {
        bytes.push_back(static_cast<uint8_t>(0xf0 | c >> 18));
        bytes.push_back(static_cast<uint8_t>(0x80 | (c >> 12 & 63)));
        bytes.push_back(static_cast<uint8_t>(0x80 | (c >> 6 & 63)));
    } else if (c >= 0x800) {
        bytes.push_back(static_cast<uint8_t>(0xe0 | c >> 12));
        bytes.push_back(static_cast<uint8_t>(0x80 | (c >> 6 & 63)));
    } else {
        bytes.push_back(static_cast<uint8_t>(0xc0 | c >> 6));
    }
    bytes.push_back(static_cast<uint8_t>(0x80 | (c & 63)));
}

/* 'a' or 'lifetime */
void Lexer::quote(Token &made)
{
    Location start = here();
    if (is_name_start(next())) {
        uint32_t saved = at;
        at++;
        /* 'r#a */
        const bool is_raw = has_prefixes() && text[at] == 'r' &&
                            next() == '#' && is_name_start(next(2));
        if (is_raw)
            at += 2;
        uint32_t name = at;
        character();
        bool one = at < length && text[at] == '\'';
        if (!one) {
            while (at_name_part())
                at++;
            made.kind = TokenKind::Lifetime;
            made.is_raw = is_raw;
            made.name = unit.intern(text + name, at - name);
            return;
        }
        at = saved;
    }
    made.kind = TokenKind::Character;
    at++;
    if (at < length && text[at] == '\\')
        made.value = escape(false);
    else if (at < length)
        made.value = character();
    if (at >= length || text[at] != '\'') {
        unit.error(start, "E0762", "unterminated character literal");
        return;
    }
    at++;
}

void Lexer::end_c_string(Location start)
{
    for (const uint8_t byte : bytes)
        if (!byte) {
            unit.error(start, nullptr,
                       "null characters in C string literals are not "
                       "supported");
            break;
        }
    bytes.push_back(0);
}

void Lexer::string(Token &made, TokenKind kind)
{
    Location start = here();
    bool of_bytes = kind == TokenKind::ByteString;
    made.kind = kind;
    bytes.clear();
    at++;
    while (at < length && text[at] != '"') {
        if (text[at] != '\\') {
            bytes.push_back(static_cast<uint8_t>(text[at++]));
            continue;
        }
        /* a line's end after a backslash: the blanks after it too */
        if (next() == '\n') {
            at++;
            while (at < length && (text[at] == ' ' || text[at] == '\n' ||
                                   text[at] == '\t' || text[at] == '\r'))
                at++;
            continue;
        }
        bool one_byte =
            of_bytes || (kind == TokenKind::CString && next() == 'x');
        uint32_t c = escape(one_byte);
        if (one_byte)
            bytes.push_back(static_cast<uint8_t>(c));
        else
            append_utf8(bytes, c);
    }
    if (at >= length)
        unit.error(start, "E0765", "unterminated double quote string");
    at++;
    if (kind == TokenKind::CString)
        end_c_string(start);
    made.text = unit.pool.list(bytes);
}

/* r"...", r#"..."# */
void Lexer::raw_string(Token &made, TokenKind kind)
{
    Location start = here();
    made.kind = kind;
    bytes.clear();
    uint32_t hashes = 0;
    for (; at < length && text[at] == '#'; at++)
        hashes++;
    if (at >= length || text[at] != '"') {
        unit.error(start, nullptr, "a raw string starts with a quote");
        return;
    }
    at++;
    for (; at < length; at++) {
        uint32_t closing = 0;
        if (text[at] == '"')
            while (closing < hashes && next(closing + 1) == '#')
                closing++;
        if (text[at] == '"' && closing == hashes) {
            at += 1 + hashes;
            if (kind == TokenKind::CString)
                end_c_string(start);
            made.text = unit.pool.list(bytes);
            return;
        }
        bytes.push_back(static_cast<uint8_t>(text[at]));
    }
    unit.error(start, "E0748", "unterminated raw string");
}

/* the longest punctuation at `at` */
void Lexer::punctuation(Token &made)
{
    const auto first = static_cast<uint8_t>(text[at]);
    if (first < marks.size()) {
        const Marks &of = marks[first];
        for (size_t i = 0; i < of.count; i++) {
            const Marks::Mark &m = of.marks[i];
            if ((m.length > 1 && next() != m.second) ||
                (m.length > 2 && next(2) != m.third))
                continue;
            made.kind = m.kind;
            at += m.length;
            return;
        }
    }
    unit.error(here(), nullptr, "unknown start of token");
    character();
    made.kind = TokenKind::Count;
}

void Lexer::token(Token &made)
{
    char c = text[at];
    bool raw_after =
        next() == '"' || (next() == '#' && (next(2) == '"' || next(2) == '#'));
    if (is_digit(c)) {
        number(made);
    } else if (c == '"') {
        string(made, TokenKind::String);
    } else if (c == 'r' && raw_after) {
        at++;
        raw_string(made, TokenKind::String);
    } else if ((c == 'b' || (c == 'c' && has_prefixes())) && next() == '"') {
        at++;
        TokenKind kind = TokenKind::ByteString;
        if (c == 'c')
            kind = TokenKind::CString;
        string(made, kind);
    } else if ((c == 'b' || (c == 'c' && has_prefixes())) && next() == 'r' &&
               (next(2) == '"' || next(2) == '#')) {
        at += 2;
        TokenKind kind = TokenKind::ByteString;
        if (c == 'c')
            kind = TokenKind::CString;
        raw_string(made, kind);
    } else if (c == 'b' && next() == '\'') {
        Location start = here();
        at += 2;
        made.kind = TokenKind::Byte;
        if (at < length && text[at] == '\\')
            made.value = escape(true);
        else if (at < length)
            made.value = character();
        if (at >= length || text[at] != '\'')
            unit.error(start, "E0763", "unterminated byte constant");
        at++;
    } else if (c == '\'') {
        quote(made);
    } else if (is_name_start(c)) {
        word(made);
    } else {
        punctuation(made);
    }
}

/* whether each ( [ { has its own ) ] }: what is not is reported */
bool Lexer::check_delimiters()
{
    OwnedArray<Token> open;
    for (const Token &t : out) {
        TokenKind closed = TokenKind::End;
        switch (t.kind) {
        case TokenKind::LeftParenthesis:
        case TokenKind::LeftBrace:
        case TokenKind::LeftBracket:
            open.push_back(t);
            continue;
        case TokenKind::RightParenthesis:
            closed = TokenKind::LeftParenthesis;
            break;
        case TokenKind::RightBrace:
            closed = TokenKind::LeftBrace;
            break;
        case TokenKind::RightBracket:
            closed = TokenKind::LeftBracket;
            break;
        default:
            continue;
        }
        const char *spelled = token_spelling(t.kind);
        if (open.empty()) {
            unit.error(t.at, nullptr, "unexpected closing delimiter: `%s`",
                       spelled);
            return false;
        }
        if (open[open.size() - 1].kind != closed) {
            unit.error(t.at, nullptr, "mismatched closing delimiter: `%s`",
                       spelled);
            return false;
        }
        open.pop_back();
    }
    if (open.empty())
        return true;
    unit.error(open[open.size() - 1].at, nullptr,
               "this file contains an unclosed delimiter");
    return false;
}

/* reference.input.shebang-removal: `#!` begins one, unless a [ is behind it
   and the blanks and comments */
bool Lexer::at_shebang()
{
    if (length < 2 || text[0] != '#' || text[1] != '!')
        return false;
    at = 2;
    skip_blanks();
    const bool is_attribute = at < length && text[at] == '[';
    at = 0;
    return !is_attribute;
}

/* RFC 3503: from a line of three or more - to the next of as many, for other
   programs */
void Lexer::skip_frontmatter()
{
    uint32_t from = at;
    while (from < length && (text[from] == ' ' || text[from] == '\t' ||
                             text[from] == '\r' || text[from] == '\n'))
        from++;
    if (from && text[from - 1] != '\n')
        return;
    uint32_t dashes = 0;
    while (from + dashes < length && text[from + dashes] == '-')
        dashes++;
    if (dashes < 3)
        return;
    /* (it may say whose it is: the letters of a file's name) */
    uint32_t behind = from + dashes, line = behind;
    while (line < length && text[line] != '\n' && text[line] != '\r')
        line++;
    while (behind < line && (text[behind] == ' ' || text[behind] == '\t'))
        behind++;
    while (line > behind && (text[line - 1] == ' ' || text[line - 1] == '\t'))
        line--;
    for (uint32_t i = behind; i < line; i++) {
        const char c = text[i];
        const bool is_letter = is_name_start(c) || (i > behind && is_digit(c));
        if (is_letter || (i > behind && (c == '-' || c == '.')))
            continue;
        unit.error({.at = base + behind}, nullptr,
                   "invalid infostring for frontmatter");
        break;
    }
    for (uint32_t i = from + dashes; i < length; i++) {
        if (text[i - 1] != '\n')
            continue;
        uint32_t closing = 0;
        while (i + closing < length && text[i + closing] == '-')
            closing++;
        if (closing == dashes) {
            at = i + closing;
            return;
        }
    }
    unit.error({.at = base + from}, nullptr, "unclosed frontmatter");
}

/* reference.comments.doc: what is behind one has to be an item, a field ... */
void Lexer::check_documented(TokenKind behind)
{
    const Location is = std::exchange(documented, {});
    if (behind == TokenKind::RightBrace ||
        behind == TokenKind::RightParenthesis ||
        behind == TokenKind::RightBracket || behind == TokenKind::Comma ||
        behind == TokenKind::Semicolon)
        unit.error(is, "E0585",
                   "found a documentation comment that doesn't document "
                   "anything");
    else if (behind == TokenKind::End)
        unit.error(is, nullptr, "expected item after doc comment");
}

void Lexer::run()
{
    if (at_shebang())
        while (at < length && text[at] != '\n')
            at++;
    if (how.may_have_frontmatter)
        skip_frontmatter();
    for (;;) {
        skip_blanks();
        Token made;
        made.at = here();
        if (at >= length) {
            made.at = {.at = base + length};
            if (documented.at)
                check_documented(TokenKind::End);
            if (!check_delimiters())
                out.clear();
            out.push_back(made);
            return;
        }
        uint32_t start = at;
        token(made);
        made.length = at - start;
        if (made.kind == TokenKind::Count)
            continue;
        if (documented.at)
            check_documented(made.kind);
        follow_macro(made);
        out.push_back(made);
    }
}

void intern_keywords(Unit &unit)
{
    for (uint32_t k = 0; k < keyword_count; k++) {
        Name name =
            unit.intern(spellings[static_cast<size_t>(TokenKind::As) + k]);
        VCHECK(name.id == k + 1);
    }
}

void tokenize(Unit &unit, const SourceText &source, OwnedArray<Token> &out,
              const Tokenizing &how)
{
    Lexer(unit, source, out, how).run();
}

} // namespace rust
