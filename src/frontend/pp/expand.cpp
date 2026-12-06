/* vcc preprocessor: macro expansion: arguments, stringizing, token pasting, substitution */
#include <array>
#include "pp-internal.h"
#include <ctype.h>

namespace pp
{

/* ---------------- arguments ---------------- */

struct MacroArguments {
    const pp::ptok *tokens;
    uint32_t *starts, *lengths;   /* per parameter: start, length in tok */
    const pp::ptok **preexpanded; /* pre-expanded, lazily */
    uint32_t *preexpanded_lengths;
    uint8_t *preexpanded_state; /* 0: not computed, 1: done */
    size_t base;                /* tok is sv + base */
    bool
        variadic_elided; /* the variadic argument was left out (clang's isVarargsElidedUse) */
};

/* "macro 'X' defined here": the #define's name, found from the body's file (errors only) */
VPRIV void macro_note_at(pp::Context *p, const pp::Macro *m, uint32_t before,
                         const char *msg)
{
    uint32_t loc = 0, len = 0;
    const char *src = nullptr;

    /* the last "#define NAME" seen (a redefinition replaces the earlier one) */
    for (uint32_t i = 0; i < p->file_count; i++) {
        const lex::File *f = p->files[i].lex_file;
        const lex::Token *q;

        if (!f || !f->tok)
            continue;
        q = f->tok;
        for (uint32_t k = 2; k < f->ntok; k++)
            if (q[k].kind == lex::LEX_TOKEN_IDENTIFIER && q[k].id == m->name &&
                q[k - 1].id == cc::KW_define &&
                q[k - 2].kind == lex::LEX_TOKEN_HASH &&
                (q[k - 2].flags & lex::LEX_TOKEN_FLAG_LINE_START) &&
                p->files[i].location_base + q[k].off < before)
                loc = p->files[i].location_base + q[k].off, len = q[k].len,
                src = f->src + q[k].off;
    }
    if (src) {
        pp::diag_info d = {.what = "note",
                           .loc = loc,
                           .r = nullptr,
                           .nr = 0,
                           .fx = nullptr,
                           .nfx = 0,
                           .ms = nullptr,
                           .mlen = 0};

        pp::diag_report_extended(p, &d, msg, static_cast<int>(len), src);
    }
}

static void macro_note(pp::Context *p, const pp::Macro *m)
{
    pp::macro_note_at(p, m, UINT32_MAX, "macro '%.*s' defined here");
}

static bool macro_arguments_collect_inner(pp::Context *p, const pp::Macro *m,
                                          const pp::ptok *name,
                                          pp::MacroArguments *a, pp::ptok *rp)
{
    uint32_t np = m->parameter_count, slots = np ? np : 1, k = 0, depth = 0,
             end;
    size_t base = p->scratch_token_count;
    bool va = m->flags & pp::PP_MACRO_FLAG_VARIADIC;
    const pp::ptok *tok;
    pp::ptok t;

    a->variadic_elided = false;
    /* pre, then st, ln, preln, then prest: one allocation */
    {
        char *b = static_cast<char *>(common::arena_alloc(
            &p->temporary_region,
            slots * (sizeof(*a->preexpanded) + 3 * sizeof(uint32_t) + 1)));

        a->preexpanded = reinterpret_cast<const pp::ptok **>(b);
        a->starts =
            reinterpret_cast<uint32_t *>(b + slots * sizeof(*a->preexpanded));
        a->lengths = a->starts + slots;
        a->preexpanded_lengths = a->lengths + slots;
        a->preexpanded_state =
            reinterpret_cast<uint8_t *>(a->preexpanded_lengths + slots);
    }
    pp::token_raw_next(p, &t); /* '(' */
    a->starts[0] = 0;
    /*
	 * The whole invocation in the top expansion context (nested macros):
	 * the arguments are slices of its tokens, which outlive the expansion
	 * (tmp) and are not written; nothing is copied.
	 */
    {
        pp::pp_context *c = &p->contexts[p->context_depth - 1];

        if (c->type == pp::PP_CONTEXT_TOKENS &&
            !(c->first_flags | p->owed_spacing)) {
            const pp::ptok *pt = c->tokens + c->index;
            uint32_t e = c->count - c->index;

            for (uint32_t i = 0; i < e; i++) {
                uint8_t kd = pt[i].kind;

                if (kd == lex::LEX_TOKEN_LEFT_PAREN) {
                    depth++;
                } else if (kd == lex::LEX_TOKEN_RIGHT_PAREN) {
                    if (depth) {
                        depth--;
                        continue;
                    }
                    c->index += i + 1;
                    *rp = pt[i];
                    tok = pt;
                    end = i;
                    goto done;
                } else if (kd == lex::LEX_TOKEN_COMMA && !depth &&
                           !(va && k + 1 >= np)) {
                    if (k + 1 >= slots) {
                        k++; /* too many: counted, reported below */
                        continue;
                    }
                    a->lengths[k] = i - a->starts[k];
                    a->starts[++k] = i + 1;
                }
            }
            k = depth = 0; /* not all there: collect into sv */
        }
    }
    for (;;) {
        pp::pp_context *c = &p->contexts[p->context_depth - 1];

        /* runs of plain tokens straight into sv */
        if ((c->index < c->count && !(c->first_flags | p->owed_spacing)) &&
            c->type != pp::PP_CONTEXT_SERVED) [[likely]] {
            bool stop_comma = !(va && k + 1 >= np);
            uint32_t i = c->index, e = c->count;

            if (c->type == pp::PP_CONTEXT_TOKENS) {
                const pp::ptok *pt = c->tokens;
                pp::ptok *w = p->scratch_tokens + p->scratch_token_count;

                /* (no room for the rest of the context: token by token below) */
                if (p->scratch_token_count + (e - i) > PP_SCRATCH_TOKENS_MAX)
                    [[unlikely]]
                    e = i;
                for (; i < e; i++) {
                    uint8_t kd = pt[i].kind;

                    if (kd == lex::LEX_TOKEN_LEFT_PAREN) {
                        depth++;
                    } else if (kd == lex::LEX_TOKEN_RIGHT_PAREN) {
                        if (!depth)
                            break;
                        depth--;
                    } else if (kd == lex::LEX_TOKEN_COMMA && !depth &&
                               stop_comma) {
                        break;
                    }
                    *w++ = pt[i];
                }
                p->scratch_token_count =
                    static_cast<size_t>(w - p->scratch_tokens);
                e = c->count;
            } else {
                const lex::Token *vt = c->lexed_tokens;
                bool file = c->type == pp::PP_CONTEXT_FILE;
                uint32_t loc = c->location,
                         offloc = file || c->location_per_token;

                for (; i < e; i++) {
                    const lex::Token *v = &vt[i];
                    uint8_t kd = v->kind;

                    if (kd == lex::LEX_TOKEN_LEFT_PAREN) {
                        depth++;
                    } else if (kd == lex::LEX_TOKEN_RIGHT_PAREN) {
                        if (!depth)
                            break;
                        depth--;
                    } else if (kd == lex::LEX_TOKEN_COMMA && !depth &&
                               stop_comma) {
                        break;
                    } else if (file &&
                               (v->flags & lex::LEX_TOKEN_FLAG_LINE_START) &&
                               kd == lex::LEX_TOKEN_HASH) {
                        break;
                    }
                    if (p->scratch_token_count == PP_SCRATCH_TOKENS_MAX)
                        [[unlikely]] {
                        PP_FATAL(p, 0, "macro expansion too large");
                    }
                    pp::token_fill_from_lexer(
                        &p->scratch_tokens[p->scratch_token_count++], v,
                        c->source, offloc ? loc + v->off : loc);
                }
            }
            c->index = i;
            if (i == e)
                continue;
        }
        pp::token_raw_fast_next(p, &t);
        if (t.kind == lex::LEX_TOKEN_EOF) [[unlikely]] {
            PP_ERROR(p, name->loc,
                     "unterminated function-like macro invocation");
            p->scratch_token_count = base;
            *rp =
                t; /* the end of the file: clang drops the invocation, its name too */
            return false;
        }
        if (t.kind == lex::LEX_TOKEN_LEFT_PAREN) {
            depth++;
        } else if (t.kind == lex::LEX_TOKEN_RIGHT_PAREN) {
            if (!depth)
                break;
            depth--;
        } else if (t.kind == lex::LEX_TOKEN_COMMA && !depth &&
                   !(va && k + 1 >= np)) {
            if (k + 1 >= slots) {
                k++;
                continue; /* too many: counted, reported below */
            }
            a->lengths[k] =
                static_cast<uint32_t>(p->scratch_token_count - base) -
                a->starts[k];
            a->starts[++k] =
                static_cast<uint32_t>(p->scratch_token_count - base);
            continue;
        } else if (t.kind == pp::PP_TOKEN_KIND_DIRECTIVE_LINE) [[unlikely]] {
            PP_WARN(p, t.loc, "directive in macro arguments ignored");
            continue;
        }
        pp::scratch_token_push(p, &t);
    }
    *rp = t;
    /* the arguments stay in sv[base, svn) until pp_macro_expand() is done with them */
    tok = p->scratch_tokens + base;
    end = static_cast<uint32_t>(p->scratch_token_count - base);
done:
    if (k >= slots) {
        PP_ERROR(
            p, name->loc,
            "too many arguments provided to function-like macro invocation");
        p->scratch_token_count = base;
        return false;
    }
    a->lengths[k] = end - a->starts[k];
    if (k + 1 < np) {
        if (va && k + 2 == np) {
            /* GNU: the variadic argument left out entirely */
            a->starts[k + 1] = end;
            a->lengths[k + 1] = 0;
            a->variadic_elided = true;
        } else {
            PP_ERROR(
                p, t.loc,
                "too few arguments provided to function-like macro invocation");
            pp::macro_note(p, m);
            p->scratch_token_count = base;
            return false;
        }
    } else if (np == 1 && va && !a->lengths[0]) {
        a->variadic_elided = true; /* F() for F(...): no arguments at all */
    } else if (np == 0 && a->lengths[0]) {
        PP_ERROR(
            p, name->loc,
            "too many arguments provided to function-like macro invocation");
        p->scratch_token_count = base;
        return false;
    }
    if (p->output_text_mode) [[unlikely]]
        for (pp::ptok *q = p->scratch_tokens + base, *qe = q + end; q < qe;
             q++) { /* clang -E prints an argument on its invocation's line */
            if (q->flags &
                lex::
                    LEX_TOKEN_FLAG_LINE_START) /* the line break is no space, the indentation is */
                q->flags = (q->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                         lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                           (pp::token_column(p, q->loc) > 1
                                ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE
                                : 0);
            if ((p->output_text_mode > 1) &&
                (q->flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE) &&
                !(q->flags & pp::PP_TOKEN_FLAG_FROM_MACRO) && q->s[-1] == '/')
                [[unlikely]]
                q->flags &=
                    ~lex::
                        LEX_TOKEN_FLAG_SPACE_BEFORE; /* -C: right after a comment (which is dropped) */
        }
    a->tokens = tok;
    a->base = base;
    memset(a->preexpanded_state, 0, slots);
    return true;
}

/* collect failed: the name stays, as clang's; at the end of the file it is dropped */
static __attribute__((noinline, cold)) int
macro_arguments_collect_fail(pp::ptok *t, const pp::ptok *rp)
{
    if (rp->kind == lex::LEX_TOKEN_EOF)
        *t = *rp;
    return 1;
}

static bool macro_arguments_collect(pp::Context *p, const pp::Macro *m,
                                    const pp::ptok *name, pp::MacroArguments *a,
                                    pp::ptok *rp)
{
    bool r;

    if (!p->collecting_arguments)
        p->collecting_location = name->loc, p->collecting_name = m->name;
    p->collecting_arguments++;
    r = pp::macro_arguments_collect_inner(p, m, name, a, rp);
    p->collecting_arguments--;
    return r;
}

/* clang's MacroArgs::ArgNeedsPreexpansion: any identifier with a macro */
static bool macro_argument_needs_preexpansion(pp::Context *p, const pp::ptok *t,
                                              uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (t[i].kind == lex::LEX_TOKEN_IDENTIFIER &&
            pp::macro_read_token(p, &t[i], 1))
            return true;
    return false;
}

/*
 * keep: the result stays in sv[base, svn) (it is only read, and only until
 * pp_macro_expand() resets svn); else it is copied to tmp (pp_va_opt_expand: sv is in use above)
 */
static __attribute__((noinline)) void
macro_argument_preexpand_run(pp::Context *p, pp::MacroArguments *a, uint32_t k,
                             bool keep, const pp::ptok *at, uint32_t n)
{
    uint8_t pend = p->owed_spacing;
    int d = p->context_depth;
    size_t base = p->scratch_token_count;
    pp::ptok t;

    if (port::stack_guard_low())
        PP_FATAL(p, at->loc, "macro arguments nested too deeply");
    pp::context_tokens_push(p, at, n, 0, 0, 1);
    p->owed_spacing = 0;
    p->argument_preexpansion++;
    for (;;) {
        pp::pp_context *c = &p->contexts[p->context_depth - 1];

        /* runs of tokens that are not macros: as pp_token_expanded_next() returns them, straight into sv */
        if (c->type == pp::PP_CONTEXT_TOKENS && c->index < c->count &&
            !(c->first_flags | p->owed_spacing) && !p->recording.on &&
            (p->scratch_token_count + (c->count - c->index) <=
             PP_SCRATCH_TOKENS_MAX)) [[likely]] {
            const pp::ptok *pt = c->tokens;
            pp::ptok *w = p->scratch_tokens + p->scratch_token_count;
            uint32_t i = c->index, e = c->count;

            for (; i < e; i++) {
                uintptr_t me;

                *w = pt[i];
                if (pt[i].kind == lex::LEX_TOKEN_IDENTIFIER &&
                    !(pt[i].flags & pp::PP_TOKEN_FLAG_NO_EXPAND) &&
                    (me = pp::macro_table_get(p, pt[i].id))) {
                    if (!(me & 1))
                        break; /* a macro: pp_token_expanded_next() */
                    w->flags |= pp::PP_TOKEN_FLAG_NO_EXPAND;
                }
                w++;
            }
            p->scratch_token_count = static_cast<size_t>(w - p->scratch_tokens);
            c->index = i;
        }
        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LEX_TOKEN_EOF)
            break;
        pp::scratch_token_push(p, &t);
    }
    p->argument_preexpansion--;
    pp::context_pop_to(p, d);
    p->owed_spacing = pend;
    if (keep) {
        a->preexpanded[k] = p->scratch_tokens + base;
        a->preexpanded_lengths[k] =
            static_cast<uint32_t>(p->scratch_token_count - base);
    } else {
        a->preexpanded[k] =
            pp::scratch_tokens_take(p, base, &a->preexpanded_lengths[k]);
    }
}

/* most arguments need no pre-expansion: that check inline, the rest in pp_macro_argument_preexpand_run */
static inline void macro_argument_preexpand(pp::Context *p,
                                            pp::MacroArguments *a, uint32_t k,
                                            bool keep)
{
    const pp::ptok *at = a->tokens + a->starts[k];
    uint32_t n = a->lengths[k];

    a->preexpanded_state[k] = 1;
    if (!pp::macro_argument_needs_preexpansion(p, at, n)) {
        a->preexpanded[k] = at;
        a->preexpanded_lengths[k] = n;
        return;
    }
    pp::macro_argument_preexpand_run(p, a, k, keep, at, n);
}

VPRIV bool kind_is_string_literal(int k)
{
    return k >= lex::LEX_TOKEN_CHARACTER && k <= lex::LEX_TOKEN_UTF32_STRING;
}

/* "#x" (clang's MacroArgs::StringifyArgument) */
static void macro_argument_stringify(pp::Context *p, const pp::ptok *t,
                                     uint32_t n, pp::ptok *out)
{
    size_t cap = 3;
    char *b, *w;

    for (uint32_t i = 0; i < n; i++)
        cap += 2 * t[i].len + 1;
    /* __COUNTER__ digit runs, in order: (run, its offset in the result) */
    std::array<uint16_t, 64> runs;
    std::array<uint32_t, 64> roff;
    uint32_t nr = 0;

    b = w = static_cast<char *>(
        common::arena_alloc(&p->temporary_region, cap + 16));
    *w++ = '"';
    for (uint32_t i = 0; i < n; i++) {
        uint16_t rc = t[i].ctr && p->recording.on ? t[i].ctr : 0;

        if (i && (t[i].flags & (lex::LEX_TOKEN_FLAG_SPACE_BEFORE |
                                lex::LEX_TOKEN_FLAG_LINE_START)))
            *w++ = ' ';
        if (pp::kind_is_string_literal(t[i].kind)) {
            char tmp[t[i].len + 1];
            size_t l;
            const char *s = pp::token_spell(&t[i], tmp, &l);

            for (size_t j = 0; j < l; j++) {
                /* digits are never escaped: a run starts where its first digit lands */
                while (rc && p->recording.counter_provenance[rc].offset == j) {
                    if (nr < 64) {
                        runs[nr] = rc;
                        roff[nr++] = static_cast<uint32_t>(w - b);
                    } else {
                        PP_HEADER_CACHE_REGION_REJECT(p);
                    }
                    rc = p->recording.counter_provenance[rc].next_run;
                }
                if (s[j] == '\\' || s[j] == '"')
                    *w++ = '\\';
                if (s[j] == '\n') {
                    *w++ = '\\';
                    *w++ = 'n';
                    continue;
                }
                *w++ = s[j];
            }
            if (rc)
                PP_HEADER_CACHE_REGION_REJECT(p);
        } else {
            for (; rc; rc = p->recording.counter_provenance[rc].next_run) {
                if (nr < 64) {
                    runs[nr] = rc;
                    roff[nr++] = static_cast<uint32_t>(w - b) +
                                 p->recording.counter_provenance[rc].offset;
                } else {
                    PP_HEADER_CACHE_REGION_REJECT(p);
                }
            }
            w = pp::token_spell_to_padded(w, &t[i]); /* (cap has 16 to spare) */
        }
    }
    /* a trailing unescaped backslash would escape the quote: drop it */
    if (w - b >= 2 && w[-1] == '\\') {
        size_t bs = 0;

        for (char *q = w - 1; q > b && *q == '\\'; q--)
            bs++;
        if (bs & 1)
            w--;
    }
    *w++ = '"';
    memset(w, 0, 16);
    memset(out, 0, sizeof(*out));
    out->s = b;
    out->len = static_cast<uint32_t>(w - b);
    out->kind = lex::LEX_TOKEN_STRING;
    if (n) {
        out->loc = t[0].loc;
    } else {
        out->loc = 0;
    }
    for (uint32_t k = nr; k-- > 0;) {
        const pp::HeaderCacheCounterProvenance c =
            p->recording.counter_provenance[runs[k]];

        out->ctr = pp::header_cache_counter_provenance_new(p, c.value, roff[k],
                                                           c.length, out->ctr);
    }
}

/* ---------------- token pasting ---------------- */

static const struct {
    const char *s;
    uint8_t k;
} punctuator_table[] = {
    {.s = "[", .k = lex::LEX_TOKEN_LEFT_SQUARE},
    {.s = "]", .k = lex::LEX_TOKEN_RIGHT_SQUARE},
    {.s = "(", .k = lex::LEX_TOKEN_LEFT_PAREN},
    {.s = ")", .k = lex::LEX_TOKEN_RIGHT_PAREN},
    {.s = "{", .k = lex::LEX_TOKEN_LEFT_BRACE},
    {.s = "}", .k = lex::LEX_TOKEN_RIGHT_BRACE},
    {.s = ".", .k = lex::LEX_TOKEN_PERIOD},
    {.s = "...", .k = lex::LEX_TOKEN_ELLIPSIS},
    {.s = "&", .k = lex::LEX_TOKEN_AMPERSAND},
    {.s = "&&", .k = lex::LEX_TOKEN_AMPERSAND_AMPERSAND},
    {.s = "&=", .k = lex::LEX_TOKEN_AMPERSAND_EQUAL},
    {.s = "*", .k = lex::LEX_TOKEN_STAR},
    {.s = "*=", .k = lex::LEX_TOKEN_STAR_EQUAL},
    {.s = "+", .k = lex::LEX_TOKEN_PLUS},
    {.s = "++", .k = lex::LEX_TOKEN_PLUS_PLUS},
    {.s = "+=", .k = lex::LEX_TOKEN_PLUS_EQUAL},
    {.s = "-", .k = lex::LEX_TOKEN_MINUS},
    {.s = "->", .k = lex::LEX_TOKEN_ARROW},
    {.s = "--", .k = lex::LEX_TOKEN_MINUS_MINUS},
    {.s = "-=", .k = lex::LEX_TOKEN_MINUS_EQUAL},
    {.s = "~", .k = lex::LEX_TOKEN_TILDE},
    {.s = "!", .k = lex::LEX_TOKEN_EXCLAMATION},
    {.s = "!=", .k = lex::LEX_TOKEN_EXCLAMATION_EQUAL},
    {.s = "/", .k = lex::LEX_TOKEN_SLASH},
    {.s = "/=", .k = lex::LEX_TOKEN_SLASH_EQUAL},
    {.s = "%", .k = lex::LEX_TOKEN_PERCENT},
    {.s = "%=", .k = lex::LEX_TOKEN_PERCENT_EQUAL},
    {.s = "<", .k = lex::LEX_TOKEN_LESS},
    {.s = "<<", .k = lex::LEX_TOKEN_LESS_LESS},
    {.s = "<=", .k = lex::LEX_TOKEN_LESS_EQUAL},
    {.s = "<<=", .k = lex::LEX_TOKEN_LESS_LESS_EQUAL},
    {.s = ">", .k = lex::LEX_TOKEN_GREATER},
    {.s = ">>", .k = lex::LEX_TOKEN_GREATER_GREATER},
    {.s = ">=", .k = lex::LEX_TOKEN_GREATER_EQUAL},
    {.s = ">>=", .k = lex::LEX_TOKEN_GREATER_GREATER_EQUAL},
    {.s = "^", .k = lex::LEX_TOKEN_CARET},
    {.s = "^=", .k = lex::LEX_TOKEN_CARET_EQUAL},
    {.s = "|", .k = lex::LEX_TOKEN_PIPE},
    {.s = "||", .k = lex::LEX_TOKEN_PIPE_PIPE},
    {.s = "|=", .k = lex::LEX_TOKEN_PIPE_EQUAL},
    {.s = "?", .k = lex::LEX_TOKEN_QUESTION},
    {.s = ":", .k = lex::LEX_TOKEN_COLON},
    {.s = ";", .k = lex::LEX_TOKEN_SEMICOLON},
    {.s = "=", .k = lex::LEX_TOKEN_EQUAL},
    {.s = "==", .k = lex::LEX_TOKEN_EQUAL_EQUAL},
    {.s = ",", .k = lex::LEX_TOKEN_COMMA},
    {.s = "#", .k = lex::LEX_TOKEN_HASH},
    {.s = "##", .k = lex::LEX_TOKEN_HASH_HASH},
    {.s = "<:", .k = lex::LEX_TOKEN_LEFT_SQUARE},
    {.s = ":>", .k = lex::LEX_TOKEN_RIGHT_SQUARE},
    {.s = "<%", .k = lex::LEX_TOKEN_LEFT_BRACE},
    {.s = "%>", .k = lex::LEX_TOKEN_RIGHT_BRACE},
    {.s = "%:", .k = lex::LEX_TOKEN_HASH},
    {.s = "%:%:", .k = lex::LEX_TOKEN_HASH_HASH},
};

#define PP_IDENTIFIER_CHARACTER_ROW(b)                                         \
    [b] = 1, [b + 1] = 1, [b + 2] = 1, [b + 3] = 1, [b + 4] = 1, [b + 5] = 1,  \
    [b + 6] = 1, [b + 7] = 1
const uint8_t identifier_character_table[256] = {
    /* [a-zA-Z0-9_$] and >= 0x80 */
    ['0'] = 1,
    ['1'] = 1,
    ['2'] = 1,
    ['3'] = 1,
    ['4'] = 1,
    ['5'] = 1,
    ['6'] = 1,
    ['7'] = 1,
    ['8'] = 1,
    ['9'] = 1,
    PP_IDENTIFIER_CHARACTER_ROW('A'),
    PP_IDENTIFIER_CHARACTER_ROW('I'),
    PP_IDENTIFIER_CHARACTER_ROW('Q'),
    ['Y'] = 1,
    ['Z'] = 1,
    PP_IDENTIFIER_CHARACTER_ROW('a'),
    PP_IDENTIFIER_CHARACTER_ROW('i'),
    PP_IDENTIFIER_CHARACTER_ROW('q'),
    ['y'] = 1,
    ['z'] = 1,
    ['_'] = 1,
    ['$'] = 1,
    PP_IDENTIFIER_CHARACTER_ROW(0x80),
    PP_IDENTIFIER_CHARACTER_ROW(0x88),
    PP_IDENTIFIER_CHARACTER_ROW(0x90),
    PP_IDENTIFIER_CHARACTER_ROW(0x98),
    PP_IDENTIFIER_CHARACTER_ROW(0xa0),
    PP_IDENTIFIER_CHARACTER_ROW(0xa8),
    PP_IDENTIFIER_CHARACTER_ROW(0xb0),
    PP_IDENTIFIER_CHARACTER_ROW(0xb8),
    PP_IDENTIFIER_CHARACTER_ROW(0xc0),
    PP_IDENTIFIER_CHARACTER_ROW(0xc8),
    PP_IDENTIFIER_CHARACTER_ROW(0xd0),
    PP_IDENTIFIER_CHARACTER_ROW(0xd8),
    PP_IDENTIFIER_CHARACTER_ROW(0xe0),
    PP_IDENTIFIER_CHARACTER_ROW(0xe8),
    PP_IDENTIFIER_CHARACTER_ROW(0xf0),
    PP_IDENTIFIER_CHARACTER_ROW(0xf8),
};
#undef PP_IDENTIFIER_CHARACTER_ROW

/* a UCN (\\uXXXX, \\UXXXXXXXX) at s[i]: its length, else 0 */
static __attribute__((noinline, cold)) size_t ucn_length(const char *s,
                                                         size_t n, size_t i)
{
    size_t d;
    if (i + 1 < n && s[i] == '\\') {
        if (s[i + 1] == 'u') {
            d = 4;
        } else if (s[i + 1] == 'U') {
            d = 8;
        } else {
            d = 0;
        }
    } else {
        d = 0;
    }

    if (!d || i + 2 + d > n)
        return 0;
    for (size_t k = i + 2; k < i + 2 + d; k++)
        if (!isxdigit(static_cast<unsigned char>(s[k])))
            return 0;
    return 2 + d;
}

/* the kind of the single token spelled s[0..n), or -1 */
static int paste_result_classify(const char *s, size_t n, int rkind)
{
    size_t i;

    if (!n)
        return -1;
    if ((pp::character_is_identifier(static_cast<unsigned char>(s[0])) &&
         !(s[0] >= '0' && s[0] <= '9')) ||
        (s[0] == '\\' && pp::ucn_length(s, n, 0))) {
        for (i = 0; i < n;) {
            size_t u;

            if (pp::character_is_identifier(static_cast<unsigned char>(s[i])))
                i++;
            else if (s[i] == '\\' && (u = pp::ucn_length(s, n, i)))
                i += u;
            else
                break;
        }
        if (i == n)
            return lex::LEX_TOKEN_IDENTIFIER;
        /* encoding prefix + literal */
        if (pp::kind_is_string_literal(rkind)) {
            size_t pl = i;

            if (s[pl] == '"' || s[pl] == '\'') {
                bool ch = s[pl] == '\'';

                if (pl == 1 && s[0] == 'L') {
                    if (ch) {
                        return lex::LEX_TOKEN_WIDE_CHARACTER;
                    } else {
                        return lex::LEX_TOKEN_WIDE_STRING;
                    }
                }
                if (pl == 1 && s[0] == 'u') {
                    if (ch) {
                        return lex::LEX_TOKEN_UTF16_CHARACTER;
                    } else {
                        return lex::LEX_TOKEN_UTF16_STRING;
                    }
                }
                if (pl == 1 && s[0] == 'U') {
                    if (ch) {
                        return lex::LEX_TOKEN_UTF32_CHARACTER;
                    } else {
                        return lex::LEX_TOKEN_UTF32_STRING;
                    }
                }
                if (pl == 2 && s[0] == 'u' && s[1] == '8') {
                    if (ch) {
                        return lex::LEX_TOKEN_UTF8_CHARACTER;
                    } else {
                        return lex::LEX_TOKEN_UTF8_STRING;
                    }
                }
            }
        }
        return -1;
    }
    if ((s[0] >= '0' && s[0] <= '9') ||
        (s[0] == '.' && n > 1 && s[1] >= '0' && s[1] <= '9')) {
        for (i = 1; i < n; i++) {
            auto c = static_cast<unsigned char>(s[i]);

            if ((c == '+' || c == '-') && strchr("eEpP", s[i - 1]))
                continue;
            if (c == '\\' && pp::ucn_length(s, n, i)) {
                i += pp::ucn_length(s, n, i) - 1;
                continue;
            }
            if (!pp::character_is_identifier(c) && c != '.')
                return -1;
        }
        return lex::LEX_TOKEN_NUMBER;
    }
    for (i = 0;
         i < sizeof(pp::punctuator_table) / sizeof(pp::punctuator_table[0]);
         i++)
        if (strlen(pp::punctuator_table[i].s) == n &&
            !memcmp(pp::punctuator_table[i].s, s, n))
            return pp::punctuator_table[i].k;
    return -1;
}

static bool paste_is_valid(const pp::ptok *l, const pp::ptok *r)
{
    char b[l->len + r->len + 1], *w = pp::token_spell_to(b, l);

    w = pp::token_spell_to(w, r);
    return pp::paste_result_classify(b, static_cast<size_t>(w - b), r->kind) >=
           0;
}

static pp::ptok paste_tokens(pp::Context *p, const pp::ptok *l,
                             const pp::ptok *r)
{
    char *b = static_cast<char *>(
             common::arena_alloc(&p->temporary_region, l->len + r->len + 24)),
         *w;
    pp::ptok t = *l;
    int k;
    uint32_t ll;

    w = pp::token_spell_to_padded(b, l); /* (24 to spare) */
    ll = static_cast<uint32_t>(w - b);
    w = pp::token_spell_to_padded(w, r);
    memset(w, 0, 17);
    k = pp::paste_result_classify(b, static_cast<size_t>(w - b), r->kind);
    if (p->options->no_digraphs &&
        ((w - b == 2 && ((b[0] == '<' && (b[1] == ':' || b[1] == '%')) ||
                         (b[0] == ':' && b[1] == '>') ||
                         (b[0] == '%' && (b[1] == '>' || b[1] == ':')))) ||
         (w - b == 4 && !memcmp(b, "%:%:", 4))))
        k = -1;
    if (k < 0) {
        PP_ERROR(p, l->loc,
                 "pasting formed '%.*s', an invalid preprocessing token",
                 (int)(w - b), b);
        return *l;
    }
    t.s = b;
    t.len = static_cast<uint32_t>(w - b);
    t.kind = static_cast<uint8_t>(k);
    t.flags =
        l->flags &
        (lex::LEX_TOKEN_FLAG_LINE_START | lex::LEX_TOKEN_FLAG_SPACE_BEFORE |
         pp::PP_TOKEN_FLAG_FROM_MACRO); /* (PP_TOKEN_FLAG_FROM_MACRO: diagnostics) */
    if (k == lex::LEX_TOKEN_IDENTIFIER) {
        t.id = common::intern_copy(b, t.len);
    } else {
        t.id = 0;
    }
    if (r->ctr && p->recording.on) [[unlikely]]
        t.ctr = pp::header_cache_counter_provenance_chain(
            p, l->ctr, 0,
            pp::header_cache_counter_provenance_chain(p, r->ctr, ll, 0));
    return t;
}

/* ---------------- expansion ---------------- */

static inline bool paste_operator_is(const pp::ptok *t)
{
    return t->kind == lex::LEX_TOKEN_HASH_HASH &&
           !(t->flags & pp::PP_TOKEN_FLAG_NO_PASTE);
}

/* clang's maybeRemoveCommaBeforeVaArgs (gnu mode), only if the argument was elided */
static void variadic_comma_remove(pp::Context *p, size_t base, bool *ngs)
{
    if (p->scratch_token_count == base ||
        p->scratch_tokens[p->scratch_token_count - 1].kind !=
            lex::LEX_TOKEN_COMMA)
        return;
    p->scratch_token_count--;
    if (p->scratch_token_count > base &&
        pp::paste_operator_is(&p->scratch_tokens[p->scratch_token_count - 1]))
        p->scratch_token_count--;
    *ngs = false;
}

/* append n tokens, turning ## into non-pasting ones */
static size_t tokens_append_unpasted(pp::Context *p, const pp::ptok *t,
                                     uint32_t n)
{
    size_t first = p->scratch_token_count;
    pp::ptok *w = p->scratch_tokens + first;

    if (n > PP_SCRATCH_TOKENS_MAX - p->scratch_token_count) [[unlikely]] {
        PP_FATAL(p, 0, "macro expansion too large");
    }
    for (uint32_t i = 0; i < n; i++) {
        w[i] = t[i];
        if (t[i].kind == lex::LEX_TOKEN_HASH_HASH) [[unlikely]]
            w[i].flags |= pp::PP_TOKEN_FLAG_NO_PASTE;
    }
    p->scratch_token_count = first + n;
    return first;
}

/* substitute arguments into m's body (clang's ExpandFunctionArguments), paste, push */
static uint32_t va_opt_expand(pp::Context *p, const pp::Macro *m,
                              pp::MacroArguments *a, uint32_t i, uint32_t to,
                              size_t base, uint32_t eloc, bool *ngsp, bool str);

/* substitute body[from, to) into sv (clang's ExpandFunctionArguments) */
static void macro_body_substitute_range(pp::Context *p, const pp::Macro *m,
                                        pp::MacroArguments *a, uint32_t from,
                                        uint32_t to, size_t base, uint32_t eloc,
                                        bool *ngsp)
{
    const lex::Token *body = m->body;
    const uint8_t *pidx = m->parameter_indices;
    uint32_t np = m->parameter_count;
    bool ngs = *ngsp, va = m->flags & pp::PP_MACRO_FLAG_VARIADIC;
    pp::ptok t;

    bool special =
        m->flags & (pp::PP_MACRO_FLAG_VA_OPT | pp::PP_MACRO_FLAG_HAS_HASH);

    for (uint32_t i = from; i < to; i++) {
        const lex::Token *cur = &body[i];
        uint32_t k;
        if (pidx) {
            k = pidx[i];
        } else {
            k = 0;
        }
        bool before_nonempty, before, after;

        if (i && (cur->flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE))
            ngs = true;
        if (!special)
            goto plain; /* no __VA_OPT__, no '#' */
        if (cur->kind == lex::LEX_TOKEN_IDENTIFIER &&
            cur->id == cc::KW_VA_OPT && va) [[unlikely]] {
            i = pp::va_opt_expand(p, m, a, i, to, base, eloc, &ngs, false);
            continue;
        }
        if (cur->kind == lex::LEX_TOKEN_HASH &&
            m->kind == pp::PP_MACRO_FUNCTION_LIKE && i + 1 < to &&
            body[i + 1].kind == lex::LEX_TOKEN_IDENTIFIER &&
            body[i + 1].id == cc::KW_VA_OPT && va) [[unlikely]] {
            i = pp::va_opt_expand(p, m, a, i + 1, to, base, eloc, &ngs, true);
            continue;
        }
        if (cur->kind == lex::LEX_TOKEN_HASH &&
            m->kind == pp::PP_MACRO_FUNCTION_LIKE && i + 1 < to && pidx &&
            pidx[i + 1]) {
            uint32_t j = pidx[i + 1] - 1;

            pp::macro_argument_stringify(p, a->tokens + a->starts[j],
                                         a->lengths[j], &t);
            t.loc = eloc;
            if (ngs)
                t.flags |= lex::LEX_TOKEN_FLAG_SPACE_BEFORE;
            pp::scratch_token_push(p, &t);
            i++;
            ngs = false;
            continue;
        }
    plain:
        if (!k) {
            pp::ptok *w;

            if (p->scratch_token_count == PP_SCRATCH_TOKENS_MAX) [[unlikely]] {
                PP_FATAL(p, 0, "macro expansion too large");
            }
            w = &p->scratch_tokens[p->scratch_token_count++];
            pp::token_fill_from_lexer(w, cur, m->source, eloc);
            w->flags = (w->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                     lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                       (ngs ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE : 0) |
                       pp::PP_TOKEN_FLAG_FROM_MACRO;
            ngs = false;
            continue;
        }
        before_nonempty = p->scratch_token_count > base &&
                          pp::paste_operator_is(
                              &p->scratch_tokens[p->scratch_token_count - 1]);
        before = i && body[i - 1].kind == lex::LEX_TOKEN_HASH_HASH;
        after = i + 1 < to && body[i + 1].kind == lex::LEX_TOKEN_HASH_HASH;
        k--;
        if (!before && !after) {
            const pp::ptok *at = a->preexpanded[k];
            uint32_t an = a->preexpanded_lengths[k];

            if (an) {
                size_t f = pp::tokens_append_unpasted(p, at, an);

                p->scratch_tokens[f].flags =
                    (p->scratch_tokens[f].flags &
                     ~(lex::LEX_TOKEN_FLAG_LINE_START |
                       lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                    (ngs ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE : 0);
                ngs = false;
            }
            continue;
        }
        /* operand of ##: the unexpanded argument */
        if (a->lengths[k]) {
            bool pseudo = false;
            size_t f;

            if (before_nonempty && p->scratch_token_count - base >= 2 &&
                p->scratch_tokens[p->scratch_token_count - 2].kind ==
                    lex::LEX_TOKEN_COMMA &&
                va && k == np - 1) {
                pseudo = true; /* GNU ", ## __VA_ARGS__" with arguments */
                p->scratch_token_count--;
            }
            f = pp::tokens_append_unpasted(p, a->tokens + a->starts[k],
                                           a->lengths[k]);
            /* clang: unexpanded argument tokens take the expansion's location */
            for (size_t j = f; j < p->scratch_token_count; j++)
                p->scratch_tokens[j].loc = eloc,
                p->scratch_tokens[j].flags |= pp::PP_TOKEN_FLAG_FROM_MACRO;
            /* clang: no space after a ## ("A ## ARG"): an assembler's invalid paste stays ". ## foo" -> ".foo" */
            if (!pseudo)
                p->scratch_tokens[f].flags =
                    (p->scratch_tokens[f].flags &
                     ~(lex::LEX_TOKEN_FLAG_LINE_START |
                       lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                    (ngs && !before ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE : 0);
            ngs = false;
            continue;
        }
        /* empty operand: placemarker */
        if (after) {
            i++;
            continue;
        }
        if (before_nonempty)
            p->scratch_token_count--;
        if (before)
            ngs = false; /* clang: a placemarker pasted on gives no space */
        if (va && k == np - 1 && a->variadic_elided)
            pp::variadic_comma_remove(p, base, &ngs);
    }
    *ngsp = ngs;
}

/*
 * __VA_OPT__(...) at body[i] (C23 6.10.5.1): the content if the variadic
 * argument is non-empty after expansion, else a placemarker.  With str,
 * the result is stringified (#__VA_OPT__).  Returns the index of its ')'.
 */
static uint32_t va_opt_expand(pp::Context *p, const pp::Macro *m,
                              pp::MacroArguments *a, uint32_t i, uint32_t to,
                              size_t base, uint32_t eloc, bool *ngsp, bool str)
{
    const lex::Token *body = m->body;
    uint32_t k = m->parameter_count - 1, b = i + 2, e = b, depth = 0;
    size_t start = p->scratch_token_count;
    bool before = i && body[i - 1].kind == lex::LEX_TOKEN_HASH_HASH && !str;

    for (; e < to; e++) {
        if (body[e].kind == lex::LEX_TOKEN_LEFT_PAREN)
            depth++;
        else if (body[e].kind == lex::LEX_TOKEN_RIGHT_PAREN && !depth--)
            break;
    }
    if (i + 1 >= to || body[i + 1].kind != lex::LEX_TOKEN_LEFT_PAREN ||
        e >= to) {
        PP_ERROR(p, eloc,
                 "__VA_OPT__ must be followed by a parenthesized list");
        return to;
    }
    if (!a->preexpanded_state[k])
        pp::macro_argument_preexpand(p, a, k, false);
    if (a->preexpanded_lengths[k]) {
        bool ngs = false;

        pp::macro_body_substitute_range(p, m, a, b, e, start, eloc, &ngs);
    }
    if (str) {
        pp::ptok t;
        uint32_t n;
        const pp::ptok *r = pp::scratch_tokens_take(p, start, &n);

        pp::macro_argument_stringify(p, r, n, &t);
        t.loc = eloc;
        if (*ngsp)
            t.flags |= lex::LEX_TOKEN_FLAG_SPACE_BEFORE;
        pp::scratch_token_push(p, &t);
    } else if (p->scratch_token_count == start) {
        /* placemarker: a ## pm ## d is a ## d; pm ## d is d; a ## pm is a */
        if (e + 1 < to && body[e + 1].kind == lex::LEX_TOKEN_HASH_HASH)
            e++;
        else if (before && p->scratch_token_count > base &&
                 pp::paste_operator_is(
                     &p->scratch_tokens[p->scratch_token_count - 1]))
            p->scratch_token_count--;
    } else {
        p->scratch_tokens[start].flags =
            (p->scratch_tokens[start].flags &
             ~(lex::LEX_TOKEN_FLAG_LINE_START |
               lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
            (*ngsp ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE : 0);
    }
    *ngsp = false;
    return e;
}

/*
 * pp_macro_body_substitute() for a function-like macro without '#', '##' or __VA_OPT__ (most):
 * every parameter is replaced by its pre-expanded argument, so the result's
 * size is known and it is built in place, without sv.
 */
static void macro_body_substitute_simple(pp::Context *p, const pp::Macro *m,
                                         pp::MacroArguments *a, uint8_t nf,
                                         uint32_t eloc)
{
    const lex::Token *body = m->body;
    const uint8_t *pidx = m->parameter_indices;
    const char *src = m->source;
    uint32_t nb = m->body_count, n = 0;
    bool ngs = false;
    pp::ptok *r, *w;

    if (pidx) {
        for (uint32_t i = 0; i < nb; i++) {
            uint32_t k = pidx[i];

            if (!k) {
                n++;
                continue;
            }
            if (!a->preexpanded_state[k - 1])
                pp::macro_argument_preexpand(p, a, k - 1, true);
            n += a->preexpanded_lengths[k - 1];
        }
    } else {
        n = nb;
    }
    if (!n) {
        p->owed_spacing |= nf,
            p->comment_starts_line |= nf & lex::LEX_TOKEN_FLAG_LINE_START,
            p->line_start_name_active =
                p->line_start_name_active &&
                p->line_start_context_depth != p->context_depth;
        return;
    }
    r = w = static_cast<pp::ptok *>(
        common::arena_alloc(&p->temporary_region, n * sizeof(pp::ptok)));
    for (uint32_t i = 0; i < nb; i++) {
        const lex::Token *cur = &body[i];
        uint32_t k;
        if (pidx) {
            k = pidx[i];
        } else {
            k = 0;
        }

        if (i && (cur->flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE))
            ngs = true;
        if (!k) {
            pp::token_fill_from_lexer(w, cur, src, eloc);
            w->flags = (w->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                     lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                       (w == r ? nf
                        : ngs  ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE
                               : 0) |
                       pp::PP_TOKEN_FLAG_FROM_MACRO;
            ngs = false;
            w++;
            continue;
        }
        {
            const pp::ptok *at = a->preexpanded[k - 1];
            uint32_t an = a->preexpanded_lengths[k - 1];

            if (!an)
                continue;
            for (uint32_t j = 0; j < an; j++) {
                w[j] = at[j];
                if (at[j].kind == lex::LEX_TOKEN_HASH_HASH) [[unlikely]]
                    w[j].flags |= pp::PP_TOKEN_FLAG_NO_PASTE;
            }
            w->flags = (w->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                     lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                       (w == r ? nf
                        : ngs  ? lex::LEX_TOKEN_FLAG_SPACE_BEFORE
                               : 0);
            ngs = false;
            w += an;
        }
    }
    pp::context_tokens_push(
        p, r, n, m->name, 0,
        0); /* r[0] took the name's SOL/SPACE (the context's "first") */
    p->contexts[p->context_depth - 1].trailing_space = ngs;
    pp::macro_table_disable(p, m->name);
}

static int macro_body_substitute(pp::Context *p, const pp::Macro *m,
                                 const pp::ptok *name, pp::MacroArguments *a,
                                 uint32_t eloc)
{
    const lex::Token *body = m->body;
    const uint8_t *pidx = m->parameter_indices;
    uint32_t nb = m->body_count, n;
    uint8_t nf = name->flags & (lex::LEX_TOKEN_FLAG_LINE_START |
                                lex::LEX_TOKEN_FLAG_SPACE_BEFORE);
    bool ngs = false;
    size_t base;
    pp::ptok *r;

    if (a && !(m->flags & (pp::PP_MACRO_FLAG_PASTE | pp::PP_MACRO_FLAG_VA_OPT |
                           pp::PP_MACRO_FLAG_HAS_HASH))) {
        pp::macro_body_substitute_simple(p, m, a, nf, eloc);
        return 0;
    }
    /* pre-expand first: it pushes contexts and uses sv */
    if (a && pidx) {
        for (uint32_t i = 0; i < nb; i++) {
            uint32_t k = pidx[i];

            if (!k || a->preexpanded_state[k - 1])
                continue;
            if (i && body[i - 1].kind == lex::LEX_TOKEN_HASH)
                continue;
            if ((i && body[i - 1].kind == lex::LEX_TOKEN_HASH_HASH) ||
                (i + 1 < nb && body[i + 1].kind == lex::LEX_TOKEN_HASH_HASH))
                continue;
            pp::macro_argument_preexpand(p, a, k - 1, true);
        }
    }
    base = p->scratch_token_count;
    pp::macro_body_substitute_range(p, m, a, 0, nb, base, eloc, &ngs);
    /* token pasting, left to right */
    if (m->flags & pp::PP_MACRO_FLAG_PASTE) {
        size_t w = base, e = p->scratch_token_count;

        for (size_t i = base; i < e;) {
            pp::ptok cur;

            if (!(i + 2 < e &&
                  pp::paste_operator_is(&p->scratch_tokens[i + 1]))) {
                /* not pasted: stays (moves down once something was) */
                if (w != i)
                    p->scratch_tokens[w] = p->scratch_tokens[i];
                w++, i++;
                continue;
            }
            cur = p->scratch_tokens[i++];

            while (i + 1 < e && pp::paste_operator_is(&p->scratch_tokens[i])) {
                pp::ptok r2;

                if (p->options->asm_mode &&
                    !pp::paste_is_valid(&cur, &p->scratch_tokens[i + 1])) {
                    /* assembler: an invalid paste leaves both tokens */
                    p->scratch_tokens[w++] = cur;
                    cur = p->scratch_tokens[i + 1];
                    i += 2;
                    continue;
                }
                r2 = pp::paste_tokens(p, &cur, &p->scratch_tokens[i + 1]);
                cur = r2;
                i += 2;
            }
            p->scratch_tokens[w++] = cur;
        }
        p->scratch_token_count = w;
    }
    r = pp::scratch_tokens_take(p, base, &n);
    if (!n) {
        p->owed_spacing |= nf,
            p->comment_starts_line |= nf & lex::LEX_TOKEN_FLAG_LINE_START,
            p->line_start_name_active =
                p->line_start_name_active &&
                p->line_start_context_depth != p->context_depth;
        return 0;
    }
    /* the context's "first" (the name's SOL/SPACE), applied now: r is ours */
    r[0].flags = (r[0].flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                 lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                 nf;
    pp::context_tokens_push(p, r, n, m->name, 0, 0);
    p->contexts[p->context_depth - 1].trailing_space = ngs;
    pp::macro_table_disable(p, m->name);
    return 0;
}

/* clang's isTrivialSingleTokenExpansion */
static bool macro_is_trivial(pp::Context *p, const pp::Macro *m)
{
    const lex::Token *v = &m->body[0];
    uintptr_t e;

    if (v->kind != lex::LEX_TOKEN_IDENTIFIER)
        return true;
    e = pp::macro_read(p, v->id);
    if (e && !(e & 1) && v->id != m->name)
        return false;
    if (m->kind == pp::PP_MACRO_OBJECT_LIKE)
        return true;
    return !m->parameter_indices || !m->parameter_indices[0];
}

static void macro_single_token_expand(pp::Context *p, const pp::Macro *m,
                                      pp::ptok *t, uint8_t nf, uint32_t eloc)
{
    uintptr_t e;

    pp::token_fill_from_lexer(t, &m->body[0], m->source, eloc);
    t->flags |= pp::PP_TOKEN_FLAG_FROM_MACRO;
    t->flags = (t->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                             lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
               nf;
    if (t->kind == lex::LEX_TOKEN_IDENTIFIER &&
        (e = pp::macro_read(p, t->id)) &&
        ((e & 1) || reinterpret_cast<const pp::Macro *>(
                        e & ~static_cast<uintptr_t>(1)) == m))
        t->flags |= pp::PP_TOKEN_FLAG_NO_EXPAND;
}

/* -E text: before a macro name read from a file is expanded (its column, -C's comments) */
static __attribute__((noinline, cold)) void
macro_text_position_note(pp::Context *p, pp::ptok *t)
{
    pp::pp_context *fc = &p->contexts[p->context_depth - 1];

    p->expansion_location =
        t->loc; /* clang's expansion location: where the outermost name is */
    if ((t->flags &
         (lex::LEX_TOKEN_FLAG_LINE_START | lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) ==
            (lex::LEX_TOKEN_FLAG_LINE_START |
             lex::LEX_TOKEN_FLAG_SPACE_BEFORE) &&
        !p->line_start_name_active && pp::token_column(p, t->loc) == 1)
        t->flags &=
            ~lex::
                LEX_TOKEN_FLAG_SPACE_BEFORE; /* clang: a line break is no leading space */
    if ((p->output_text_mode > 1) &&
        !(t->flags & pp::PP_TOKEN_FLAG_FROM_MACRO) &&
        p->files[fc->file_index].comment_position &&
        t->s >= p->files[fc->file_index].comment_position &&
        t->s < fc->source + fc->lex_file->size) [[unlikely]] {
        pp::comments_flush(
            p, fc,
            t->s); /* -C: the comments before it, not those in its arguments */
        p->files[fc->file_index].comment_position = t->s + t->len;
        if (p->previous_end == t->s)
            t->flags &=
                ~lex::LEX_TOKEN_FLAG_SPACE_BEFORE; /* right after a comment */
    }
}

#ifdef VCC_REFACTOR
static void pp_refactor_macro(pp::Context *p, const pp::ptok *first,
                              const pp::ptok *last)
{
    if (p->refactor_fd >= 0 && pp::location_is_in_main_file(p, first->loc) &&
        pp::location_is_in_main_file(p, last->loc)) {
        uint32_t base = p->files[0].location_base;
        dprintf(p->refactor_fd, "M %u %u 0\n", first->loc - base,
                last->loc - base + last->len);
    }
}
#endif

/* expand macro m named by t; 1 if t now holds the result token, 2 if the next raw one */
VPRIV int macro_expand(pp::Context *p, const pp::Macro *m, pp::ptok *t)
{
    pp::MacroArguments a;
    pp::ptok rp;

    if (p->output_text_mode && !p->in_directive &&
        p->contexts[p->context_depth - 1].type == pp::PP_CONTEXT_FILE)
        [[unlikely]]
        pp::macro_text_position_note(p, t);
    uint8_t nf = t->flags & (lex::LEX_TOKEN_FLAG_LINE_START |
                             lex::LEX_TOKEN_FLAG_SPACE_BEFORE);

    if ((nf & lex::LEX_TOKEN_FLAG_LINE_START) && !p->line_start_name_active &&
        !p->in_directive &&
        p->contexts[p->context_depth - 1].type == pp::PP_CONTEXT_FILE)
        p->line_start_location = t->loc, p->line_start_name_active = 1,
        p->line_start_context_depth = p->context_depth;

#ifdef VCC_REFACTOR
    if (m->kind != PP_MACRO_FUNCTION_LIKE)
        pp_refactor_macro(p, t, t);
#endif
    if (m->kind == pp::PP_MACRO_BUILTIN)
        return pp::builtin_macro_expand(p, m, t);
    if (m->kind == pp::PP_MACRO_OBJECT_LIKE) {
        pp::pp_context *c;

        if (!m->body_count) {
            p->owed_spacing |= nf,
                p->comment_starts_line |= nf & lex::LEX_TOKEN_FLAG_LINE_START,
                p->line_start_name_active =
                    p->line_start_name_active &&
                    p->line_start_context_depth != p->context_depth;
            return 0;
        }
        if (m->body_count == 1 && pp::macro_is_trivial(p, m)) {
            pp::macro_single_token_expand(p, m, t, nf, t->loc);
            return 1;
        }
        if (m->flags & pp::PP_MACRO_FLAG_PASTE)
            return pp::macro_body_substitute(p, m, t, nullptr, t->loc);
        c = pp::context_push(p);
        c->type = pp::PP_CONTEXT_LEXED;
        c->lexed_tokens = m->body;
        c->count = m->body_count;
        c->source = m->source;
        c->location = t->loc;
        c->macro_to_enable = m->name;
        pp::macro_table_disable(p, m->name);
        /* its first token, as pp_token_raw_next() would read it next (the context's "first" applied) */
        c->index = 1;
        pp::token_fill_from_lexer(t, &m->body[0], m->source, c->location);
        t->flags = (t->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                 lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                   nf | p->owed_spacing;
        p->owed_spacing = 0;
        return 2;
    }
    if (!pp::macro_arguments_collect(p, m, t, &a, &rp))
        return pp::macro_arguments_collect_fail(t, &rp);
#ifdef VCC_REFACTOR
    pp_refactor_macro(p, t, &rp);
#endif
    if (p->output_text_mode > 1) [[unlikely]]
        pp::comments_skip_to(
            p, &rp); /* -C: comments in macro arguments are dropped */
    if (!m->body_count) {
        p->scratch_token_count = a.base;
        p->owed_spacing |= nf,
            p->comment_starts_line |= nf & lex::LEX_TOKEN_FLAG_LINE_START,
            p->line_start_name_active =
                p->line_start_name_active &&
                p->line_start_context_depth != p->context_depth;
        return 0;
    }
    if (m->body_count == 1 && pp::macro_is_trivial(p, m)) {
        p->scratch_token_count = a.base;
        pp::macro_single_token_expand(p, m, t, nf, rp.loc);
        return 1;
    }
    pp::macro_body_substitute(p, m, t, &a, rp.loc);
    p->scratch_token_count = a.base;
    return 0;
}

} // namespace pp
