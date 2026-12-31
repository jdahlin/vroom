/*
 * lexer.cpp: a Rust source text as tokens (reference.tokens).
 *
 * Errors are reported where they are found and the lexer goes on: the parser
 * always gets a token array that ends in TokenKind::End.
 */
module;

#include <algorithm>
#include <array>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;

extern "C++" {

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
    void raw_string(Token &made, TokenKind kind);
    bool digits(bool of_sixteen);
    bool exponent();
    void whole_number(Token &made, uint32_t start, uint32_t radix);
    void suffix(Token &made);
    void refuse_prefix(uint32_t start);
    uint32_t inside(Token &made, uint32_t start, uint32_t end,
                    const LiteralForm &form);
    bool one_character(Token &made, bool of_bytes);
    void string_text(Token &made, uint32_t start, uint32_t end, bool is_raw);
    bool skip_string();
    bool is_reserved(Token &made);
    void stop();
    void refuse_rest(Location start, const char *code, const char *what);
    bool check_delimiters();
    void punctuation(Token &made);
    uint32_t wide_space_at(uint32_t from) const;
    /* (nearly every byte is ASCII) */
    uint32_t wide_space(uint32_t from) const
    {
        if (static_cast<uint8_t>(text[from]) < 0x80)
            return 0;
        return wide_space_at(from);
    }

    Unit &unit;
    const char *text;
    uint32_t length, base;
    uint32_t at = 0;
    bool is_cut = false; /* refuse_rest() */
    /* the last documentation comment that no macro is given, if nothing is
       behind it yet */
    Location documented;
    uint32_t in_macro = 0; /* the delimiters open since a macro's first */
    bool has_parameters =
        false; /* ... which is `macro name(`: a body follows */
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
    refuse_rest(start, "E0758", "block comment");
}

/* how many bytes at `from` are a blank outside ASCII, or a file's byte order
   mark (reference.whitespace); 0: it is none */
uint32_t Lexer::wide_space_at(uint32_t from) const
{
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
        made.literal = &no_literal;
        if (kind == TokenKind::Identifier)
            made.name = unit.intern("doc");
        if (kind == TokenKind::String)
            made.literal =
                unit.pool.made(Literal{.text = unit.pool.list(bytes)});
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
        has_parameters = has_parameters && t.kind != TokenKind::RightBrace;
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
    if (is_definition && !in_macro)
        has_parameters = t.kind == TokenKind::LeftParenthesis;
    else if (!in_macro && has_parameters)
        is_definition =
            before && out[before - 1].kind == TokenKind::RightParenthesis;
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
    /* k#name: a keyword, whatever it spells (forced_keywords); one that is none
       keeps its k# */
    const bool is_forced = has_prefixes() && text[at] == 'k' && next() == '#' &&
                           is_name_start(next(2));
    const uint32_t first = at;
    if (raw || is_forced)
        at += 2;
    uint32_t start = at;
    while (at_name_part())
        at++;
    uint32_t n = at - start;
    made.kind = TokenKind::Identifier;
    made.name = unit.intern(text + start, n);
    made.is_raw = raw;
    if (raw &&
        (unit.is_named(made.name, "_") || unit.is_named(made.name, "self") ||
         unit.is_named(made.name, "super") ||
         unit.is_named(made.name, "crate") || unit.is_named(made.name, "Self")))
        unit.error({.at = base + start - 2}, nullptr,
                   "`%.*s` cannot be a raw identifier", static_cast<int>(n),
                   text + start);
    if (raw)
        return;
    refuse_prefix(start);
    /* (the keywords are the first names: tokenize) */
    uint32_t keyword = made.name.id - 1;
    if (keyword < keyword_count)
        made.kind = static_cast<TokenKind>(
            static_cast<uint32_t>(TokenKind::As) + keyword);
    else if (is_forced)
        made.name = unit.intern(text + first, at - first);
    if (is_forced)
        unit.forced_keywords.push_back({.at = base + first});
}

/* reference.tokens.literal: the digits at `at`, and the _ between them; whether
   there is one */
bool Lexer::digits(bool of_sixteen)
{
    const size_t before = bytes.size();
    for (; at < length; at++) {
        if (text[at] == '_')
            continue;
        if (!is_digit(text[at]) && (!of_sixteen || digit_value(text[at]) > 15))
            break;
        bytes.push_back(static_cast<uint8_t>(text[at]));
    }
    return bytes.size() != before;
}

/* what the digits are, those from `start` on being wrong ones where the base
   has fewer */
