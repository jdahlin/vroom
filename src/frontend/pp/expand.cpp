/* vcc preprocessor: macro expansion: arguments, stringizing, token pasting, substitution */
module;

#include "port/cpu.h"
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include "common/attributes.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* ---------------- arguments ---------------- */

struct MacroArguments {
    const pp::Ptok *tokens;
    uint32_t *starts, *lengths;   /* per parameter: start, length in tok */
    const pp::Ptok **preexpanded; /* pre-expanded, lazily */
    uint32_t *preexpanded_lengths;
    uint8_t *preexpanded_state; /* 0: not computed, 1: done */
    size_t base;                /* tok is sv + base */
    bool
        variadic_elided; /* the variadic argument was left out (clang's isVarargsElidedUse) */
};

/* "macro 'X' defined here": the #define's name, found from the body's file (errors only) */
void macro_note_at(pp::Context *p, const pp::Macro *m, uint32_t before,
                   const char *msg)
{
    uint32_t loc = 0, len = 0;
    const char *src = nullptr;

    /* the last "#define NAME" seen (a redefinition replaces the earlier one) */
    for (uint32_t i = 0; i < p->file_count; i++) {
        const lex::File *f = p->files[i].lex_file;
        const lex::Token *q = nullptr;

        if (!f || !f->tok)
            continue;
        q = f->tok;
        for (uint32_t k = 2; k < f->ntok; k++)
            if (q[k].kind == lex::LexTokenIdentifier && q[k].id == m->name &&
                q[k - 1].id == cc::KW_define &&
                q[k - 2].kind == lex::LexTokenHash &&
                (q[k - 2].flags & lex::LexTokenFlagLineStart) &&
                p->files[i].location_base + q[k].off < before)
                loc = p->files[i].location_base + q[k].off, len = q[k].len,
                src = f->src + q[k].off;
    }
    if (src) {
        diag::Info d = {.what = "note",
                        .loc = loc,
                        .r = nullptr,
                        .nr = 0,
                        .fx = nullptr,
                        .nfx = 0,
                        .ms = nullptr,
                        .mlen = 0};

        diag::report_extended(&p->diagnostics, &d, msg, static_cast<int>(len),
                              src);
    }
}

static void macro_note(pp::Context *p, const pp::Macro *m)
{
    pp::macro_note_at(p, m, UINT32_MAX, "macro '%.*s' defined here");
}

