/* vcc preprocessor: #if expressions */
module;

#include "port/cpu.h"
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"
#include "frontend/lex/keywords.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* the length of a size suffix ([lex.icon]) at the start of `suffix`: l and ll, C++'s z, C's
   wb and clang's __wb in C++; 0: none */
static size_t size_suffix_length(std::string_view suffix, bool cxx)
{
    char c = suffix[0];

    if (c == 'l' || c == 'L') {
        if (suffix.size() > 1 && suffix[1] == c)
            return 2;
        return 1;
    }
    if (cxx && (c == 'z' || c == 'Z'))
        return 1;
    if (cxx && (suffix.starts_with("__wb") || suffix.starts_with("__WB")))
        return 4;
    if (!cxx && (suffix.starts_with("wb") || suffix.starts_with("WB")))
        return 2;
    return 0;
}

/* an integer-suffix: u and a size suffix, in either order; false: no such suffix */
static bool integer_suffix_parse(std::string_view suffix, bool cxx,
                                 bool *is_unsigned)
{
    bool sized = false;

    while (!suffix.empty()) {
        char c = suffix[0];
        size_t taken = 1;

        if ((c == 'u' || c == 'U') && !*is_unsigned) {
            *is_unsigned = true;
        } else {
            taken = pp::size_suffix_length(suffix, cxx);
            if (sized || !taken)
                return false;
            sized = true;
        }
        suffix.remove_prefix(taken);
    }
    return true;
}

/* a size_t suffix before C++23, a _BitInt suffix before C23: extensions */
static void suffix_extension_report(pp::Context *p, const pp::Ptok *t,
                                    std::string_view suffix)
{
    bool size = suffix.find_first_of("zZ") != std::string_view::npos;
    bool bit_precise = suffix.find_first_of("bB") != std::string_view::npos;
    int cxx = p->options->cxx;
    diag::Info at = {.what = "warning",
                     .loc = t->loc,
                     .r = nullptr,
                     .nr = 0,
                     .fx = nullptr,
                     .nfx = 0,
                     .ms = nullptr,
                     .mlen = 0};

    if (size && cxx && (cxx < 23 || cxx >= 98))
        diag::warning_report(&p->diagnostics, "c++23-extensions", true, nullptr,
                             &at,
                             "'size_t' suffix for literals is a C++23 "
                             "extension");
    if (bit_precise && !cxx && !p->options->c23)
        diag::warning_report(&p->diagnostics, "c23-extensions", true, nullptr,
                             &at,
                             "'_BitInt' suffix for literals is a C23 "
                             "extension");
}

pp::IfValue number_parse(pp::Context *p, const pp::Ptok *t)
{
    char *tmp = VALLOCA(char, t->len + 1);
    size_t n = 0, i = 0;
    const char *s = pp::token_spell(t, tmp, &n);
    unsigned base = 10;
    uint64_t v = 0;
    bool over = false, u = false;
    pp::IfValue r{};

    if (n > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        i = 2;
    } else if (n > 1 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        base = 2;
        i = 2;
    } else if (n > 1 && s[0] == '0' && (s[1] == 'o' || s[1] == 'O')) {
        base = 8;
        i = 2;
    } else if (s[0] == '0') {
        base = 8;
    }
    size_t first_digit = i;
    for (; i < n; i++) {
        if (s[i] == '\'')
            continue;
        const auto d = static_cast<unsigned>(common::hex_digit_value(s[i]));
        if (d >= base)
            break;
        if (v > (UINT64_MAX - d) / base)
            over = true;
        v = v * base + d;
    }

    if (i == first_digit ||
        !pp::integer_suffix_parse({s + i, n - i}, p->options->cxx, &u))
        diag::report_at(
            &p->diagnostics, t->loc, "error",
            "invalid integer constant '%.*s' in preprocessor expression",
            static_cast<int>(n), s);
    else
        pp::suffix_extension_report(p, t, {s + i, n - i});
    if (over)
        diag::report_at(&p->diagnostics, t->loc, "error",
                        "integer literal is too large to be represented in any "
                        "integer type");
    r.v = v;
    r.u = u || v > INT64_MAX;
    return r;
}