void Lexer::whole_number(Token &made, uint32_t start, uint32_t radix)
{
    Bits value = 0;
    for (uint32_t i = start; i < at; i++) {
        const uint32_t digit = digit_value(text[i]);
        if (text[i] == '_')
            continue;
        if (digit >= radix) {
            unit.error({.at = base + i}, nullptr,
                       "invalid digit for a base %u literal", radix);
            made.is_wrong = true;
            continue;
        }
        if (value > (~Bits{0} - digit) / radix)
            made.is_too_large = true;
        value = value * radix + digit;
    }
    made.literal = unit.pool.made(Literal{.value = value});
}

/* e10 at `at`: whether it has a digit */
bool Lexer::exponent()
{
    bytes.push_back('e');
    at++;
    if (at < length && (text[at] == '-' || text[at] == '+'))
        bytes.push_back(static_cast<uint8_t>(text[at++]));
    return digits(false);
}

void Lexer::number(Token &made)
{
    const Location start = here();
    uint32_t radix = 10;
    const char *base_name = nullptr;
    if (text[at] == '0' && next() == 'x') {
        radix = 16;
        base_name = "hexadecimal";
    } else if (text[at] == '0' && next() == 'o') {
        radix = 8;
        base_name = "octal";
    } else if (text[at] == '0' && next() == 'b') {
        radix = 2;
        base_name = "binary";
    }
    if (radix != 10)
        at += 2;
    made.kind = TokenKind::Integer;
    bytes.clear();
    const uint32_t first = at;
    const bool has_digits = digits(radix == 16);
    bool has_exponent = true;
    if (!has_digits) {
        unit.error(start, "E0768", "no valid digits found for number");
        made.is_wrong = true;
    } else if (at < length && text[at] == '.' && next() != '.' &&
               !is_name_start(next())) {
        /* 1.5, 1. (not 1..2, 1.max(2)) */
        made.kind = TokenKind::Float;
        bytes.push_back('.');
        at++;
        if (at < length && is_digit(text[at])) {
            digits(false);
            if (at < length && (text[at] == 'e' || text[at] == 'E'))
                has_exponent = exponent();
        }
    } else if (at < length && (text[at] == 'e' || text[at] == 'E')) {
        made.kind = TokenKind::Float;
        has_exponent = exponent();
    } else {
        whole_number(made, first, radix);
    }
    if (!has_exponent) {
        unit.error(start, nullptr, "expected at least one digit in exponent");
        made.is_wrong = true;
    }
    if (made.kind == TokenKind::Float && base_name) {
        unit.error(start, nullptr, "%s float literal is not supported",
                   base_name);
        made.is_wrong = true;
    }
    suffix(made);
    bool float_suffix = unit.is_named(made.suffix, "f32") ||
                        unit.is_named(made.suffix, "f64") ||
                        unit.is_named(made.suffix, "f16") ||
                        unit.is_named(made.suffix, "f128");
    if (made.kind == TokenKind::Integer && float_suffix && radix == 10)
        made.kind = TokenKind::Float;
    if (made.kind != TokenKind::Float)
        return;
    bytes.push_back(0);
    const char *spelled =
        static_cast<const char *>(static_cast<void *>(bytes.data()));
    made.literal = unit.pool.made(Literal{.floating = strtod(spelled, nullptr),
                                          .single = strtof(spelled, nullptr)});
}

/* the name right behind a literal */
void Lexer::suffix(Token &made)
{
    const uint32_t start = at;
    if (at >= length || !is_name_start(text[at]) || wide_space(at))
        return;
    while (at_name_part())
        at++;
    if (at - start == 1 && text[start] == '_') {
        unit.error({.at = base + start}, nullptr,
                   "underscore literal suffix is not allowed");
        return;
    }
    made.suffix = unit.intern(text + start, at - start);
}

/* `name` before a quote or #, which no literal begins with */
void Lexer::refuse_prefix(uint32_t start)
{
    if (!has_prefixes() || at >= length ||
        (text[at] != '#' && text[at] != '"' && text[at] != '\''))
        return;
    unit.error({.at = base + start}, nullptr, "prefix `%.*s` is unknown",
               static_cast<int>(at - start), text + start);
}

/* what is from `start` to `end` is a literal's inside */
uint32_t Lexer::inside(Token &made, uint32_t start, uint32_t end,
                       const LiteralForm &form)
{
    bytes.clear();
    return unescaped(unit, {text + start, end - start}, {.at = base + start},
                     form, bytes, made.is_wrong);
}