static bool macro_arguments_collect_inner(pp::Context *p, const pp::Macro *m,
                                          const pp::Ptok *name,
                                          pp::MacroArguments *a, pp::Ptok *rp)
{
    uint32_t np = m->parameter_count, slots = np ? np : 1, k = 0, depth = 0,
             end = 0;
    size_t base = p->scratch_token_count;
    size_t excess = 0; /* where the first argument too many starts */
    bool va = m->flags & pp::PpMacroFlagVariadic;
    const pp::Ptok *tok = nullptr;
    pp::Ptok t{};

    a->variadic_elided = false;
    /* pre, then st, ln, preln, then prest: one allocation */
    {
        char *b = static_cast<char *>(common::region_alloc(
            &p->temporary_region,
            slots * (sizeof(*a->preexpanded) + 3 * sizeof(uint32_t) + 1)));

        a->preexpanded = reinterpret_cast<const pp::Ptok **>(b);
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
        pp::PpContext *c = &p->contexts[p->context_depth - 1];

        if (c->type == pp::PpContextTokens &&
            !(c->first_flags | p->owed_spacing)) {
            const pp::Ptok *pt = c->tokens + c->index;
            uint32_t e = c->count - c->index;

            for (uint32_t i = 0; i < e; i++) {
                uint8_t kd = pt[i].kind;

                if (kd == lex::LexTokenLeftParen) {
                    depth++;
                } else if (kd == lex::LexTokenRightParen) {
                    if (depth) {
                        depth--;
                        continue;
                    }
                    c->index += i + 1;
                    *rp = pt[i];
                    tok = pt;
                    end = i;
                    goto done;
                } else if (kd == lex::LexTokenComma && !depth &&
                           !(va && k + 1 >= np)) {
                    if (k + 1 >= slots) {
                        if (k + 1 == slots)
                            excess = i + 1;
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
        pp::PpContext *c = &p->contexts[p->context_depth - 1];

        /* runs of plain tokens straight into sv */
        if ((c->index < c->count && !(c->first_flags | p->owed_spacing)) &&
            c->type != pp::PpContextServed) [[likely]] {
            bool stop_comma = !(va && k + 1 >= np);
            uint32_t i = c->index, e = c->count;

            if (c->type == pp::PpContextTokens) {
                const pp::Ptok *pt = c->tokens;
                pp::Ptok *w = p->scratch_tokens + p->scratch_token_count;

                /* (no room for the rest of the context: token by token below) */
                if (p->scratch_token_count + (e - i) > PP_SCRATCH_TOKENS_MAX)
                    [[unlikely]]
                    e = i;
                for (; i < e; i++) {
                    uint8_t kd = pt[i].kind;

                    if (kd == lex::LexTokenLeftParen) {
                        depth++;
                    } else if (kd == lex::LexTokenRightParen) {
                        if (!depth)
                            break;
                        depth--;
                    } else if (kd == lex::LexTokenComma && !depth &&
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
                bool file = c->type == pp::PpContextFile;
                uint32_t loc = c->location,
                         offloc = file || c->location_per_token;

                for (; i < e; i++) {
                    const lex::Token *v = &vt[i];
                    uint8_t kd = v->kind;

                    if (kd == lex::LexTokenLeftParen) {
                        depth++;
                    } else if (kd == lex::LexTokenRightParen) {
                        if (!depth)
                            break;
                        depth--;
                    } else if (kd == lex::LexTokenComma && !depth &&
                               stop_comma) {
                        break;
                    } else if (file &&
                               (v->flags & lex::LexTokenFlagLineStart) &&
                               kd == lex::LexTokenHash) {
                        break;
                    }
                    if (p->scratch_token_count == PP_SCRATCH_TOKENS_MAX)
                        [[unlikely]] {
                        diag::report_at(&p->diagnostics, 0, "fatal error",
                                        "macro expansion too large");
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
        if (t.kind == lex::LexTokenEof) [[unlikely]] {
            diag::report_at(&p->diagnostics, name->loc, "error",
                            "unterminated function-like macro invocation");
            p->scratch_token_count = base;
            *rp =
                t; /* the end of the file: clang drops the invocation, its name too */
            return false;
        }
        if (t.kind == lex::LexTokenLeftParen) {
            depth++;
        } else if (t.kind == lex::LexTokenRightParen) {
            if (!depth)
                break;
            depth--;
        } else if (t.kind == lex::LexTokenComma && !depth &&
                   !(va && k + 1 >= np)) {
            if (k + 1 >= slots) {
                if (k + 1 == slots)
                    excess = p->scratch_token_count - base;
                k++;
                continue; /* too many: counted, reported below */
            }
            a->lengths[k] =
                static_cast<uint32_t>(p->scratch_token_count - base) -
                a->starts[k];
            a->starts[++k] =
                static_cast<uint32_t>(p->scratch_token_count - base);
            continue;
        } else if (t.kind == pp::PpTokenKindDirectiveLine) [[unlikely]] {
            diag::report_at(&p->diagnostics, t.loc, "warning",
                            "directive in macro arguments ignored");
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
        uint32_t at = name->loc; /* clang: the first token too many */

        if (end > excess)
            at = tok[excess].loc; /* (tok: the collected or the slice) */
        diag::report_at(
            &p->diagnostics, at, "error",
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
            diag::report_at(
                &p->diagnostics, t.loc, "error",
                "too few arguments provided to function-like macro invocation");
            pp::macro_note(p, m);
            p->scratch_token_count = base;
            return false;
        }
    } else if (np == 1 && va && !a->lengths[0]) {
        a->variadic_elided = true; /* F() for F(...): no arguments at all */
    } else if (np == 0 && a->lengths[0]) {
        diag::report_at(
            &p->diagnostics, tok[0].loc, "error",
            "too many arguments provided to function-like macro invocation");
        p->scratch_token_count = base;
        return false;
    }
    if (p->output_text_mode) [[unlikely]]
        for (pp::Ptok *q = p->scratch_tokens + base, *qe = q + end; q < qe;
             q++) { /* clang -E prints an argument on its invocation's line */
            if (q->flags &
                lex::
                    LexTokenFlagLineStart) /* the line break is no space, the indentation is */
                q->flags = (q->flags & ~(lex::LexTokenFlagLineStart |
                                         lex::LexTokenFlagSpaceBefore)) |
                           (pp::token_column(p, q->loc) > 1
                                ? lex::LexTokenFlagSpaceBefore
                                : 0);
            if ((p->output_text_mode > 1) &&
                (q->flags & lex::LexTokenFlagSpaceBefore) &&
                !(q->flags & pp::PpTokenFlagFromMacro) && q->s[-1] == '/')
                [[unlikely]]
                q->flags &=
                    ~lex::
                        LexTokenFlagSpaceBefore; /* -C: right after a comment (which is dropped) */
        }
    a->tokens = tok;
    a->base = base;
    memset(a->preexpanded_state, 0, slots);
    return true;
}

/* collect failed: the name stays, as clang's; at the end of the file it is dropped */
static VNOINLINE VCOLD int macro_arguments_collect_fail(pp::Ptok *t,
                                                        const pp::Ptok *rp)
{
    if (rp->kind == lex::LexTokenEof)
        *t = *rp;
    return 1;
}

static bool macro_arguments_collect(pp::Context *p, const pp::Macro *m,
                                    const pp::Ptok *name, pp::MacroArguments *a,
                                    pp::Ptok *rp)
{
    bool r = false;

    if (!p->collecting_arguments)
        p->collecting_location = name->loc, p->collecting_name = m->name;
    p->collecting_arguments++;
    r = pp::macro_arguments_collect_inner(p, m, name, a, rp);
    p->collecting_arguments--;
    return r;
}

/* clang's MacroArgs::ArgNeedsPreexpansion: any identifier with a macro */
static bool macro_argument_needs_preexpansion(pp::Context *p, const pp::Ptok *t,
                                              uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        if (t[i].kind == lex::LexTokenIdentifier &&
            pp::macro_read_token(p, &t[i], 1))
            return true;
    return false;
}

/*
 * keep: the result stays in sv[base, svn) (it is only read, and only until
 * pp_macro_expand() resets svn); else it is copied to tmp (pp_va_opt_expand: sv is in use above)
 */
static VNOINLINE void
macro_argument_preexpand_run(pp::Context *p, pp::MacroArguments *a, uint32_t k,
                             bool keep, const pp::Ptok *at, uint32_t n)
{
    uint8_t pend = p->owed_spacing;
    int d = p->context_depth;
    size_t base = p->scratch_token_count;
    pp::Ptok t{};

    if (port::stack_guard_low())
        diag::report_at(&p->diagnostics, at->loc, "fatal error",
                        "macro arguments nested too deeply");
    pp::context_tokens_push(p, at, n, 0, 0, 1);
    p->owed_spacing = 0;
    p->argument_preexpansion++;
    for (;;) {
        pp::PpContext *c = &p->contexts[p->context_depth - 1];

        /* runs of tokens that are not macros: as pp_token_expanded_next() returns them, straight into sv */
        if (c->type == pp::PpContextTokens && c->index < c->count &&
            !(c->first_flags | p->owed_spacing) && !p->recording.on &&
            !p->prefix &&
            (p->scratch_token_count + (c->count - c->index) <=
             PP_SCRATCH_TOKENS_MAX)) [[likely]] {
            const pp::Ptok *pt = c->tokens;
            pp::Ptok *w = p->scratch_tokens + p->scratch_token_count;
            uint32_t i = c->index, e = c->count;

            for (; i < e; i++) {
                pp::MacroEntry me;

                *w = pt[i];
                if (pt[i].kind == lex::LexTokenIdentifier &&
                    !(pt[i].flags & pp::PpTokenFlagNoExpand) &&
                    (me = pp::macro_table_get(p, pt[i].id))) {
                    if (!me.disabled())
                        break; /* a macro: pp_token_expanded_next() */
                    w->flags |= pp::PpTokenFlagNoExpand;
                }
                w++;
            }
            p->scratch_token_count = static_cast<size_t>(w - p->scratch_tokens);
            c->index = i;
        }
        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LexTokenEof)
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
    const pp::Ptok *at = a->tokens + a->starts[k];
    uint32_t n = a->lengths[k];

    a->preexpanded_state[k] = 1;
    if (!pp::macro_argument_needs_preexpansion(p, at, n)) {
        a->preexpanded[k] = at;
        a->preexpanded_lengths[k] = n;
        return;
    }
    pp::macro_argument_preexpand_run(p, a, k, keep, at, n);
}

bool kind_is_string_literal(int k)
{
    return k >= lex::LexTokenCharacter && k <= lex::LexTokenUtf32String;
}

/* "#x" (clang's MacroArgs::StringifyArgument) */
static void macro_argument_stringify(pp::Context *p, const pp::Ptok *t,
                                     uint32_t n, pp::Ptok *out)
{
    size_t cap = 3;
    char *b = nullptr, *w = nullptr;

    size_t longest = 0;

    for (uint32_t i = 0; i < n; i++) {
        cap += 2 * t[i].len + 1;
        longest = std::max<size_t>(longest, t[i].len);
    }
    /* one spelling buffer for every string literal: a VALLOCA per token would
       keep all of them on the stack until the function returns */
    char *spelling = static_cast<char *>(
        common::region_alloc(&p->temporary_region, longest + 1));
    /* __COUNTER__ digit runs, in order: (run, its offset in the result) */
    std::array<uint16_t, 64> runs;
    std::array<uint32_t, 64> roff;
    uint32_t nr = 0;

    b = w = static_cast<char *>(
        common::region_alloc(&p->temporary_region, cap + 16));
    *w++ = '"';
    for (uint32_t i = 0; i < n; i++) {
        uint16_t rc = t[i].ctr && p->recording.on ? t[i].ctr : 0;

        if (i && (t[i].flags &
                  (lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagLineStart)))
            *w++ = ' ';
        if (pp::kind_is_string_literal(t[i].kind)) {
            char *tmp = spelling;
            size_t l = 0;
            const char *s = pp::token_spell(&t[i], tmp, &l);

            for (size_t j = 0; j < l; j++) {
                /* digits are never escaped: a run starts where its first digit lands */
                while (rc && p->recording.counter_provenance[rc].offset == j) {
                    if (nr < 64) {
                        runs[nr] = rc;
                        roff[nr++] = static_cast<uint32_t>(w - b);
                    } else {
                        pp::header_cache_region_reject(p, __LINE__);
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
                pp::header_cache_region_reject(p, __LINE__);
        } else {
            for (; rc; rc = p->recording.counter_provenance[rc].next_run) {
                if (nr < 64) {
                    runs[nr] = rc;
                    roff[nr++] = static_cast<uint32_t>(w - b) +
                                 p->recording.counter_provenance[rc].offset;
                } else {
                    pp::header_cache_region_reject(p, __LINE__);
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
    out->kind = lex::LexTokenString;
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
    {.s = "[", .k = lex::LexTokenLeftSquare},
    {.s = "]", .k = lex::LexTokenRightSquare},
    {.s = "(", .k = lex::LexTokenLeftParen},
    {.s = ")", .k = lex::LexTokenRightParen},
    {.s = "{", .k = lex::LexTokenLeftBrace},
    {.s = "}", .k = lex::LexTokenRightBrace},
    {.s = ".", .k = lex::LexTokenPeriod},
    {.s = "...", .k = lex::LexTokenEllipsis},
    {.s = "&", .k = lex::LexTokenAmpersand},
    {.s = "&&", .k = lex::LexTokenAmpersandAmpersand},
    {.s = "&=", .k = lex::LexTokenAmpersandEqual},
    {.s = "*", .k = lex::LexTokenStar},
    {.s = "*=", .k = lex::LexTokenStarEqual},
    {.s = "+", .k = lex::LexTokenPlus},
    {.s = "++", .k = lex::LexTokenPlusPlus},
    {.s = "+=", .k = lex::LexTokenPlusEqual},
    {.s = "-", .k = lex::LexTokenMinus},
    {.s = "->", .k = lex::LexTokenArrow},
    {.s = "--", .k = lex::LexTokenMinusMinus},
    {.s = "-=", .k = lex::LexTokenMinusEqual},
    {.s = "~", .k = lex::LexTokenTilde},
    {.s = "!", .k = lex::LexTokenExclamation},
    {.s = "!=", .k = lex::LexTokenExclamationEqual},
    {.s = "/", .k = lex::LexTokenSlash},
    {.s = "/=", .k = lex::LexTokenSlashEqual},
    {.s = "%", .k = lex::LexTokenPercent},
    {.s = "%=", .k = lex::LexTokenPercentEqual},
    {.s = "<", .k = lex::LexTokenLess},
    {.s = "<<", .k = lex::LexTokenLessLess},
    {.s = "<=", .k = lex::LexTokenLessEqual},
    {.s = "<<=", .k = lex::LexTokenLessLessEqual},
    {.s = ">", .k = lex::LexTokenGreater},
    {.s = ">>", .k = lex::LexTokenGreaterGreater},
    {.s = ">=", .k = lex::LexTokenGreaterEqual},
    {.s = ">>=", .k = lex::LexTokenGreaterGreaterEqual},
    {.s = "^", .k = lex::LexTokenCaret},
    {.s = "^=", .k = lex::LexTokenCaretEqual},
    {.s = "|", .k = lex::LexTokenPipe},
    {.s = "||", .k = lex::LexTokenPipePipe},
    {.s = "|=", .k = lex::LexTokenPipeEqual},
    {.s = "?", .k = lex::LexTokenQuestion},
    {.s = ":", .k = lex::LexTokenColon},
    {.s = ";", .k = lex::LexTokenSemicolon},
    {.s = "=", .k = lex::LexTokenEqual},
    {.s = "==", .k = lex::LexTokenEqualEqual},
    {.s = ",", .k = lex::LexTokenComma},
    {.s = "#", .k = lex::LexTokenHash},
    {.s = "##", .k = lex::LexTokenHashHash},
    {.s = "<:", .k = lex::LexTokenLeftSquare},
    {.s = ":>", .k = lex::LexTokenRightSquare},
    {.s = "<%", .k = lex::LexTokenLeftBrace},
    {.s = "%>", .k = lex::LexTokenRightBrace},
    {.s = "%:", .k = lex::LexTokenHash},
    {.s = "%:%:", .k = lex::LexTokenHashHash},
};

/* [a-zA-Z0-9_$] and >= 0x80 */
const common::IndexedTable<uint8_t, 256> identifier_character_table =
    common::indexed_table<uint8_t, 256>({{'0', '9', 1},
                                         {'A', 'Z', 1},
                                         {'a', 'z', 1},
                                         {'_', 1},
                                         {'$', 1},
                                         {0x80, 0xff, 1}});
#undef PP_IDENTIFIER_CHARACTER_ROW

/* the kind of the single token spelled s[0..n), or -1 */
static int paste_result_classify(const char *s, size_t n, int rkind, bool raw,
                                 lex::IdentifierCharacters allowed)
{
    size_t i = 0;

    if (!n)
        return -1;
    if ((pp::character_is_identifier(static_cast<unsigned char>(s[0])) &&
         !(s[0] >= '0' && s[0] <= '9')) ||
        lex::identifier_escape_length(s, n, true, allowed)) {
        for (i = 0; i < n;) {
            size_t u = 0;

            if (pp::character_is_identifier(static_cast<unsigned char>(s[i])))
                i++;
            else if ((u = lex::identifier_escape_length(s + i, n - i, !i,
                                                        allowed)))
                i += u;
            else
                break;
        }
        if (i == n)
            return lex::LexTokenIdentifier;
        /* encoding prefix + literal */
        if (pp::kind_is_string_literal(rkind)) {
            size_t pl = i;

            /* a raw string's R belongs to the quote: LR"(x)" is prefix L */
            if (raw && pl > 1 && s[pl - 1] == 'R' && s[pl] == '"')
                pl--;
            if (s[pl] == '"' || s[pl] == '\'' || (raw && s[pl] == 'R')) {
                bool ch = s[pl] == '\'';

                if (pl == 1 && s[0] == 'L') {
                    if (ch) {
                        return lex::LexTokenWideCharacter;
                    }
                    return lex::LexTokenWideString;
                }
                if (pl == 1 && s[0] == 'u') {
                    if (ch) {
                        return lex::LexTokenUtf16Character;
                    }
                    return lex::LexTokenUtf16String;
                }
                if (pl == 1 && s[0] == 'U') {
                    if (ch) {
                        return lex::LexTokenUtf32Character;
                    }
                    return lex::LexTokenUtf32String;
                }
                if (pl == 2 && s[0] == 'u' && s[1] == '8') {
                    if (ch) {
                        return lex::LexTokenUtf8Character;
                    }
                    return lex::LexTokenUtf8String;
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
            if (size_t escape = lex::identifier_escape_length(s + i, n - i,
                                                              false, allowed)) {
                i += escape - 1;
                continue;
            }
            /* a digit separator, kept in the spelling */
            if (c == '\'' && i + 1 < n &&
                pp::character_is_identifier(
                    static_cast<unsigned char>(s[i + 1])))
                continue;
            if (!pp::character_is_identifier(c) && c != '.')
                return -1;
        }
        return lex::LexTokenNumber;
    }
    for (i = 0; i < std::size(pp::punctuator_table); i++)
        if (strlen(pp::punctuator_table[i].s) == n &&
            !memcmp(pp::punctuator_table[i].s, s, n))
            return pp::punctuator_table[i].k;
    return -1;
}

/* C++'s punctuators the lexer (shared with C) gives as two tokens and
   cxx_token joins: the kind of the first, the spelling the whole's */
static int paste_result_cxx(const char *s, size_t n, int cxx)
{
    std::string_view text(s, n);

    if (cxx >= 20 && cxx < 98 && text == "<=>")
        return lex::LexTokenLessEqual;
    if (cxx && text == ".*")
        return lex::LexTokenPeriod;
    if (cxx && text == "->*")
        return lex::LexTokenArrow;
    return -1;
}

static bool paste_is_valid(const pp::Context *p, const pp::Ptok *l,
                           const pp::Ptok *r)
{
    /* ('$' alone: the assembler's, split_dollars) */
    if ((l->kind == lex::LexTokenUnknown && l->s[0] == '$') ||
        (r->kind == lex::LexTokenUnknown && r->s[0] == '$'))
        return false;
    char *b = VALLOCA(char, l->len + r->len + 1), *w = pp::token_spell_to(b, l);

    w = pp::token_spell_to(w, r);
    auto n = static_cast<size_t>(w - b);
    return pp::paste_result_classify(
               b, n, r->kind, (r->flags & lex::LexTokenFlagRawString) != 0,
               pp::identifier_characters(p->options)) >= 0 ||
           pp::paste_result_cxx(b, n, p->options->cxx) >= 0;
}

static pp::Ptok paste_tokens(pp::Context *p, uint32_t eloc, const pp::Ptok *l,
                             const pp::Ptok *r)
{
    char *b = static_cast<char *>(
             common::region_alloc(&p->temporary_region, l->len + r->len + 24)),
         *w = nullptr;
    pp::Ptok t = *l;
    int k = 0;
    uint32_t ll = 0;

    w = pp::token_spell_to_padded(b, l); /* (24 to spare) */
    ll = static_cast<uint32_t>(w - b);
    w = pp::token_spell_to_padded(w, r);
    memset(w, 0, 17);
    bool raw = (r->flags & lex::LexTokenFlagRawString) != 0;
    k = pp::paste_result_classify(b, static_cast<size_t>(w - b), r->kind, raw,
                                  pp::identifier_characters(p->options));
    if (k < 0)
        k = pp::paste_result_cxx(b, static_cast<size_t>(w - b),
                                 p->options->cxx);
    if (p->options->no_digraphs &&
        ((w - b == 2 && ((b[0] == '<' && (b[1] == ':' || b[1] == '%')) ||
                         (b[0] == ':' && b[1] == '>') ||
                         (b[0] == '%' && (b[1] == '>' || b[1] == ':')))) ||
         (w - b == 4 && !memcmp(b, "%:%:", 4))))
        k = -1;
    bool literal = k < 0 && pp::pasted_literal(p->options->cxx, l->kind, b,
                                               static_cast<size_t>(w - b));
    if (literal)
        k = l->kind;
    if (k < 0) {
        diag::report_at(&p->diagnostics, eloc, "error",
                        "pasting formed '%.*s', an invalid preprocessing token",
                        (int)(w - b), b);
        return *l;
    }
    t.s = b;
    t.len = static_cast<uint32_t>(w - b);
    t.kind = static_cast<uint8_t>(k);
    t.flags =
        l->flags &
        (lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore |
         pp::PpTokenFlagFromMacro); /* (PP_TOKEN_FLAG_FROM_MACRO: diagnostics) */
    if (k == lex::LexTokenIdentifier) {
        t.id = port::intern_copy(b, t.len);
        /* (no text has the name: that it is no macro here is told, too) */
        if (p->prefix && !pp::prefix_hides(p)) [[unlikely]]
            pp::prefix_macro_read(p, t.id,
                                  pp::macro_table_get(p, t.id).macro());
    } else {
        t.id = 0;
    }
    if (literal)
        t.flags |= l->flags & lex::LexTokenFlagRawString;
    if (raw && k != lex::LexTokenIdentifier)
        t.flags |= lex::LexTokenFlagRawString;
    if (r->ctr && p->recording.on) [[unlikely]]
        t.ctr = pp::header_cache_counter_provenance_chain(
            p, l->ctr, 0,
            pp::header_cache_counter_provenance_chain(p, r->ctr, ll, 0));
    return t;
}

/* ---------------- expansion ---------------- */

static inline bool paste_operator_is(const pp::Ptok *t)
{
    return t->kind == lex::LexTokenHashHash &&
           !(t->flags & pp::PpTokenFlagNoPaste);
}

/* clang's maybeRemoveCommaBeforeVaArgs (gnu mode), only if the argument was elided */
static void variadic_comma_remove(pp::Context *p, size_t base, bool *ngs)
{
    if (p->scratch_token_count == base ||
        p->scratch_tokens[p->scratch_token_count - 1].kind !=
            lex::LexTokenComma)
        return;
    p->scratch_token_count--;
    if (p->scratch_token_count > base &&
        pp::paste_operator_is(&p->scratch_tokens[p->scratch_token_count - 1]))
        p->scratch_token_count--;
    *ngs = false;
}

/* append n tokens, turning ## into non-pasting ones */
static size_t tokens_append_unpasted(pp::Context *p, const pp::Ptok *t,
                                     uint32_t n)
{
    size_t first = p->scratch_token_count;
    pp::Ptok *w = p->scratch_tokens + first;

    if (n > PP_SCRATCH_TOKENS_MAX - p->scratch_token_count) [[unlikely]] {
        diag::report_at(&p->diagnostics, 0, "fatal error",
                        "macro expansion too large");
    }
    for (uint32_t i = 0; i < n; i++) {
        w[i] = t[i];
        if (t[i].kind == lex::LexTokenHashHash) [[unlikely]]
            w[i].flags |= pp::PpTokenFlagNoPaste;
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
    const uint32_t *pidx = m->parameter_indices;
    uint32_t np = m->parameter_count;
    bool ngs = *ngsp, va = m->flags & pp::PpMacroFlagVariadic;
    pp::Ptok t{};

    bool special = m->flags & (pp::PpMacroFlagVaOpt | pp::PpMacroFlagHasHash);
    bool owed = false; /* a space before an empty first operand of ## */

    for (uint32_t i = from; i < to; i++) {
        const lex::Token *cur = &body[i];
        uint32_t k = 0;
        if (pidx) {
            k = pidx[i];
        } else {
            k = 0;
        }
        bool before_nonempty = false, before = false, after = false;

        if (i && (cur->flags & lex::LexTokenFlagSpaceBefore))
            ngs = true;
        if (!special)
            goto plain; /* no __VA_OPT__, no '#' */
        if (cur->kind == lex::LexTokenIdentifier && cur->id == cc::KwVaOpt &&
            va) [[unlikely]] {
            i = pp::va_opt_expand(p, m, a, i, to, base, eloc, &ngs, false);
            continue;
        }
        if (cur->kind == lex::LexTokenHash &&
            m->kind == pp::PpMacroFunctionLike && i + 1 < to &&
            body[i + 1].kind == lex::LexTokenIdentifier &&
            body[i + 1].id == cc::KwVaOpt && va) [[unlikely]] {
            i = pp::va_opt_expand(p, m, a, i + 1, to, base, eloc, &ngs, true);
            continue;
        }
        if (cur->kind == lex::LexTokenHash &&
            m->kind == pp::PpMacroFunctionLike && i + 1 < to && pidx &&
            pidx[i + 1]) {
            uint32_t j = pidx[i + 1] - 1;

            pp::macro_argument_stringify(p, a->tokens + a->starts[j],
                                         a->lengths[j], &t);
            t.loc = eloc;
            if (ngs)
                t.flags |= lex::LexTokenFlagSpaceBefore;
            pp::scratch_token_push(p, &t);
            i++;
            ngs = false;
            continue;
        }
    plain:
        if (!k) {
            pp::Ptok *w = nullptr;

            if (p->scratch_token_count == PP_SCRATCH_TOKENS_MAX) [[unlikely]] {
                diag::report_at(&p->diagnostics, 0, "fatal error",
                                "macro expansion too large");
            }
            w = &p->scratch_tokens[p->scratch_token_count++];
            pp::token_fill_from_lexer(w, cur, m->source, eloc);
            w->flags = (w->flags & ~(lex::LexTokenFlagLineStart |
                                     lex::LexTokenFlagSpaceBefore)) |
                       (ngs ? lex::LexTokenFlagSpaceBefore : 0) |
                       pp::PpTokenFlagFromMacro;
            ngs = false;
            if (cur->kind != lex::LexTokenHashHash)
                owed = false;
            continue;
        }
        before_nonempty = p->scratch_token_count > base &&
                          pp::paste_operator_is(
                              &p->scratch_tokens[p->scratch_token_count - 1]);
        before = i && body[i - 1].kind == lex::LexTokenHashHash;
        after = i + 1 < to && body[i + 1].kind == lex::LexTokenHashHash;
        k--;
        if (!before && !after) {
            const pp::Ptok *at = a->preexpanded[k];
            uint32_t an = a->preexpanded_lengths[k];

            if (an) {
                size_t f = pp::tokens_append_unpasted(p, at, an);

                p->scratch_tokens[f].flags =
                    (p->scratch_tokens[f].flags &
                     ~(lex::LexTokenFlagLineStart |
                       lex::LexTokenFlagSpaceBefore)) |
                    (ngs ? lex::LexTokenFlagSpaceBefore : 0);
                ngs = false;
                owed = false;
            }
            continue;
        }
        /* operand of ##: the unexpanded argument */
        if (a->lengths[k]) {
            bool pseudo = false;
            size_t f = 0;

            if (before_nonempty && p->scratch_token_count - base >= 2 &&
                p->scratch_tokens[p->scratch_token_count - 2].kind ==
                    lex::LexTokenComma &&
                va && k == np - 1) {
                pseudo = true; /* GNU ", ## __VA_ARGS__" with arguments */
                p->scratch_token_count--;
            }
            f = pp::tokens_append_unpasted(p, a->tokens + a->starts[k],
                                           a->lengths[k]);
            /* clang: unexpanded argument tokens take the expansion's location */
            for (size_t j = f; j < p->scratch_token_count; j++)
                p->scratch_tokens[j].loc = eloc,
                p->scratch_tokens[j].flags |= pp::PpTokenFlagFromMacro;
            /* clang: no space after a ## ("A ## ARG"): an assembler's invalid paste stays ". ## foo" -> ".foo" */
            if (!pseudo)
                p->scratch_tokens[f].flags =
                    (p->scratch_tokens[f].flags &
                     ~(lex::LexTokenFlagLineStart |
                       lex::LexTokenFlagSpaceBefore)) |
                    (owed || (ngs && !before) ? lex::LexTokenFlagSpaceBefore
                                              : 0);
            ngs = false;
            owed = false;
            continue;
        }
        /* empty operand: placemarker */
        if (after) {
            /* clang: the space before it goes to what it would be pasted on */
            owed = owed || (ngs && !before);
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

/* the ## operators of the scratch tokens from base on, left to right */
static void scratch_tokens_paste(pp::Context *p, size_t base, uint32_t eloc)
{
    size_t w = base, e = p->scratch_token_count;

    for (size_t i = base; i < e;) {
        pp::Ptok cur{};

        if (!(i + 2 < e && pp::paste_operator_is(&p->scratch_tokens[i + 1]))) {
            /* not pasted: stays (moves down once something was) */
            if (w != i)
                p->scratch_tokens[w] = p->scratch_tokens[i];
            w++, i++;
            continue;
        }
        cur = p->scratch_tokens[i++];

        while (i + 1 < e && pp::paste_operator_is(&p->scratch_tokens[i])) {
            pp::Ptok r2{};

            if (p->options->asm_mode &&
                !pp::paste_is_valid(p, &cur, &p->scratch_tokens[i + 1])) {
                /* assembler: an invalid paste leaves both tokens */
                p->scratch_tokens[w++] = cur;
                cur = p->scratch_tokens[i + 1];
                i += 2;
                continue;
            }
            r2 = pp::paste_tokens(p, eloc, &cur, &p->scratch_tokens[i + 1]);
            cur = r2;
            if (cur.kind == lex::LexTokenHashHash)
                cur.flags |= pp::PpTokenFlagNoPaste;
            i += 2;
        }
        p->scratch_tokens[w++] = cur;
    }
    p->scratch_token_count = w;
}

/* whether the ## chain of the replacement list that starts (step 1) or ends
   (step -1) at body[at], inside [from, to), is a parameter with only empty
   arguments: it left a placemarker ([cpp.concat]), which an outer ## takes instead of a token */
static bool placemarker_at(const pp::Macro *m, const pp::MacroArguments *a,
                           uint32_t at, int step, uint32_t from, uint32_t to)
{
    const lex::Token *body = m->body;
    if (!m->parameter_indices || from >= to)
        return false;
    for (int64_t j = at;; j += 2 * step) {
        uint32_t k = m->parameter_indices[j];
        int64_t next = j + 2 * step;

        if (!k || a->lengths[k - 1] ||
            (j > 0 && body[j - 1].kind == lex::LexTokenHash))
            return false;
        if (next < from || next >= to ||
            body[j + step].kind != lex::LexTokenHashHash)
            return true;
    }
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
    bool before = i && body[i - 1].kind == lex::LexTokenHashHash && !str;

    for (; e < to; e++) {
        if (body[e].kind == lex::LexTokenLeftParen)
            depth++;
        else if (body[e].kind == lex::LexTokenRightParen && !depth--)
            break;
    }
    if (i + 1 >= to || body[i + 1].kind != lex::LexTokenLeftParen || e >= to) {
        diag::report_at(&p->diagnostics, eloc, "error",
                        "__VA_OPT__ must be followed by a parenthesized list");
        return to;
    }
    if (!a->preexpanded_state[k])
        pp::macro_argument_preexpand(p, a, k, false);
    bool trailing_placemarker = false;

    if (a->preexpanded_lengths[k]) {
        bool ngs = false;

        pp::macro_body_substitute_range(p, m, a, b, e, start, eloc, &ngs);
        /* its ## operators are applied before # and an outer ## see it */
        if (m->flags & pp::PpMacroFlagPaste)
            pp::scratch_tokens_paste(p, start, eloc);
        /* a placemarker at either end: the outer ## has nothing to paste */
        if (!str && before && p->scratch_token_count > start &&
            pp::placemarker_at(m, a, b, 1, b, e) && start > base &&
            pp::paste_operator_is(&p->scratch_tokens[start - 1])) {
            size_t n = p->scratch_token_count - start;

            memmove(&p->scratch_tokens[start - 1], &p->scratch_tokens[start],
                    n * sizeof(pp::Ptok));
            p->scratch_token_count--;
            start--;
        }
        if (!str && p->scratch_token_count > start && e + 1 < to &&
            body[e + 1].kind == lex::LexTokenHashHash && e > b &&
            pp::placemarker_at(m, a, e - 1, -1, b, e))
            trailing_placemarker = true;
    }
    if (str) {
        pp::Ptok t{};
        uint32_t n = 0;
        const pp::Ptok *r = pp::scratch_tokens_take(p, start, &n);

        pp::macro_argument_stringify(p, r, n, &t);
        t.loc = eloc;
        if (*ngsp)
            t.flags |= lex::LexTokenFlagSpaceBefore;
        pp::scratch_token_push(p, &t);
    } else if (p->scratch_token_count == start) {
        /* placemarker: a ## pm ## d is a ## d; pm ## d is d; a ## pm is a */
        if (e + 1 < to && body[e + 1].kind == lex::LexTokenHashHash)
            e++;
        else if (before && p->scratch_token_count > base &&
                 pp::paste_operator_is(
                     &p->scratch_tokens[p->scratch_token_count - 1]))
            p->scratch_token_count--;
    } else {
        /* a leading placemarker: the first token's own space stays */
        unsigned own = 0;

        if (pp::placemarker_at(m, a, b, 1, b, e))
            own = p->scratch_tokens[start].flags & lex::LexTokenFlagSpaceBefore;
        p->scratch_tokens[start].flags = static_cast<uint8_t>(
            (p->scratch_tokens[start].flags &
             ~(lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore)) |
            (*ngsp ? lex::LexTokenFlagSpaceBefore : 0) | own);
    }
    /* (nothing came out: the space before it stays for what follows) */
    if (str || p->scratch_token_count != start)
        *ngsp = false;
    if (trailing_placemarker) {
        e++; /* the outer ##: what follows is not pasted */
        *ngsp = true;
    }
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
    const uint32_t *pidx = m->parameter_indices;
    const char *src = m->source;
    uint32_t nb = m->body_count, n = 0;
    bool ngs = false;
    pp::Ptok *r = nullptr, *w = nullptr;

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
            p->comment_starts_line |= nf & lex::LexTokenFlagLineStart,
            p->line_start_name_active =
                p->line_start_name_active &&
                p->line_start_context_depth != p->context_depth;
        return;
    }
    r = w = static_cast<pp::Ptok *>(
        common::region_alloc(&p->temporary_region, n * sizeof(pp::Ptok)));
    for (uint32_t i = 0; i < nb; i++) {
        const lex::Token *cur = &body[i];
        uint32_t k = 0;
        if (pidx) {
            k = pidx[i];
        } else {
            k = 0;
        }

        if (i && (cur->flags & lex::LexTokenFlagSpaceBefore))
            ngs = true;
        if (!k) {
            pp::token_fill_from_lexer(w, cur, src, eloc);
            w->flags = (w->flags & ~(lex::LexTokenFlagLineStart |
                                     lex::LexTokenFlagSpaceBefore)) |
                       (w == r ? nf
                        : ngs  ? lex::LexTokenFlagSpaceBefore
                               : 0) |
                       pp::PpTokenFlagFromMacro;
            ngs = false;
            w++;
            continue;
        }
        {
            const pp::Ptok *at = a->preexpanded[k - 1];
            uint32_t an = a->preexpanded_lengths[k - 1];

            if (!an)
                continue;
            for (uint32_t j = 0; j < an; j++) {
                w[j] = at[j];
                if (at[j].kind == lex::LexTokenHashHash) [[unlikely]]
                    w[j].flags |= pp::PpTokenFlagNoPaste;
            }
            w->flags = (w->flags & ~(lex::LexTokenFlagLineStart |
                                     lex::LexTokenFlagSpaceBefore)) |
                       (w == r ? nf
                        : ngs  ? lex::LexTokenFlagSpaceBefore
                               : 0);
            ngs = false;
            w += an;
        }
    }
    pp::context_tokens_push(
        p, r, n, m->name, 0,
        0); /* r[0] took the name's SOL/SPACE (the context's "first") */
    p->contexts[p->context_depth - 1].trailing_space = ngs;
    p->contexts[p->context_depth - 1].location = eloc;
    pp::macro_table_disable(p, m->name);
}

static int macro_body_substitute(pp::Context *p, const pp::Macro *m,
                                 const pp::Ptok *name, pp::MacroArguments *a,
                                 uint32_t eloc)
{
    const lex::Token *body = m->body;
    const uint32_t *pidx = m->parameter_indices;
    uint32_t nb = m->body_count, n = 0;
    uint8_t nf = name->flags &
                 (lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore);
    bool ngs = false;
    size_t base = 0;
    pp::Ptok *r = nullptr;

    if (a && !(m->flags & (pp::PpMacroFlagPaste | pp::PpMacroFlagVaOpt |
                           pp::PpMacroFlagHasHash))) {
        pp::macro_body_substitute_simple(p, m, a, nf, eloc);
        return 0;
    }
    /* pre-expand first: it pushes contexts and uses sv */
    if (a && pidx) {
        for (uint32_t i = 0; i < nb; i++) {
            uint32_t k = pidx[i];

            if (!k || a->preexpanded_state[k - 1])
                continue;
            if (i && body[i - 1].kind == lex::LexTokenHash)
                continue;
            if ((i && body[i - 1].kind == lex::LexTokenHashHash) ||
                (i + 1 < nb && body[i + 1].kind == lex::LexTokenHashHash))
                continue;
            pp::macro_argument_preexpand(p, a, k - 1, true);
        }
    }
    base = p->scratch_token_count;
    pp::macro_body_substitute_range(p, m, a, 0, nb, base, eloc, &ngs);
    /* token pasting, left to right */
    if (m->flags & pp::PpMacroFlagPaste)
        pp::scratch_tokens_paste(p, base, name->loc);
    r = pp::scratch_tokens_take(p, base, &n);
    if (!n) {
        p->owed_spacing |= nf,
            p->comment_starts_line |= nf & lex::LexTokenFlagLineStart,
            p->line_start_name_active =
                p->line_start_name_active &&
                p->line_start_context_depth != p->context_depth;
        return 0;
    }
    /* the context's "first" (the name's SOL/SPACE), applied now: r is ours */
    r[0].flags = (r[0].flags & ~(lex::LexTokenFlagLineStart |
                                 lex::LexTokenFlagSpaceBefore)) |
                 nf;
    pp::context_tokens_push(p, r, n, m->name, 0, 0);
    p->contexts[p->context_depth - 1].trailing_space = ngs;
    p->contexts[p->context_depth - 1].location = eloc;
    pp::macro_table_disable(p, m->name);
    return 0;
}

/* clang's isTrivialSingleTokenExpansion */
static bool macro_is_trivial(pp::Context *p, const pp::Macro *m)
{
    const lex::Token *v = &m->body[0];
    pp::MacroEntry e;

    if (v->kind != lex::LexTokenIdentifier)
        return true;
    e = pp::macro_read(p, v->id);
    if (e && !e.disabled() && v->id != m->name)
        return false;
    if (m->kind == pp::PpMacroObjectLike)
        return true;
    return !m->parameter_indices || !m->parameter_indices[0];
}

static void macro_single_token_expand(pp::Context *p, const pp::Macro *m,
                                      pp::Ptok *t, uint8_t nf, uint32_t eloc)
{
    pp::MacroEntry e;

    pp::token_fill_from_lexer(t, &m->body[0], m->source, eloc);
    t->flags |= pp::PpTokenFlagFromMacro;
    t->flags = (t->flags &
                ~(lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore)) |
               nf;
    if (t->kind == lex::LexTokenIdentifier && (e = pp::macro_read(p, t->id)) &&
        (e.disabled() || e.macro() == m))
        t->flags |= pp::PpTokenFlagNoExpand;
}

/* -E text: before a macro name read from a file is expanded (its column, -C's comments) */
static VNOINLINE VCOLD void macro_text_position_note(pp::Context *p,
                                                     pp::Ptok *t)
{
    pp::PpContext *fc = &p->contexts[p->context_depth - 1];

    p->expansion_location =
        t->loc; /* clang's expansion location: where the outermost name is */
    if ((t->flags &
         (lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore)) ==
            (lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore) &&
        !p->line_start_name_active && pp::token_column(p, t->loc) == 1)
        t->flags &=
            ~lex::
                LexTokenFlagSpaceBefore; /* clang: a line break is no leading space */
    if ((p->output_text_mode > 1) && !(t->flags & pp::PpTokenFlagFromMacro) &&
        p->files[fc->file_index].comment_position &&
        t->s >= p->files[fc->file_index].comment_position &&
        t->s < fc->source + fc->lex_file->size) [[unlikely]] {
        pp::comments_flush(
            p, fc,
            t->s); /* -C: the comments before it, not those in its arguments */
        p->files[fc->file_index].comment_position = t->s + t->len;
        if (p->previous_end == t->s)
            t->flags &=
                ~lex::LexTokenFlagSpaceBefore; /* right after a comment */
    }
}

/* expand macro m named by t; 1 if t now holds the result token, 2 if the next raw one */
int macro_expand(pp::Context *p, const pp::Macro *m, pp::Ptok *t)
{
    pp::MacroArguments a{};
    pp::Ptok rp{};

    if (p->output_text_mode && !p->in_directive &&
        p->contexts[p->context_depth - 1].type == pp::PpContextFile)
        [[unlikely]]
        pp::macro_text_position_note(p, t);
    uint8_t nf =
        t->flags & (lex::LexTokenFlagLineStart | lex::LexTokenFlagSpaceBefore);

    if ((nf & lex::LexTokenFlagLineStart) && !p->line_start_name_active &&
        !p->in_directive &&
        p->contexts[p->context_depth - 1].type == pp::PpContextFile)
        p->line_start_location = t->loc, p->line_start_name_active = 1,
        p->line_start_context_depth = p->context_depth;

    if (!p->unused_macros.empty()) [[unlikely]]
        pp::unused_macro_used(p, m->name);
    if (p->prefix) [[unlikely]]
        pp::prefix_macro_read(p, m->name, m);
    if (m->kind == pp::PpMacroBuiltin)
        return pp::builtin_macro_expand(p, m, t);
    if (m->kind == pp::PpMacroObjectLike) {
        pp::PpContext *c = nullptr;

        if (!m->body_count) {
            p->owed_spacing |= nf,
                p->comment_starts_line |= nf & lex::LexTokenFlagLineStart,
                p->line_start_name_active =
                    p->line_start_name_active &&
                    p->line_start_context_depth != p->context_depth;
            return 0;
        }
        if (m->body_count == 1 && pp::macro_is_trivial(p, m)) {
            pp::macro_single_token_expand(p, m, t, nf, t->loc);
            return 1;
        }
        if (m->flags & pp::PpMacroFlagPaste)
            return pp::macro_body_substitute(p, m, t, nullptr, t->loc);
        c = pp::context_push(p);
        c->type = pp::PpContextLexed;
        c->lexed_tokens = m->body;
        c->count = m->body_count;
        c->source = m->source;
        c->location = t->loc;
        c->macro_to_enable = m->name;
        pp::macro_table_disable(p, m->name);
        /* its first token, as pp_token_raw_next() would read it next (the context's "first" applied) */
        c->index = 1;
        pp::token_fill_from_lexer(t, &m->body[0], m->source, c->location);
        t->flags = (t->flags & ~(lex::LexTokenFlagLineStart |
                                 lex::LexTokenFlagSpaceBefore)) |
                   nf | p->owed_spacing;
        p->owed_spacing = 0;
        return 2;
    }
    bool in_file = p->contexts[p->context_depth - 1].type == pp::PpContextFile;
    if (!pp::macro_arguments_collect(p, m, t, &a, &rp))
        return pp::macro_arguments_collect_fail(t, &rp);
    if (in_file) {
        p->invocation_name = t->loc;
        p->invocation_end = rp.loc;
    }
    if (p->output_text_mode > 1) [[unlikely]]
        pp::comments_skip_to(
            p, &rp); /* -C: comments in macro arguments are dropped */
    if (!m->body_count) {
        p->scratch_token_count = a.base;
        p->owed_spacing |= nf,
            p->comment_starts_line |= nf & lex::LexTokenFlagLineStart,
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

} // extern "C++"