/* -Wundef: an identifier that is not a macro, about to read as 0 */
static VNOINLINE VCOLD void
undefined_identifier_report(pp::Context *p, uint32_t id, uint32_t loc)
{
    diag::Info d = {.what = "warning",
                    .loc = loc,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = nullptr,
                    .mlen = 0};

    diag::warning_report(&p->diagnostics, "undef", false, nullptr, &d,
                         "'%.*s' is not defined, evaluates to 0",
                         static_cast<int>(port::intern_ents[id].len),
                         port::intern_ents[id].s);
}

static pp::IfValue character_constant_parse(pp::Context *p, const pp::Ptok *t)
{
    char *tmp = VALLOCA(char, t->len + 1);
    size_t n = 0;
    const char *s = pp::token_spell(t, tmp, &n), *e = nullptr;
    uint64_t v = 0;
    unsigned cnt = 0;
    bool narrow = t->kind == lex::LexTokenCharacter ||
                  t->kind == lex::LexTokenUtf8Character;
    pp::IfValue r{};

    while (*s != '\'') {
        s++;
        n--;
    }
    e = s + n - 1;
    for (s++; s < e; cnt++) {
        uint64_t c = 0;

        if (*s == '\\') {
            s++;
            switch (*s) {
            case 'n':
                c = '\n';
                s++;
                break;
            case 't':
                c = '\t';
                s++;
                break;
            case 'r':
                c = '\r';
                s++;
                break;
            case 'a':
                c = 7;
                s++;
                break;
            case 'b':
                c = 8;
                s++;
                break;
            case 'f':
                c = 12;
                s++;
                break;
            case 'v':
                c = 11;
                s++;
                break;
            case 'e':
                c = 27;
                s++;
                break;
            case 'x':
                c = 0;
                for (s++; s < e && strchr("0123456789abcdefABCDEF", *s); s++)
                    c = c * 16 +
                        static_cast<unsigned>(common::hex_digit_value(*s));
                break;
            default:
                if (*s >= '0' && *s <= '7') {
                    c = 0;
                    for (int k = 0; k < 3 && s < e && *s >= '0' && *s <= '7';
                         k++, s++)
                        c = c * 8 + static_cast<unsigned>(*s - '0');
                } else {
                    c = static_cast<unsigned char>(*s++);
                }
            }
        } else {
            c = static_cast<unsigned char>(*s++);
        }
        if (narrow) {
            v = (v << 8) | (c & 0xff);
        } else {
            v = c;
        }
    }
    if (cnt > 1 && t->kind == lex::LexTokenCharacter) {
        diag::Span sp{};
        diag::Info d = {.what = "warning",
                        .loc = t->loc,
                        .r = &sp,
                        .nr = 0,
                        .fx = nullptr,
                        .nfx = 0,
                        .ms = nullptr,
                        .mlen = 0};

        if (cnt != 4) /* (4: -Wfour-char-constants, off) */
            diag::warning_report(&p->diagnostics, "multichar", true, nullptr,
                                 &d, "multi-character character constant");
        if (cnt > 4)
            diag::report_at(&p->diagnostics, t->loc, "warning",
                            "character constant too long for its type");
    }
    if (narrow && cnt == 1 && t->kind == lex::LexTokenCharacter &&
        !p->options->unsigned_char)
        v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v)));
    else if (narrow && cnt > 1)
        v = static_cast<uint64_t>(
            static_cast<int64_t>(static_cast<int32_t>(v)));
    /* [cpp.cond]/12: of its type's signedness: char16_t, char32_t and
       char8_t are unsigned; C++'s u8 literal without char8_t is a char */
    bool utf8 = t->kind == lex::LexTokenUtf8Character;
    if (utf8 && p->options->cxx && !pp::char8_type(p->options)) {
        if (!p->options->unsigned_char)
            v = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int8_t>(v)));
    } else {
        r.u = utf8 || t->kind == lex::LexTokenUtf16Character ||
              t->kind == lex::LexTokenUtf32Character;
    }
    r.v = v;
    return r;
}