/* 'a' whose quote is at `at`, or what b'a' has behind its b: whether it ends */
bool Lexer::one_character(Token &made, bool of_bytes)
{
    const uint32_t start = ++at;
    size_t behind = at;
    if (at < length)
        next_character({text, length}, behind);
    if (at < length && text[at] != '\\' && behind < length &&
        text[behind] == '\'') {
        at = static_cast<uint32_t>(behind);
    } else {
        while (at < length && text[at] != '\'' && text[at] != '/' &&
               (text[at] != '\n' || next() == '\'')) {
            if (text[at] == '\\')
                at++;
            at++;
        }
    }
    if (at >= length || text[at] != '\'')
        return false;
    made.literal = unit.pool.made(
        Literal{.value = inside(made, start, at,
                                {.is_one = true, .of_bytes = of_bytes})});
    at++;
    suffix(made);
    return true;
}

/* 'a' or 'lifetime */
void Lexer::quote(Token &made)
{
    const Location start = here();
    size_t behind = at + 1;
    if (behind < length)
        next_character({text, length}, behind);
    const bool is_one = behind < length && text[behind] == '\'';
    const bool is_number = is_digit(next());
    if (is_one || (!is_name_start(next()) && !is_number)) {
        made.kind = TokenKind::Character;
        if (!one_character(made, false))
            refuse_rest(start, "E0762", "character literal");
        return;
    }
    at++;
    /* 'r#a */
    made.is_raw = has_prefixes() && text[at] == 'r' && next() == '#' &&
                  is_name_start(next(2));
    if (made.is_raw)
        at += 2;
    const uint32_t name = at;
    while (at_name_part())
        at++;
    made.kind = TokenKind::Lifetime;
    made.name = unit.intern(text + name, at - name);
    if (at < length && text[at] == '\'') {
        /* (more than one between the quotes) */
        const uint32_t end = at++;
        made.kind = TokenKind::Character;
        made.is_raw = false;
        made.literal = unit.pool.made(Literal{
            .value = inside(made, start.at - base + 1, end, {.is_one = true})});
    } else if (is_number) {
        unit.error(start, nullptr, "lifetimes cannot start with a number");
    } else if (at < length && text[at] == '#' && !made.is_raw) {
        refuse_prefix(start.at - base);
    } else if (made.is_raw && (unit.is_named(made.name, "_") ||
                               unit.is_named(made.name, "self") ||
                               unit.is_named(made.name, "super") ||
                               unit.is_named(made.name, "crate") ||
                               unit.is_named(made.name, "Self"))) {
        unit.error(start, nullptr, "`%.*s` cannot be a raw lifetime",
                   unit.length_of(made.name), unit.text_of(made.name));
    }
}

/* the text of a string of its kind, its inside from `start` to `end` */
void Lexer::string_text(Token &made, uint32_t start, uint32_t end, bool is_raw)
{
    static_cast<void>(inside(made, start, end,
                             {.of_bytes = made.kind == TokenKind::ByteString,
                              .is_raw = is_raw,
                              .is_c = made.kind == TokenKind::CString}));
    if (made.kind == TokenKind::CString)
        bytes.push_back(0);
    made.literal = unit.pool.made(Literal{.text = unit.pool.list(bytes)});
    suffix(made);
}

/* behind the first quote, to behind the last; whether there is one */
bool Lexer::skip_string()
{
    for (; at < length && text[at] != '"'; at++)
        if (text[at] == '\\' && (next() == '\\' || next() == '"'))
            at++;
    if (at >= length)
        return false;
    at++;
    return true;
}

void Lexer::string(Token &made, TokenKind kind)
{
    const Location start = here();
    made.kind = kind;
    const uint32_t first = ++at;
    if (skip_string()) {
        string_text(made, first, at - 1, false);
        return;
    }
    const char *code = "E0765", *what = "double quote string";
    if (kind == TokenKind::ByteString) {
        code = "E0766";
        what = "double quote byte string";
    } else if (kind == TokenKind::CString) {
        code = "E0767";
        what = "C string";
    }
    refuse_rest(start, code, what);
}

/* r"...", r#"..."# */
void Lexer::raw_string(Token &made, TokenKind kind)
{
    const Location start = here();
    made.kind = kind;
    uint32_t hashes = 0;
    for (; at < length && text[at] == '#'; at++)
        hashes++;
    if (at >= length || text[at] != '"') {
        size_t behind = at;
        uint32_t c = 0;
        if (at < length)
            c = next_character({text, length}, behind);
        unit.error(start, nullptr,
                   "found invalid character; only `#` is allowed in raw string "
                   "delimitation: %.*s",
                   static_cast<int>(behind - at), text + at);
        static_cast<void>(c);
        stop();
        return;
    }
    const uint32_t first = ++at;
    for (; at < length; at++) {
        if (text[at] != '"')
            continue;
        uint32_t closing = 0;
        while (closing < hashes && next(closing + 1) == '#')
            closing++;
        if (closing != hashes)
            continue;
        const uint32_t end = at;
        at += 1 + hashes;
        if (hashes > 255) {
            unit.error(start, nullptr,
                       "too many `#` symbols: raw strings may be delimited by "
                       "up to 255 `#` symbols, but found %u",
                       hashes);
            stop();
            return;
        }
        string_text(made, first, end, true);
        return;
    }
    refuse_rest(start, "E0748", "raw string");
}

