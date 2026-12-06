/* vcc preprocessor: #if expressions */
#include "pp-internal.h"

namespace pp
{

VPRIV pp::IfValue number_parse(pp::Context *p, const pp::ptok *t)
{
    char tmp[t->len + 1];
    size_t n, i = 0;
    const char *s = pp::token_spell(t, tmp, &n);
    unsigned base = 10;
    uint64_t v = 0;
    bool over = false, u = false;
    pp::IfValue r;

    if (n > 1 && s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
        base = 16;
        i = 2;
    } else if (n > 1 && s[0] == '0' && (s[1] == 'b' || s[1] == 'B')) {
        base = 2;
        i = 2;
    } else if (s[0] == '0') {
        base = 8;
    }
    for (; i < n; i++) {
        unsigned d;
        char c = s[i];

        if (c == '\'')
            continue;
        if (c >= '0' && c <= '9')
            d = static_cast<unsigned>(c - '0');
        else if (base == 16 && c >= 'a' && c <= 'f')
            d = static_cast<unsigned>(c - 'a' + 10);
        else if (base == 16 && c >= 'A' && c <= 'F')
            d = static_cast<unsigned>(c - 'A' + 10);
        else
            break;
        if (d >= base)
            break;
        if (v > (UINT64_MAX - d) / base)
            over = true;
        v = v * base + d;
    }
    for (; i < n; i++) {
        char c = s[i];

        if (c == 'u' || c == 'U')
            u = true;
        else if (c != 'l' && c != 'L') {
            PP_ERROR(
                p, t->loc,
                "invalid integer constant '%.*s' in preprocessor expression",
                (int)n, s);
            break;
        }
    }
    if (over)
        PP_ERROR(p, t->loc, "integer literal is too large");
    r.v = v;
    r.u = u || v > INT64_MAX;
    return r;
}

static pp::IfValue character_constant_parse(pp::Context *p, const pp::ptok *t)
{
    char tmp[t->len + 1];
    size_t n;
    const char *s = pp::token_spell(t, tmp, &n), *e;
    uint64_t v = 0;
    unsigned cnt = 0;
    bool narrow = t->kind == lex::LEX_TOKEN_CHARACTER ||
                  t->kind == lex::LEX_TOKEN_UTF8_CHARACTER;
    pp::IfValue r;

    while (*s != '\'') {
        s++;
        n--;
    }
    e = s + n - 1;
    for (s++; s < e; cnt++) {
        uint64_t c;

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
                        static_cast<unsigned>(*s <= '9' ? *s - '0'
                                                        : (*s | 32) - 'a' + 10);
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
    if (cnt > 1 && t->kind == lex::LEX_TOKEN_CHARACTER) {
        pp::diag_span sp;
        pp::diag_info d = {.what = "warning",
                           .loc = t->loc,
                           .r = &sp,
                           .nr = 0,
                           .fx = nullptr,
                           .nfx = 0,
                           .ms = nullptr,
                           .mlen = 0};

        if (cnt != 4) /* (4: -Wfour-char-constants, off) */
            pp::diag_warning_report(p, "multichar", true, nullptr, &d,
                                    "multi-character character constant");
        if (cnt > 4)
            pp::diag_report(p, t->loc, "warning",
                            "character constant too long for its type");
    }
    if (narrow && cnt == 1 && t->kind == lex::LEX_TOKEN_CHARACTER &&
        !p->options->unsigned_char)
        v = static_cast<uint64_t>(static_cast<int64_t>(static_cast<int8_t>(v)));
    else if (narrow && cnt > 1)
        v = static_cast<uint64_t>(
            static_cast<int64_t>(static_cast<int32_t>(v)));
    r.v = v;
    r.u = false;
    return r;
}

struct IfEvaluation {
    pp::Context *p;
    pp::ptok lookahead; /* lookahead */
    uint32_t loc;
    uint32_t previous_location; /* the last token consumed */
    uint32_t primary_first,
        primary_last; /* the last primary expression: first and last token */
    bool failed;
};

static void if_token_advance(pp::IfEvaluation *e)
{
    e->previous_location = e->lookahead.loc;
    pp::token_expanded_next(e->p, &e->lookahead);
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

    if (port::stack_guard_low())
        PP_FATAL(p, e->lookahead.loc, "#if expression nested too deeply");
    switch (e->lookahead.kind) {
    case lex::LEX_TOKEN_NUMBER:
        r = pp::number_parse(p, &e->lookahead);
        pp::if_token_advance(e);
        return r;
    case lex::LEX_TOKEN_CHARACTER:
    case lex::LEX_TOKEN_WIDE_CHARACTER:
    case lex::LEX_TOKEN_UTF8_CHARACTER:
    case lex::LEX_TOKEN_UTF16_CHARACTER:
    case lex::LEX_TOKEN_UTF32_CHARACTER:
        r = pp::character_constant_parse(p, &e->lookahead);
        pp::if_token_advance(e);
        return r;
    case lex::LEX_TOKEN_LEFT_PAREN:
        pp::if_token_advance(e);
        r = pp::if_comma_parse(e, live);
        if (e->lookahead.kind != lex::LEX_TOKEN_RIGHT_PAREN) {
            if (!e->failed)
                PP_ERROR(p, e->loc, "expected ')' in preprocessor expression");
            e->failed = true;
            return r;
        }
        pp::if_token_advance(e);
        return r;
    case lex::LEX_TOKEN_PLUS:
        pp::if_token_advance(e);
        return pp::if_primary_parse(e, live);
    case lex::LEX_TOKEN_MINUS:
        pp::if_token_advance(e);
        r = pp::if_primary_parse(e, live);
        r.v = -r.v;
        return r;
    case lex::LEX_TOKEN_TILDE:
        pp::if_token_advance(e);
        r = pp::if_primary_parse(e, live);
        r.v = ~r.v;
        return r;
    case lex::LEX_TOKEN_EXCLAMATION:
        pp::if_token_advance(e);
        r = pp::if_primary_parse(e, live);
        r.v = !r.v;
        r.u = false;
        return r;
    case lex::LEX_TOKEN_IDENTIFIER:
        if (e->lookahead.id == cc::KW_defined) {
            pp::ptok n;
            bool paren;

            if (pp::location_is_object_macro(p, e->lookahead.loc))
                [[unlikely]] {
                pp::diag_info d = {.what = "warning",
                                   .loc = e->lookahead.loc,
                                   .r = nullptr,
                                   .nr = 0,
                                   .fx = nullptr,
                                   .nfx = 0,
                                   .ms = "defined",
                                   .mlen = 7};

                pp::diag_warning_report(
                    p, "expansion-to-defined", true, nullptr, &d,
                    "macro expansion producing 'defined' has "
                    "undefined behavior");
            }

            pp::token_raw_next(p, &n);
            paren = n.kind == lex::LEX_TOKEN_LEFT_PAREN;
            if (paren)
                pp::token_raw_next(p, &n);
            if (n.kind != lex::LEX_TOKEN_IDENTIFIER) {
                PP_ERROR(p, e->loc, "macro name must be an identifier");
                e->failed = true;
                return r;
            }
            r.v = pp::macro_is_defined(p, n.id);
            if (paren) {
                pp::token_raw_next(p, &n);
                if (n.kind != lex::LEX_TOKEN_RIGHT_PAREN) {
                    PP_ERROR(p, e->loc, "missing ')' after 'defined'");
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
                e->lookahead.kind == lex::LEX_TOKEN_CHARACTER &&
                e->lookahead.loc == loc + 2 &&
                common::intern_ents[id].len == 2 &&
                !memcmp(common::intern_ents[id].s, "u8", 2)) {
                /* C23 u8'a' (the lexer's C17 tokens u8 and 'a') */
                e->lookahead.kind = lex::LEX_TOKEN_UTF8_CHARACTER;
                r = pp::character_constant_parse(p, &e->lookahead);
                pp::if_token_advance(e);
                return r;
            }
            if (e->lookahead.kind == lex::LEX_TOKEN_LEFT_PAREN && !e->failed) {
                PP_ERROR(p, loc, "function-like macro '%.*s' is not defined",
                         (int)common::intern_ents[id].len,
                         common::intern_ents[id].s);
                e->failed = true;
            }
        }
        return r;
    default:
        if (!e->failed)
            PP_ERROR(p, e->loc,
                     "invalid token at start of a preprocessor expression");
        e->failed = true;
        return r;
    }
}

static int if_operator_precedence(int k)
{
    switch (k) {
    case lex::LEX_TOKEN_STAR:
    case lex::LEX_TOKEN_SLASH:
    case lex::LEX_TOKEN_PERCENT:
        return 10;
    case lex::LEX_TOKEN_PLUS:
    case lex::LEX_TOKEN_MINUS:
        return 9;
    case lex::LEX_TOKEN_LESS_LESS:
    case lex::LEX_TOKEN_GREATER_GREATER:
        return 8;
    case lex::LEX_TOKEN_LESS:
    case lex::LEX_TOKEN_GREATER:
    case lex::LEX_TOKEN_LESS_EQUAL:
    case lex::LEX_TOKEN_GREATER_EQUAL:
        return 7;
    case lex::LEX_TOKEN_EQUAL_EQUAL:
    case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
        return 6;
    case lex::LEX_TOKEN_AMPERSAND:
        return 5;
    case lex::LEX_TOKEN_CARET:
        return 4;
    case lex::LEX_TOKEN_PIPE:
        return 3;
    case lex::LEX_TOKEN_AMPERSAND_AMPERSAND:
        return 2;
    case lex::LEX_TOKEN_PIPE_PIPE:
        return 1;
    }
    return 0;
}

static pp::IfValue if_binary_parse(pp::IfEvaluation *e, int minp, bool live)
{
    pp::IfValue l = pp::if_primary_parse(e, live);

    for (;;) {
        int op = e->lookahead.kind, pr = pp::if_operator_precedence(op);
        pp::IfValue r;
        bool u;

        if (!pr || pr < minp || e->failed)
            return l;
        pp::if_token_advance(e);
        if (op == lex::LEX_TOKEN_AMPERSAND_AMPERSAND) {
            r = pp::if_binary_parse(e, pr + 1, live && l.v);
            l.v = l.v && r.v;
            l.u = false;
            continue;
        }
        if (op == lex::LEX_TOKEN_PIPE_PIPE) {
            r = pp::if_binary_parse(e, pr + 1, live && !l.v);
            l.v = l.v || r.v;
            l.u = false;
            continue;
        }
        r = pp::if_binary_parse(e, pr + 1, live);
        u = l.u || r.u;
        switch (op) {
        case lex::LEX_TOKEN_STAR:
            l.v = l.v * r.v;
            break;
        case lex::LEX_TOKEN_SLASH:
        case lex::LEX_TOKEN_PERCENT:
            if (!r.v) {
                if (live) {
                    PP_ERROR(e->p, e->loc,
                             "division by zero in preprocessor expression");
                    e->failed = true;
                }
                l.v = 0;
                break;
            }
            if (u) {
                if (op == lex::LEX_TOKEN_SLASH) {
                    l.v = l.v / r.v;
                } else {
                    l.v = l.v % r.v;
                }
            } else if (static_cast<int64_t>(r.v) == -1) {
                if (op == lex::LEX_TOKEN_SLASH) {
                    l.v = -l.v;
                } else {
                    l.v = 0;
                }
            } else {
                if (op == lex::LEX_TOKEN_SLASH) {
                    l.v = static_cast<uint64_t>(static_cast<int64_t>(l.v) /
                                                static_cast<int64_t>(r.v));
                } else {
                    l.v = static_cast<uint64_t>(static_cast<int64_t>(l.v) %
                                                static_cast<int64_t>(r.v));
                }
            }
            break;
        case lex::LEX_TOKEN_PLUS:
            l.v = l.v + r.v;
            break;
        case lex::LEX_TOKEN_MINUS:
            l.v = l.v - r.v;
            break;
        case lex::LEX_TOKEN_LESS_LESS: {
            if (r.v >= 64) {
                l.v = 0;
            } else {
                l.v = l.v << r.v;
            }
        }
            u = l.u;
            break;
        case lex::LEX_TOKEN_GREATER_GREATER:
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
        case lex::LEX_TOKEN_LESS: {
            if (u) {
                l.v = l.v < r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) < static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LEX_TOKEN_GREATER: {
            if (u) {
                l.v = l.v > r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) > static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LEX_TOKEN_LESS_EQUAL: {
            if (u) {
                l.v = l.v <= r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) <= static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LEX_TOKEN_GREATER_EQUAL: {
            if (u) {
                l.v = l.v >= r.v;
            } else {
                l.v = static_cast<int64_t>(l.v) >= static_cast<int64_t>(r.v);
            }
        }
            u = false;
            break;
        case lex::LEX_TOKEN_EQUAL_EQUAL:
            l.v = l.v == r.v;
            u = false;
            break;
        case lex::LEX_TOKEN_EXCLAMATION_EQUAL:
            l.v = l.v != r.v;
            u = false;
            break;
        case lex::LEX_TOKEN_AMPERSAND:
            l.v &= r.v;
            break;
        case lex::LEX_TOKEN_CARET:
            l.v ^= r.v;
            break;
        case lex::LEX_TOKEN_PIPE:
            l.v |= r.v;
            break;
        }
        l.u = u;
    }
}

static pp::IfValue if_conditional_parse(pp::IfEvaluation *e, bool live)
{
    pp::IfValue c = pp::if_binary_parse(e, 1, live), a, b;

    if (e->lookahead.kind != lex::LEX_TOKEN_QUESTION || e->failed)
        return c;
    pp::if_token_advance(e);
    a = pp::if_comma_parse(e, live && c.v);
    if (e->lookahead.kind != lex::LEX_TOKEN_COLON) {
        if (!e->failed)
            PP_ERROR(e->p, e->loc, "expected ':' in preprocessor expression");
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

    while (e->lookahead.kind == lex::LEX_TOKEN_COMMA && !e->failed) {
        pp::if_token_advance(e);
        r = pp::if_conditional_parse(e, live);
    }
    return r;
}

/* evaluate tokens [b, e) of fc's current file as an #if expression */
VPRIV bool if_evaluate(pp::Context *p, const pp::pp_context *fc, uint32_t b,
                       uint32_t e)
{
    int d = p->context_depth;
    uint32_t selected;
    if (b > 0) {
        selected = b - 1;
    } else {
        selected = 0;
    }
    pp::IfEvaluation E = {.p = p,
                          .loc = fc->location + fc->lexed_tokens[selected].off};
    pp::IfValue r;

    if (b >= e) {
        PP_ERROR(p, E.loc, "#if with no expression");
        return false;
    }
    pp::context_directive_line_push(p, fc, b, e);
    p->in_directive++;
    pp::if_token_advance(&E);
    r = pp::if_comma_parse(&E, true);
    p->in_directive--;
    if (!E.failed && E.lookahead.kind != lex::LEX_TOKEN_EOF) {
        /* clang: at the token, the operand before it underlined */
        pp::diag_span sp = {.b = E.primary_first,
                            .e = pp::token_end_find(p, E.primary_last)};
        pp::diag_info d2 = {.what = "error",
                            .loc = E.lookahead.loc,
                            .r = &sp,
                            .nr = E.primary_first &&
                                  E.primary_last >= E.primary_first,
                            .fx = nullptr,
                            .nfx = 0,
                            .ms = nullptr,
                            .mlen = 0};
        char tmp[E.lookahead.len + 1];
        size_t ml;

        if (E.lookahead.flags &
            pp::PP_TOKEN_FLAG_FROM_MACRO) /* (the note at the macro's body token) */
            d2.ms = pp::token_spell(&E.lookahead, tmp, &ml),
            d2.mlen = static_cast<uint32_t>(ml);

        pp::diag_report_extended(p, &d2,
                                 "token is not a valid binary operator in a "
                                 "preprocessor subexpression");
    }
    pp::context_pop_to(p, d);
    return r.v != 0;
}

/* a constant expression of already expanded tokens (#embed's limit()): false if not one */
VPRIV bool if_tokens_evaluate(pp::Context *p, const pp::ptok *t, uint32_t n,
                              uint64_t *v)
{
    int d = p->context_depth;
    uint32_t selected;
    if (n) {
        selected = t[0].loc;
    } else {
        selected = 0;
    }
    pp::IfEvaluation E = {.p = p, .loc = selected};
    pp::IfValue r;

    if (!n)
        return false;
    pp::context_tokens_push(p, t, n, 0, 0, 1);
    p->in_directive++;
    pp::if_token_advance(&E);
    r = pp::if_comma_parse(&E, true);
    p->in_directive--;
    if (E.lookahead.kind != lex::LEX_TOKEN_EOF)
        E.failed = true;
    pp::context_pop_to(p, d);
    *v = static_cast<uint64_t>(r.v);
    return !E.failed;
}

} // namespace pp