struct IfEvaluation {
    pp::Context *p;
    pp::Ptok lookahead; /* lookahead */
    uint32_t loc;
    uint32_t previous_location; /* the last token consumed */
    uint32_t primary_first,
        primary_last; /* the last primary expression: first and last token */
    bool failed;
};

struct AlternativeToken {
    const char *name, *primary;
    uint8_t kind;
};

static const AlternativeToken *alternative_token_find(uint32_t id)
{
    static constexpr auto alternatives = std::to_array<AlternativeToken>({
        {.name = "and",
         .primary = "&&",
         .kind = lex::LexTokenAmpersandAmpersand},
        {.name = "and_eq",
         .primary = "&=",
         .kind = lex::LexTokenAmpersandEqual},
        {.name = "bitand", .primary = "&", .kind = lex::LexTokenAmpersand},
        {.name = "bitor", .primary = "|", .kind = lex::LexTokenPipe},
        {.name = "compl", .primary = "~", .kind = lex::LexTokenTilde},
        {.name = "not", .primary = "!", .kind = lex::LexTokenExclamation},
        {.name = "not_eq",
         .primary = "!=",
         .kind = lex::LexTokenExclamationEqual},
        {.name = "or", .primary = "||", .kind = lex::LexTokenPipePipe},
        {.name = "or_eq", .primary = "|=", .kind = lex::LexTokenPipeEqual},
        {.name = "xor", .primary = "^", .kind = lex::LexTokenCaret},
        {.name = "xor_eq", .primary = "^=", .kind = lex::LexTokenCaretEqual},
    });
    const auto &entry = port::intern_ents[id];

    for (const AlternativeToken &a : alternatives)
        if (entry.len == strlen(a.name) && !memcmp(entry.s, a.name, entry.len))
            return &a;
    return nullptr;
}

/* C++: the alternative tokens ([lex.digraph]) are operators, not names */
static void alternative_token_replace(pp::Ptok *t)
{
    if (const AlternativeToken *a = pp::alternative_token_find(t->id))
        t->kind = a->kind;
}

/* [lex.key]/2: so none of them names a macro */
bool alternative_token_macro_name(pp::Context *p, uint32_t id, uint32_t loc)
{
    if (!p->options->cxx || p->options->no_operator_names)
        return false;
    const AlternativeToken *a = pp::alternative_token_find(id);
    if (!a)
        return false;
    diag::report_at(&p->diagnostics, loc, "error",
                    "C++ operator '%s' (aka '%s') used as a macro name",
                    a->name, a->primary);
    return true;
}

static void if_token_advance(pp::IfEvaluation *e)
{
    e->previous_location = e->lookahead.loc;
    pp::token_expanded_next(e->p, &e->lookahead);
    /* [lex.ccon]/1: u8'c', two tokens of the lexer (cxx_token_next) */
    pp::Ptok *t = &e->lookahead;
    if (t->kind == lex::LexTokenIdentifier && t->len == 2 && t->s[0] == 'u' &&
        t->s[1] == '8' && t->s[2] == '\'' && e->p->options->cxx >= 17 &&
        e->p->options->cxx < 98) {
        pp::Ptok literal{};
        pp::token_expanded_next(e->p, &literal);
        t->kind = lex::LexTokenUtf8Character;
        t->len += literal.len;
    }
    if (e->p->options->cxx && !e->p->options->no_operator_names &&
        e->lookahead.kind == lex::LexTokenIdentifier)
        pp::alternative_token_replace(&e->lookahead);
}

static pp::IfValue if_comma_parse(pp::IfEvaluation *e, bool live);