/* `#"a"#` and `##`: whether it is one, which 2024 has kept for later */
bool Lexer::is_reserved(Token &made)
{
    if (how.edition < 2024 || (next() != '"' && next() != '#'))
        return false;
    const Location start = here();
    uint32_t hashes = 0;
    while (next(hashes) == '#')
        hashes++;
    made.kind = TokenKind::Integer;
    made.is_wrong = true;
    if (next(hashes) != '"') {
        unit.error(start, nullptr, "reserved multi-hash token is forbidden");
        at += 2;
        return true;
    }
    at += hashes;
    const Location quoted = here();
    at++;
    if (!skip_string()) {
        refuse_rest(quoted, "E0765", "double quote string");
        return true;
    }
    for (uint32_t i = 0; i < hashes && at < length && text[at] == '#'; i++)
        at++;
    suffix(made);
    unit.error(start, nullptr, "invalid string literal");
    return true;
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
    size_t behind = at;
    const uint32_t c = next_character({text, length}, behind);
    if (c < ' ' || c >= 0x7f)
        unit.error(here(), nullptr, "unknown start of token: \\u{%x}", c);
    else
        unit.error(here(), nullptr, "unknown start of token: %c",
                   static_cast<int>(c));
    at = static_cast<uint32_t>(behind);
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
        at++;
        const Location start = here();
        made.kind = TokenKind::Byte;
        if (!one_character(made, true))
            refuse_rest(start, "E0763", "byte constant");
    } else if (c == '\'') {
        quote(made);
    } else if (is_name_start(c)) {
        word(made);
    } else if (c != '#' || !is_reserved(made)) {
        punctuation(made);
    }
}

/* what has no end: nothing is known of what is behind its start */
void Lexer::refuse_rest(Location start, const char *code, const char *what)
{
    unit.error(start, code, "unterminated %s", what);
    stop();
}

void Lexer::stop()
{
    is_cut = true;
    at = length;
}

/* what a closing delimiter closes; End: it is none */
static TokenKind opening_of(TokenKind kind)
{
    switch (kind) {
    case TokenKind::RightParenthesis:
        return TokenKind::LeftParenthesis;
    case TokenKind::RightBrace:
        return TokenKind::LeftBrace;
    case TokenKind::RightBracket:
        return TokenKind::LeftBracket;
    default:
        return TokenKind::End;
    }
}

/* whether each ( [ { has its own ) ] }: what is not is reported.  A closing one
   that is not the innermost's closes one around it, if there is such a one; of
   a `}` too many, a `)` or `]` that did not fit is the reason. */
bool Lexer::check_delimiters()
{
    OwnedArray<TokenKind> open;
    OwnedArray<Token> wrong;
    const Token *unexpected = nullptr;
    for (const Token &t : out) {
        if (t.kind == TokenKind::LeftParenthesis ||
            t.kind == TokenKind::LeftBrace || t.kind == TokenKind::LeftBracket)
            open.push_back(t.kind);
        const TokenKind closed = opening_of(t.kind);
        if (closed == TokenKind::End)
            continue;
        if (open.empty()) {
            unexpected = &t;
            break;
        }
        if (open.back() != closed)
            wrong.push_back(t);
        bool is_around = true;
        while (is_around && open.back() != closed) {
            open.pop_back();
            is_around = false;
            for (const TokenKind one : open)
                is_around = is_around || one == closed;
        }
        if (is_around)
            open.pop_back();
    }
    for (const Token &t : wrong)
        if (!unexpected || t.kind == TokenKind::RightBrace)
            unit.error(t.at, nullptr, "mismatched closing delimiter: `%s`",
                       token_spelling(t.kind));
    if (unexpected)
        unit.error(unexpected->at, nullptr,
                   "unexpected closing delimiter: `%s`",
                   token_spelling(unexpected->kind));
    uint32_t end = length;
    if (end && text[end - 1] == '\n')
        end--;
    if (!unexpected && !open.empty())
        unit.error({.at = base + end}, nullptr,
                   "this file contains an unclosed delimiter");
    return !unexpected && wrong.empty() && open.empty();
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
            if (is_cut || !check_delimiters()) {
                /* (not for a text that a macro only looks at) */
                unit.is_cut = unit.is_cut || !unit.quiet;
                out.clear();
            }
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

} // extern "C++"