static pp::IfValue if_primary_parse_inner(pp::IfEvaluation *e, bool live);
static pp::IfValue if_primary_parse(pp::IfEvaluation *e, bool live)
{
    uint32_t b = e->lookahead.loc;
    pp::IfValue r = pp::if_primary_parse_inner(e, live);

    e->primary_first = b, e->primary_last = e->previous_location;
    return r;
}

static pp::IfValue if_primary_parse_inner(pp::IfEvaluation *e, bool live)
{
    pp::IfValue r = {.v = 0, .u = false};
    pp::Context *p = e->p;

    if (port::stack_guard_low()) {
        diag::report_at(&p->diagnostics, e->lookahead.loc, "fatal error",
                        "#if expression nested too deeply");
        /* -E goes on after a fatal error: no operator is left to parse */
        e->failed = true;
        e->lookahead.kind = lex::LexTokenEof;
        return r;
    }
    switch (e->lookahead.kind) {
    case lex::LexTokenNumber:
        r = pp::number_parse(p, &e->lookahead);
        pp::if_token_advance(e);
        return r;
    case lex::LexTokenCharacter:
    case lex::LexTokenWideCharacter:
    case lex::LexTokenUtf8Character:
    case lex::LexTokenUtf16Character:
    case lex::LexTokenUtf32Character:
        r = pp::character_constant_parse(p, &e->lookahead);
        pp::if_token_advance(e);
        return r;
    case lex::LexTokenLeftParen:
        pp::if_token_advance(e);
        r = pp::if_comma_parse(e, live);
        if (e->lookahead.kind != lex::LexTokenRightParen) {
            if (!e->failed)
                diag::report_at(&p->diagnostics, e->loc, "error",
                                "expected ')' in preprocessor expression");
            e->failed = true;
            return r;
        }
        pp::if_token_advance(e);
        return r;
    case lex::LexTokenPlus:
        pp::if_token_advance(e);
        return pp::if_primary_parse(e, live);
    case lex::LexTokenMinus:
        pp::if_token_advance(e);
        r = pp::if_primary_parse(e, live);
        r.v = -r.v;
        return r;
    case lex::LexTokenTilde:
        pp::if_token_advance(e);
        r = pp::if_primary_parse(e, live);
        r.v = ~r.v;
        return r;
    case lex::LexTokenExclamation:
        pp::if_token_advance(e);
        r = pp::if_primary_parse(e, live);
        r.v = !r.v;
        r.u = false;
        return r;
    case lex::LexTokenIdentifier:
        if (e->lookahead.id == cc::KW_defined) {
            pp::Ptok n{};
            bool paren = false;

            if (pp::location_is_object_macro(p, e->lookahead.loc))
                [[unlikely]] {
                diag::Info d = {.what = "warning",
                                .loc = e->lookahead.loc,
                                .r = nullptr,
                                .nr = 0,
                                .fx = nullptr,
                                .nfx = 0,
                                .ms = "defined",
                                .mlen = 7};

                diag::warning_report(&p->diagnostics, "expansion-to-defined",
                                     true, nullptr, &d,
                                     "macro expansion producing 'defined' has "
                                     "undefined behavior");
            }

            pp::token_raw_next(p, &n);
            paren = n.kind == lex::LexTokenLeftParen;
            if (paren)
                pp::token_raw_next(p, &n);
            if (n.kind != lex::LexTokenIdentifier) {
                diag::report_at(&p->diagnostics, n.loc, "error",
                                "macro name must be an identifier");
                e->failed = true;
                return r;
            }
            if (pp::alternative_token_macro_name(p, n.id, n.loc)) {
                e->failed = true;
                return r;
            }
            /* (one that `||`, `&&` or `?:` leaves out decides nothing: no
               read a unit has to have too) */
            if (live || !p->prefix)
                r.v = pp::macro_is_defined(p, n.id);
            if (paren) {
                pp::token_raw_next(p, &n);
                if (n.kind != lex::LexTokenRightParen) {
                    diag::report_at(&p->diagnostics, n.loc, "error",
                                    "missing ')' after 'defined'");
                    e->failed = true;
                }
            }
            pp::if_token_advance(e);
            return r;
        }
        if ((p->options->c23 || p->options->cxx) &&
            e->lookahead.id == cc::KW_true)
            r.v = 1; /* C23 and C++: true is 1 in #if (false is 0 anyway) */
        {
            uint32_t id = e->lookahead.id, loc = e->lookahead.loc;

            pp::if_token_advance(e); /* an identifier that is not a macro: 0 */
            if (p->options->c23 &&
                e->lookahead.kind == lex::LexTokenCharacter &&
                e->lookahead.loc == loc + 2 && port::intern_ents[id].len == 2 &&
                !memcmp(port::intern_ents[id].s, "u8", 2)) {
                /* C23 u8'a' (the lexer's C17 tokens u8 and 'a') */
                e->lookahead.kind = lex::LexTokenUtf8Character;
                r = pp::character_constant_parse(p, &e->lookahead);
                pp::if_token_advance(e);
                return r;
            }
            /* (C17: true and false are identifiers like any other) */
            bool boolean = (p->options->c23 || p->options->cxx) &&
                           (id == cc::KW_true || id == cc::KW_false);

            if (live && !boolean &&
                pp::warning_is_possible(p, pp::PpWarningUndef)) [[unlikely]]
                pp::undefined_identifier_report(p, id, loc);
            if (e->lookahead.kind == lex::LexTokenLeftParen && !e->failed) {
                diag::report_at(&p->diagnostics, loc, "error",
                                "function-like macro '%.*s' is not defined",
                                (int)port::intern_ents[id].len,
                                port::intern_ents[id].s);
                e->failed = true;
            }
        }
        return r;
    default:
        if (!e->failed) {
            if (e->lookahead.kind == lex::LexTokenEof)
                diag::report_at(&p->diagnostics, e->previous_location + 1,
                                "error", "expected value in expression");
            else
                diag::report_at(&p->diagnostics, e->lookahead.loc, "error",
                                "invalid token at start of a preprocessor "
                                "expression");
        }
        e->failed = true;
        return r;
    }
}

static int if_operator_precedence(int k)
{
    switch (k) {
    case lex::LexTokenStar:
    case lex::LexTokenSlash:
    case lex::LexTokenPercent:
        return 10;
    case lex::LexTokenPlus:
    case lex::LexTokenMinus:
        return 9;
    case lex::LexTokenLessLess:
    case lex::LexTokenGreaterGreater:
        return 8;
    case lex::LexTokenLess:
    case lex::LexTokenGreater:
    case lex::LexTokenLessEqual:
    case lex::LexTokenGreaterEqual:
        return 7;
    case lex::LexTokenEqualEqual:
    case lex::LexTokenExclamationEqual:
        return 6;
    case lex::LexTokenAmpersand:
        return 5;
    case lex::LexTokenCaret:
        return 4;
    case lex::LexTokenPipe:
        return 3;
    case lex::LexTokenAmpersandAmpersand:
        return 2;
    case lex::LexTokenPipePipe:
        return 1;
    }
    return 0;
}

static pp::IfValue if_binary_parse(pp::IfEvaluation *e, int minp, bool live)
{
    pp::IfValue l = pp::if_primary_parse(e, live);

    for (;;) {
        int op = e->lookahead.kind, pr = pp::if_operator_precedence(op);
        pp::IfValue r{};
        bool u = false;

        if (!pr || pr < minp || e->failed)
            return l;
        uint32_t at = e->lookahead.loc; /* the operator's */

        pp::if_token_advance(e);
        if (op == lex::LexTokenAmpersandAmpersand) {
            r = pp::if_binary_parse(e, pr + 1, live && l.v);
            l.v = l.v && r.v;
            l.u = false;
            continue;
        }
        if (op == lex::LexTokenPipePipe) {
            r = pp::if_binary_parse(e, pr + 1, live && !l.v);
            l.v = l.v || r.v;
            l.u = false;
            continue;
        }
        r = pp::if_binary_parse(e, pr + 1, live);
        u = l.u || r.u;
        switch (op) {
        case lex::LexTokenStar:
            l.v = l.v * r.v;
            break;
        case lex::LexTokenSlash:
        case lex::LexTokenPercent:
            if (!r.v) {
                if (live) {
                    diag::report_at(
                        &e->p->diagnostics, at, "error",
                        "division by zero in preprocessor expression");
                    e->failed = true;
                }
                l.v = 0;
                break;
            }
            if (u) {
                if (op == lex::LexTokenSlash) {
                    l.v = l.v / r.v;
                } else {
                    l.v = l.v % r.v;
                }
            } else if (static_cast<int64_t>(r.v) == -1) {
                if (op == lex::LexTokenSlash) {
                    l.v = -l.v;
                } else {
                    l.v = 0;
                }
            } else {
                if (op == lex::LexTokenSlash) {
                    l.v = static_cast<uint64_t>(static_cast<int64_t>(l.v) /
                                                static_cast<int64_t>(r.v));
                } else {
                    l.v = static_cast<uint64_t>(static_cast<int64_t>(l.v) %
                                                static_cast<int64_t>(r.v));
                }
            }
            break;
        case lex::LexTokenPlus:
            l.v = l.v + r.v;
            break;
        case lex::LexTokenMinus:
            l.v = l.v - r.v;
            break;
        case lex::LexTokenLessLess: {
            if (r.v >= 64) {
                l.v = 0;
            } else {
                l.v = l.v << r.v;
            }
        }
            u = l.u;
            break;
        case lex::LexTokenGreaterGreater:
            if (r.v >= 64) {
                if (l.u || static_cast<int64_t>(l.v) >= 0) {
                    l.v = 0;
                } else {
                    l.v = ~0ull;
                }
            } else {
                if (l.u) {
                    l.v = l.v >> r.v;
                } else {
                    l.v =
                        static_cast<uint64_t>(static_cast<int64_t>(l.v) >> r.v);
                }
            }
            u = l.u;
            break;
        case lex::LexTokenLess: {
            if (u) {
                l.v = l.v < r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) < static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LexTokenGreater: {
            if (u) {
                l.v = l.v > r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) > static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LexTokenLessEqual: {
            if (u) {
                l.v = l.v <= r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) <= static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LexTokenGreaterEqual: {
            if (u) {
                l.v = l.v >= r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) >= static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LexTokenEqualEqual:
            l.v = l.v == r.v;
            u = false;
            break;
        case lex::LexTokenExclamationEqual:
            l.v = l.v != r.v;
            u = false;
            break;
        case lex::LexTokenAmpersand:
            l.v &= r.v;
            break;
        case lex::LexTokenCaret:
            l.v ^= r.v;
            break;
        case lex::LexTokenPipe:
            l.v |= r.v;
            break;
        }
        l.u = u;
    }
}

static pp::IfValue if_conditional_parse(pp::IfEvaluation *e, bool live)
{
    pp::IfValue c = pp::if_binary_parse(e, 1, live), a{}, b{};

    if (e->lookahead.kind != lex::LexTokenQuestion || e->failed)
        return c;
    pp::if_token_advance(e);
    a = pp::if_comma_parse(e, live && c.v);
    if (e->lookahead.kind != lex::LexTokenColon) {
        if (!e->failed)
            diag::report_at(&e->p->diagnostics, e->loc, "error",
                            "expected ':' in preprocessor expression");
        e->failed = true;
        return a;
    }
    pp::if_token_advance(e);
    b = pp::if_conditional_parse(e, live && !c.v);
    a = c.v ? a : b;
    a.u = a.u || b.u;
    return a;
}

static pp::IfValue if_comma_parse(pp::IfEvaluation *e, bool live)
{
    pp::IfValue r = pp::if_conditional_parse(e, live);

    while (e->lookahead.kind == lex::LexTokenComma && !e->failed) {
        pp::if_token_advance(e);
        r = pp::if_conditional_parse(e, live);
    }
    return r;
}

/* what is left behind an expression is an error */
static void if_end_check(pp::IfEvaluation *e)
{
    pp::Context *p = e->p;

    if (e->failed || e->lookahead.kind == lex::LexTokenEof)
        return;
    /* clang: at the token, the operand before it underlined */
    diag::Span sp = {.b = e->primary_first,
                     .e = pp::token_end_find(p, e->primary_last)};
    diag::Info d2 = {.what = "error",
                     .loc = e->lookahead.loc,
                     .r = &sp,
                     .nr = e->primary_first &&
                           e->primary_last >= e->primary_first,
                     .fx = nullptr,
                     .nfx = 0,
                     .ms = nullptr,
                     .mlen = 0};
    char *tmp = VALLOCA(char, e->lookahead.len + 1);
    size_t ml = 0;

    if (e->lookahead.flags &
        pp::PpTokenFlagFromMacro) /* (the note at the macro's body token) */
        d2.ms = pp::token_spell(&e->lookahead, tmp, &ml),
        d2.mlen = static_cast<uint32_t>(ml);

    diag::report_extended(&p->diagnostics, &d2,
                          "token is not a valid binary operator in a "
                          "preprocessor subexpression");
    e->failed = true;
}

/* evaluate tokens [b, e) of fc's current file as an #if expression */
bool if_evaluate(pp::Context *p, const pp::PpContext *fc, uint32_t b,
                 uint32_t e)
{
    int d = p->context_depth;
    uint32_t selected = 0;
    if (b > 0) {
        selected = b - 1;
    } else {
        selected = 0;
    }
    pp::IfEvaluation evaluation = {
        .p = p, .loc = fc->location + fc->lexed_tokens[selected].off};
    pp::IfValue r{};

    if (b >= e) {
        diag::report_at(&p->diagnostics, evaluation.loc, "error",
                        "#if with no expression");
        return false;
    }
    pp::context_directive_line_push(p, fc, b, e);
    p->in_directive++;
    pp::if_token_advance(&evaluation);
    /* C++: a constant-expression has no comma operator at its top */
    if (p->options->cxx)
        r = pp::if_conditional_parse(&evaluation, true);
    else
        r = pp::if_comma_parse(&evaluation, true);
    p->in_directive--;
    if (!evaluation.failed && p->options->cxx &&
        evaluation.lookahead.kind == lex::LexTokenComma) {
        diag::report_at(&p->diagnostics, evaluation.lookahead.loc, "error",
                        "expected end of line in preprocessor expression");
        evaluation.failed = true;
    }
    pp::if_end_check(&evaluation);
    pp::context_pop_to(p, d);
    /* a condition that is not an expression is false, as clang's */
    return !evaluation.failed && r.v != 0;
}

/* a constant expression of already expanded tokens (#embed's limit()): false if not one,
   with an error; *negative: its value is below 0 */
bool if_tokens_evaluate(pp::Context *p, const pp::Ptok *t, uint32_t n,
                        uint64_t *v, bool *negative)
{
    int d = p->context_depth;
    uint32_t selected = 0;
    if (n) {
        selected = t[0].loc;
    } else {
        selected = 0;
    }
    pp::IfEvaluation evaluation = {.p = p, .loc = selected};
    pp::IfValue r{};

    if (!n)
        return false;
    pp::context_tokens_push(p, t, n, 0, 0, 1);
    p->in_directive++;
    pp::if_token_advance(&evaluation);
    r = pp::if_conditional_parse(&evaluation, true);
    p->in_directive--;
    if (!evaluation.failed && evaluation.lookahead.kind == lex::LexTokenComma) {
        diag::report_at(&p->diagnostics, evaluation.lookahead.loc, "error",
                        "expected ')'");
        evaluation.failed = true;
    }
    pp::if_end_check(&evaluation);
    pp::context_pop_to(p, d);
    *v = r.v;
    *negative = !r.u && static_cast<int64_t>(r.v) < 0;
    return !evaluation.failed;
}

} // namespace pp

} // extern "C++"
