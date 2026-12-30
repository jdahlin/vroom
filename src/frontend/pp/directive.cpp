/* vcc preprocessor: directives: conditionals, #pragma, #line, the dispatcher */
module;

#include <initializer_list>
#include "port/cpu.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* ---------------- directives ---------------- */

/* -Wextra-tokens: tokens after a conditional's (or #undef's) operands */
static void directive_extra_tokens_location(pp::Context *p, uint32_t loc,
                                            const char *name, int nl)
{
    diag::Span r = {.b = loc, .e = loc};
    diag::Fixit fx = {.b = loc, .e = loc, .s = "//", .app = 0};
    diag::Info di = {.what = "warning",
                     .loc = loc,
                     .r = &r,
                     .nr = 0,
                     .fx = &fx,
                     .nfx = 1,
                     .ms = nullptr,
                     .mlen = 0};

    diag::warning_report(&p->diagnostics, "extra-tokens", true, nullptr, &di,
                         "extra tokens at end of #%.*s directive", nl, name);
}

VNOINLINE void directive_extra_token_warn(pp::Context *p,
                                          const pp::PpContext *c, uint32_t name,
                                          uint32_t i)
{
    uint32_t loc = c->location + c->lexed_tokens[i].off;
    diag::Span r = {.b = loc, .e = loc};
    diag::Fixit fx = {.b = loc, .e = loc, .s = "//", .app = 0};
    diag::Info di = {.what = "warning",
                     .loc = loc,
                     .r = &r,
                     .nr = 0,
                     .fx = &fx,
                     .nfx = 1,
                     .ms = nullptr,
                     .mlen = 0};
    const lex::Token *n = &c->lexed_tokens[name];

    diag::warning_report(&p->diagnostics, "extra-tokens", true, nullptr, &di,
                         "extra tokens at end of #%.*s directive",
                         static_cast<int>(n->len), c->source + n->off);
}

static void directive_extra_token_at_warn(pp::Context *p,
                                          const pp::PpContext *c,
                                          const pp::DirectiveSpan *d,
                                          uint32_t i)
{
    pp::directive_extra_token_warn(p, c, d->hash_token + 1, i);
}

static inline void directive_extra_tokens_check(pp::Context *p,
                                                const pp::PpContext *c,
                                                const pp::DirectiveSpan *d)
{
    uint32_t i = 0;

    switch (d->kind) {
    case pp::PpDirectiveElse:
    case pp::PpDirectiveEndif:
        i = d->hash_token + 2;
        break;
    case pp::PpDirectiveIfdef:
    case pp::PpDirectiveIfndef:
    case pp::PpDirectiveElifdef:
    case pp::PpDirectiveElifndef:
    case pp::PpDirectiveUndef:
        i = d->hash_token + 3;
        if (d->hash_token + 2 >= d->end_token ||
            c->lexed_tokens[d->hash_token + 2].kind != lex::LexTokenIdentifier)
            return;
        break;
    default:
        return;
    }
    if (i < d->end_token) [[unlikely]]
        pp::directive_extra_token_at_warn(p, c, d, i);
}

static bool conditional_is_true(pp::Context *p, const pp::PpContext *c,
                                const pp::DirectiveSpan *d)
{
    uint32_t b = d->hash_token + 2;

    switch (d->kind) {
    case pp::PpDirectiveIfdef:
    case pp::PpDirectiveIfndef:
    case pp::PpDirectiveElifdef:
    case pp::PpDirectiveElifndef: {
        bool def = false;

        if (b >= d->end_token ||
            c->lexed_tokens[b].kind != lex::LexTokenIdentifier) {
            diag::report_at(&p->diagnostics,
                            c->location + c->lexed_tokens[d->hash_token].off,
                            "error", "macro name missing");
            return false;
        }
        if (pp::alternative_token_macro_name(
                p, c->lexed_tokens[b].id, c->location + c->lexed_tokens[b].off))
            return false;
        def = pp::macro_is_defined(p, c->lexed_tokens[b].id);
        if ((d->kind == pp::PpDirectiveIfdef ||
             d->kind == pp::PpDirectiveElifdef)) {
            return def;
        }
        return !def;
    }
    default:
        return pp::if_evaluate(p, c, b, d->end_token);
    }
}

/* in a false group: run on from directive k to the group that is taken */
/* -C: the comments before directive line [b, e) are printed, those in it dropped */
static VNOINLINE VCOLD void directive_comments_flush(pp::Context *p,
                                                     pp::PpContext *c,
                                                     uint32_t b, uint32_t e)
{
    if (!p->collecting_arguments) /* in macro arguments they are dropped */
        pp::comments_flush(p, c, c->source + c->lexed_tokens[b].off);
    p->files[c->file_index].comment_position = pp::comment_line_end(
        c->source + c->lexed_tokens[e - 1].off + c->lexed_tokens[e - 1].len);
}

static void conditional_group_skip(pp::Context *p, pp::PpContext *c, uint32_t k)
{
    const pp::DirectiveSpan *dir = c->skeleton->directives;
    const uint32_t after = c->index ? c->index - 1 : 0;

    for (;;) {
        const pp::DirectiveSpan *d = &dir[k];

        pp::directive_extra_tokens_check(p, c, d);
        if ((d->kind == pp::PpDirectiveElif ||
             d->kind == pp::PpDirectiveElifdef ||
             d->kind == pp::PpDirectiveElifndef) &&
            !pp::conditional_is_true(p, c, d)) {
            k = d->next_in_group;
            continue;
        }
        if (p->options->verify_prefix_count) [[unlikely]]
            pp::verify_skip(p, c, after, d->hash_token);
        if (pp::warning_is_possible(p, pp::PpWarningInvalidUtf8)) [[unlikely]]
            pp::comment_encoding_skip(p, c, after, d->hash_token);
        c->index = d->end_token;
        c->next_directive = k + 1;
        if (p->output_text_mode > 1)
            [[unlikely]] /* -C: nothing skipped is printed */
            p->files[c->file_index].comment_position = pp::comment_line_end(
                c->source + c->lexed_tokens[c->index - 1].off +
                c->lexed_tokens[c->index - 1].len);
        return;
    }
}

/*
 * Parse "#define" tokens vt[b, e) into *m (pidx in memory from mem).
 * Returns 0, or an error message (*eoff: the token it is at).
 */
const char *define_parse(const lex::Token *vt, uint32_t b, uint32_t e,
                         pp::Macro *m, void *(*mem)(void *, size_t), void *mc,
                         uint32_t *eoff)
{
    /* (C++ asks for 256, [implimits]; clang has no limit) */
    common::Owned<common::vector<
        uint32_t, common::InlineAllocator<256 * sizeof(uint32_t)>>>
        params;
    uint32_t i = b + 1;
    uint32_t *pidx = nullptr;
    bool va = false;

    memset(m, 0, sizeof(*m));
    m->name = vt[b].id;
    m->kind = pp::PpMacroObjectLike;
    *eoff = b;
    if (i < e && vt[i].kind == lex::LexTokenLeftParen &&
        !(vt[i].flags & lex::LexTokenFlagSpaceBefore)) {
        m->kind = pp::PpMacroFunctionLike;
        i++;
        if (i < e && vt[i].kind == lex::LexTokenRightParen) {
            i++;
        } else {
            for (;;) {
                if (i >= e)
                    return "invalid macro parameter list";
                if (vt[i].kind == lex::LexTokenEllipsis) {
                    params.push_back(cc::KwVaArgs);
                    va = true;
                    i++;
                } else if (vt[i].kind == lex::LexTokenIdentifier) {
                    params.push_back(vt[i++].id);
                    if (i < e && vt[i].kind == lex::LexTokenEllipsis) {
                        va = true; /* GNU named variadic */
                        i++;
                    }
                } else {
                    return "invalid macro parameter list";
                }
                if (i < e && vt[i].kind == lex::LexTokenRightParen && (i++, 1))
                    break;
                if (va || i >= e || vt[i].kind != lex::LexTokenComma)
                    return "invalid macro parameter list";
                i++;
            }
        }
    }
    m->body = vt + i;
    m->body_count = e - i;
    if (m->kind == pp::PpMacroFunctionLike) {
        m->parameter_list = vt + b + 1;
        m->parameter_list_count = i - b - 1;
    }
    m->parameter_count = params.size();
    if (va)
        m->flags |= pp::PpMacroFlagVariadic;
    for (uint32_t j = i; j < e; j++) {
        if (vt[j].kind == lex::LexTokenHashHash)
            m->flags |= pp::PpMacroFlagPaste;
        if (vt[j].kind == lex::LexTokenIdentifier && vt[j].id == cc::KwVaOpt)
            m->flags |= pp::PpMacroFlagVaOpt;
        if (vt[j].kind == lex::LexTokenHash)
            m->flags |= pp::PpMacroFlagHasHash;
        if (vt[j].kind == lex::LexTokenUnknown)
            m->flags |= pp::PpMacroFlagUnknownToken;
    }
    if (m->body_count &&
        (m->body[0].kind == lex::LexTokenHashHash ||
         m->body[m->body_count - 1].kind == lex::LexTokenHashHash))
        return "'##' cannot appear at either end of a macro expansion";
    if (!params.empty()) {
        pidx = static_cast<uint32_t *>(
            mem(mc, sizeof(uint32_t) * (m->body_count + 1)));
        for (uint32_t j = 0; j < m->body_count; j++) {
            pidx[j] = 0;
            if (m->body[j].kind != lex::LexTokenIdentifier)
                continue;
            for (uint32_t k = 0; k < params.size(); k++)
                if (params[k] == m->body[j].id) {
                    pidx[j] = k + 1;
                    break;
                }
        }
        m->parameter_indices = pidx;
    }
    if (m->kind == pp::PpMacroFunctionLike)
        for (uint32_t j = 0; j < m->body_count; j++)
            if (m->body[j].kind == lex::LexTokenHash &&
                !(j + 1 < m->body_count && pidx && pidx[j + 1]) &&
                !(j + 1 < m->body_count &&
                  m->body[j + 1].kind == lex::LexTokenIdentifier &&
                  m->body[j + 1].id == cc::KwVaOpt)) {
                m->flags |= pp::PpMacroFlagBadHash;
                *eoff = i + j;
                break;
            }
    return nullptr;
}

void *memory_permanent_allocate(void *a, size_t n)
{
    return common::region_alloc(static_cast<common::Region *>(a), n);
}
void *memory_shared_allocate(void *a, size_t n)
{
    (void)a;
    return pp::shared_allocate(n);
}

/* the macro name in ("NAME") of push_macro/pop_macro, or 0 */
static uint32_t pragma_macro_name_read(const char *s, size_t n)
{
    const char *e = s + n, *q = nullptr;

    while (s < e && *s != '"')
        s++;
    if (s == e)
        return 0;
    s++;
    q = static_cast<const char *>(memchr(s, '"', static_cast<size_t>(e - s)));
    if (!q || q == s)
        return 0;
    {
        char *b = VALLOCA(char, static_cast<size_t>(q - s) + 17);

        memcpy(b, s, static_cast<size_t>(q - s));
        memset(b + (q - s), 0, 17);
        return port::intern_copy(b, static_cast<size_t>(q - s));
    }
}

static bool poison_word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_' || c == '$';
}

/* #pragma GCC poison NAME...: a name that is a macro now is warned about (the
   use of a poisoned name is not diagnosed here) */
static void pragma_poison_warn(pp::Context *p, const char *text, const char *s,
                               const char *e, uint32_t sloc, uint32_t loc)
{
    while (s < e) {
        if (!poison_word_char(*s) || (*s >= '0' && *s <= '9')) {
            s++;
            continue;
        }
        const char *const w = s;

        while (s < e && poison_word_char(*s))
            s++;
        auto n = static_cast<size_t>(s - w);
        auto *b = VALLOCA(char, n + 17);

        memcpy(b, w, n);
        memset(b + n, 0, 17);
        if (pp::macro_read(p, port::intern_copy(b, n)).macro()) {
            pp::header_cache_region_reject(
                p, __LINE__); /* (a replay would not warn) */
            uint32_t at = loc;

            if (sloc)
                at = sloc + static_cast<uint32_t>(w - text);
            diag::report_at(&p->diagnostics, at, "warning",
                            "poisoning existing macro");
        }
    }
}

static bool pragma_word_match(const char **s, const char *e, const char *w)
{
    const char *q = *s;
    size_t n = strlen(w);

    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    if (static_cast<size_t>(e - q) < n || memcmp(q, w, n) ||
        (q + n < e &&
         pp::character_is_identifier(static_cast<unsigned char>(q[n]))))
        return false;
    *s = q + n;
    return true;
}

/* #pragma GCC warning/error: ("msg") or "msg" from q to e, at loc (the word) */
static VCOLD VNOINLINE void pragma_message_run(pp::Context *p, bool err,
                                               const char *q, const char *e,
                                               uint32_t loc)
{
    const char *b = nullptr, *m = nullptr;
    bool par = false;
    diag::Info d = {.what = err ? "error" : "warning",
                    .loc = loc,
                    .r = nullptr,
                    .nr = 0,
                    .fx = nullptr,
                    .nfx = 0,
                    .ms = nullptr,
                    .mlen = 0};

    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    if (q < e && *q == '(')
        par = true, q++;
    while (q < e && (*q == ' ' || *q == '\t'))
        q++;
    if (q >= e || *q != '"')
        goto bad;
    b = ++q;
    while (q < e && *q != '"') {
        if (*q == '\\') {
            q += 2;
        } else {
            q += 1;
        }
    }
    if (q >= e)
        goto bad;
    m = q++;
    if (par) {
        while (q < e && (*q == ' ' || *q == '\t'))
            q++;
        if (q >= e || *q != ')')
            goto bad;
    }
    if (err) {
        diag::next_id = "err_pragma_message";
    } else {
        diag::next_id = "warn_pragma_message";
    }
    if (err)
        diag::report_extended(&p->diagnostics, &d, "%.*s",
                              static_cast<int>(m - b), b);
    else if (!diag::warning_report(&p->diagnostics, "#pragma-messages", true,
                                   nullptr, &d, "%.*s", static_cast<int>(m - b),
                                   b))
        diag::next_id = nullptr; /* (off: no record took it) */
    return;
bad:
    d.what = "error";
    const char *selected = nullptr;
    if (err) {
        selected = "error";
    } else {
        selected = "warning";
    }
    diag::report_extended(&p->diagnostics, &d,
                          "pragma %s requires parenthesized string", selected);
}

/* the pragma's operands are macro-expanded ([impl.clang]: its handlers of
   those that the front ends act on; #pragma STDC's and GCC's are not) */
static bool pragma_expands(const char **q, const char *e)
{
    bool matched = false;

    for (const char *name : {"pack", "weak", "redefine_extname", "ms_struct",
                             "align", "options", "vtordisp"})
        matched = matched || pp::pragma_word_match(q, e, name);
    return matched;
}

/* the identifier's number (a frame of its own: callers loop over a line) */
static VNOINLINE uint32_t pragma_word_id(const char *w, size_t n)
{
    auto *b = VALLOCA(char, n + 17);

    memcpy(b, w, n);
    memset(b + n, 0, 17);
    return port::intern_copy(b, n);
}

static bool pragma_names_macro(pp::Context *p, const char *s, const char *e)
{
    bool found = false;

    while (s < e) {
        const char *const w = s;

        while (s < e && poison_word_char(*s))
            s++;
        if (s == w)
            s++;
        else if (*w < '0' || *w > '9')
            found =
                pp::macro_read(p, pragma_word_id(w, static_cast<size_t>(s - w)))
                    .macro() ||
                found;
    }
    return found;
}

/* out, the pragma whose operands are out->s + operands .., with them expanded */
static void pragma_operands_expand(pp::Context *p, pp::Ptok *out,
                                   uint32_t operands)
{
    const char *const text = out->s + operands;
    uint32_t const length = out->len - operands;
    int const depth = p->context_depth;
    common::Owned<common::vector<char>> made;

    if (!pp::pragma_names_macro(p, text, text + length))
        return;
    pp::header_cache_region_reject(
        p, __LINE__); /* (a replay would keep the text) */
    const lex::File &lexed =
        *pp::text_file_share(p, "<scratch space>", text, length);
    pp::PpContext line{};
    line.lexed_tokens = lexed.tok;
    line.source = lexed.src;
    line.location = out->loc;
    pp::context_directive_line_push(p, &line, 0, lexed.ntok);
    p->contexts[p->context_depth - 1].location_per_token = 0;
    p->in_directive++;
    for (pp::Ptok t{};;) {
        pp::token_expanded_next(p, &t);
        if (t.kind == lex::LexTokenEof)
            break;
        made.push_back(' ');
        size_t const before = made.size();
        made.resize_for_overwrite(before + t.len + 1);
        const char *const end = pp::token_spell_to(made.data() + before, &t);
        made.resize(static_cast<size_t>(end - made.data()));
    }
    p->in_directive--;
    pp::context_pop_to(p, depth);
    auto *kept = static_cast<char *>(common::region_alloc(
        &p->permanent_region, operands + made.size() + 129));

    memcpy(kept, out->s, operands);
    memcpy(kept + operands, made.data(), made.size());
    memset(kept + operands + made.size(), 0, 129);
    out->s = kept;
    out->len = operands + made.size();
    out->flags &= static_cast<uint16_t>(~pp::PpTokenFlagSourceText);
}

/*
 * A pragma, text "pragma ..." (from #pragma or _Pragma).  The ones the
 * preprocessor implements are run and dropped, as clang -E does; the rest
 * become a PP_TOKEN_KIND_DIRECTIVE_LINE token.  Returns 1 if *out was set.
 */
int pragma_run(pp::Context *p, const char *s, size_t n, uint32_t loc,
               pp::Ptok *out, uint32_t sloc)
{
    const char *q = s + 6, *e = s + n; /* after "pragma" */

    if (pp::pragma_word_match(&q, e, "once")) {
        const pp::PpContext *fc = pp::file_context_current(p);

        if (fc)
            pp::once_file_add(p, fc->lex_file);
        return 0;
    }
    if (pp::pragma_word_match(&q, e, "push_macro")) {
        uint32_t id = pp::pragma_macro_name_read(q, static_cast<size_t>(e - q));

        pp::header_cache_region_reject(p, __LINE__);
        if (id && p->pushed_macro_count < 4096) {
            p->pushed_macros[p->pushed_macro_count].id = id;
            p->pushed_macros[p->pushed_macro_count++].m =
                pp::macro_read(p, id).macro();
        }
        return 0;
    }
    if (pp::pragma_word_match(&q, e, "pop_macro")) {
        uint32_t id = pp::pragma_macro_name_read(q, static_cast<size_t>(e - q));

        pp::header_cache_region_reject(p, __LINE__);
        if (p->prefix) [[unlikely]]
            pp::prefix_pops(p, id);
        for (uint32_t i = p->pushed_macro_count; i-- > 0;)
            if (p->pushed_macros[i].id == id) {
                if (p->prefix) [[unlikely]]
                    pp::prefix_macro_defined(p, id, p->pushed_macros[i].m);
                pp::macro_define_record(p, id, p->pushed_macros[i].m);
                memmove(&p->pushed_macros[i], &p->pushed_macros[i + 1],
                        (p->pushed_macro_count - i - 1) *
                            sizeof(p->pushed_macros[0]));
                p->pushed_macro_count--;
                break;
            }
        return 0;
    }
    {
        const char *r = q;

        if (pp::pragma_word_match(&r, e, "GCC") &&
            pp::pragma_word_match(&r, e, "system_header")) {
            /* -E with line markers: clang's FileChanged(SystemHeaderPragma), a marker for the
			   next line with the system flag (from here on the file is a system header) */
            const pp::PpContext *fc =
                sloc ? pp::file_context_current(p) : nullptr;

            if (fc && fc->lex_file != p->builtin_file &&
                !pp::location_is_in_main_file(p, loc)) {
                if (!p->files[fc->file_index].is_system) {
                    p->files[fc->file_index].is_system = 1;
                    if (p->markers_on)
                        p->marker_is_system = 1;
                }
                if (p->markers_on)
                    pp::line_marker_file_rename(p, nullptr, 0,
                                                pp::location_line(p, loc) + 1);
                else /* the pragma says more than a marker before it */
                    for (uint32_t i = 0; i < p->line_mark_count; i++)
                        if (p->line_marks[i].file == fc->file_index)
                            p->line_marks[i].system = pp::LineMarkSystem::None;
            }
            return 0;
        }
        r = q;
        if (pp::pragma_word_match(&r, e, "GCC") &&
            pp::pragma_word_match(&r, e, "poison")) {
            pp::pragma_poison_warn(p, s, r, e, sloc, loc);
            return 0;
        }
        r = q;
        if (pp::pragma_word_match(&r, e, "GCC") &&
            pp::pragma_word_match(&r, e, "dependency"))
            return 0;
        r = q;
        /* clang's macro pragmas: run by its preprocessor (only diagnostics, not modelled) and not
		   printed by -E; libc++'s <atomic> has #pragma clang deprecated(ATOMIC_VAR_INIT) */
        if (pp::pragma_word_match(&r, e, "clang") &&
            (pp::pragma_word_match(&r, e, "deprecated") ||
             pp::pragma_word_match(&r, e, "restrict_expansion") ||
             pp::pragma_word_match(&r, e, "final")))
            return 0;
        r = q;
        if ((pp::pragma_word_match(&r, e, "clang") ||
             pp::pragma_word_match(&r, e, "GCC")) &&
            pp::pragma_word_match(&r, e, "diagnostic")) {
            pp::header_cache_region_reject(
                p, __LINE__); /* (a replay would not run it) */
            diag::pragma_handle(
                &p->diagnostics, r, e,
                loc); /* (and kept in the output, as clang -E) */
        }
        r = q;
        if (sloc &&
            pp::pragma_word_match(
                &r, e,
                "GCC")) { /* #pragma GCC warning/error "msg" (_Pragma: not modelled) */
            const char *w = r;
            bool err = false;

            while (w < e && (*w == ' ' || *w == '\t'))
                w++;
            if ((err = pp::pragma_word_match(&r, e, "error")) ||
                pp::pragma_word_match(&r, e, "warning"))
                pp::pragma_message_run(p, err, r, e,
                                       sloc + static_cast<uint32_t>(w - s));
        }
    }
    memset(out, 0, sizeof(*out));
    out->kind = pp::PpTokenKindDirectiveLine;
    out->s = s;
    out->len = static_cast<uint32_t>(n);
    out->loc = loc;
    out->flags = lex::LexTokenFlagLineStart;
    /* C++: where the text is, for what its pragma handling says */
    if (p->options->cxx && sloc) {
        out->loc = sloc;
        out->flags |= pp::PpTokenFlagSourceText;
    }
    if (!p->output_text_mode && pp::pragma_expands(&q, e))
        pp::pragma_operands_expand(p, out, static_cast<uint32_t>(q - s));
    return 1;
}

/* the flags after a line marker's file name ([GNU cpp manual 9]): 3 is a
   system header's lines */
static pp::LineMarkSystem line_marker_flags_read(pp::Context *p)
{
    pp::LineMarkSystem system = pp::LineMarkSystem::User;
    pp::Ptok x{};

    for (;;) {
        pp::token_raw_next(p, &x);
        if (x.kind == lex::LexTokenEof)
            return system;
        if (x.len == 1 && x.s[0] == '3')
            system = pp::LineMarkSystem::System;
    }
}

/* #line N ["file"] (macro-expanded) or # N "file" flags (GNU line marker) */
static void line_directive_run(pp::Context *p, pp::PpContext *c, uint32_t b,
                               uint32_t e, bool expand_line, uint32_t loc)
{
    int d = p->context_depth;
    const lex::Token *last = &c->lexed_tokens[e - 1];
    pp::LineMark *m = nullptr;
    pp::Ptok n{}, f{};
    pp::IfValue v{};

    pp::context_directive_line_push(p, c, b, e);
    if (expand_line) {
        p->in_directive++;
        pp::token_expanded_next(p, &n);
        pp::token_expanded_next(p, &f);
        p->in_directive--;
    } else {
        pp::token_raw_next(p, &n);
        pp::token_raw_next(p, &f);
    }
    if (n.kind != lex::LexTokenNumber) {
        if (n.kind != lex::LexTokenEof)
            loc = n.loc;
        pp::context_pop_to(p, d);
        diag::report_at(&p->diagnostics, loc, "error",
                        "#line directive requires a positive integer argument");
        return;
    }
    /* [cpp.line]/3: "The digit sequence is interpreted as a decimal
       integer", whatever its first digit */
    for (uint32_t i = 0; i < n.len; i++) {
        if (n.s[i] >= '0' && n.s[i] <= '9')
            v.v = v.v * 10 + static_cast<uint64_t>(n.s[i] - '0');
        else if (n.s[i] != '\'')
            v = pp::number_parse(p, &n), i = n.len;
    }
    m = pp::line_mark_add(p, c->file_index, last->off + last->len);
    if (!m) {
        pp::context_pop_to(p, d);
        return;
    }
    m->physical_line =
        pp::file_line_of_offset(c->lex_file, c->skeleton, m->offset) + 1;
    m->line = static_cast<uint32_t>(v.v);
    m->name = nullptr;
    m->system = pp::LineMarkSystem::None;
    if (f.kind == lex::LexTokenString) {
        char *tmp = VALLOCA(char, f.len + 1), *w = nullptr;
        size_t l = 0;
        const char *s = pp::token_spell(&f, tmp, &l);

        w = static_cast<char *>(
            common::region_alloc(&p->permanent_region, l + 1));
        m->name = w;
        for (size_t i = 1; i + 1 < l; i++) {
            if (s[i] == '\\' && i + 2 < l)
                i++;
            *w++ = s[i];
        }
        *w = '\0';
        m->name_length = static_cast<uint32_t>(w - m->name);
        if (expand_line) {
            pp::Ptok x{};

            p->in_directive++;
            pp::token_expanded_next(p, &x);
            p->in_directive--;
            if (x.kind != lex::LexTokenEof)
                pp::directive_extra_tokens_location(p, x.loc, "line", 4);
        } else {
            m->system = pp::line_marker_flags_read(p);
        }
    }
    pp::context_pop_to(p, d);
    if (p->output_text_mode) [[unlikely]] {
        /* clang's FileChanged(RenameFile): the next line is line v, and a line in progress ends */
        if (p->markers_on) {
            pp::line_marker_file_rename(p, m->name, m->name_length, m->line);
            return;
        }
        p->output_line = m->line;
        if (p->output_column || p->directive_on_line) {
            pp::output_newline(p);
            p->output_column = 0, p->directive_on_line = 0;
        }
    }
}

/* -imacros: the file is read for its macros, its tokens dropped up to the
 * "##" line after the directive in <built-in> (clang's #__include_macros) */
static VCOLD VNOINLINE void imacros_run(pp::Context *p, pp::PpContext *c,
                                        uint32_t b, uint32_t e, uint32_t loc)
{
    int nfile = p->file_context_count;
    pp::Ptok t{};

    pp::include_run(p, c, b + 1, e, pp::PpDirectiveInclude, loc);
    do
        pp::token_expanded_next(p, &t);
    while (t.kind != lex::LexTokenEof && !(t.kind == lex::LexTokenHashHash &&
                                           p->file_context_count == nfile));
}

/* [lex.phases]/2: #error's and #warning's text, its lines spliced */
static VCOLD void append_unspliced(common::Buffer *text, const char *s,
                                   size_t n)
{
    size_t kept = 0;
    for (size_t i = 0; i < n; i++) {
        if (s[i] != '\\')
            continue;
        size_t end = i + 1;
        while (end < n && (s[end] == ' ' || s[end] == '\t' || s[end] == '\r'))
            end++;
        if (end == n || s[end] != '\n')
            continue;
        common::buffer_append(text, s + kept, i - kept);
        kept = end + 1;
        i = end;
    }
    common::buffer_append(text, s + kept, n - kept);
}

/* run the directive at c->i; 1 if it produced a token in *out */
int directive_run(pp::Context *p, pp::PpContext *c, pp::Ptok *out)
{
    const pp::DirectiveSpan *d = &c->skeleton->directives[c->next_directive];
    uint32_t b = d->hash_token + 1, e = d->end_token,
             loc = c->location + c->lexed_tokens[d->hash_token].off;

    c->index = e;
    c->next_directive++;
    if (p->output_text_mode > 1) [[unlikely]]
        pp::directive_comments_flush(p, c, d->hash_token, e);
    if (p->markers_on && c->lex_file == p->builtin_file &&
        c->lexed_tokens[d->hash_token].off >= p->options->predef_cmdl)
        [[unlikely]]
        pp::line_marker_builtin_count(
            p); /* the command line's first -D/-U/-include */
    switch (d->kind) {
    case pp::PpDirectiveIf:
    case pp::PpDirectiveIfdef:
    case pp::PpDirectiveIfndef:
        pp::directive_extra_tokens_check(p, c, d);
        if (p->prefix) [[unlikely]] {
            bool run = pp::prefix_condition(p, c, d);
            run = pp::conditional_is_true(p, c, d) || run;
            p->prefix->condition_defines = p->prefix->condition_declares = 0;
            if (!run)
                pp::conditional_group_skip(p, c, d->next_in_group);
            return 0;
        }
        if (!pp::conditional_is_true(p, c, d))
            pp::conditional_group_skip(p, c, d->next_in_group);
        return 0;
    case pp::PpDirectiveElif:
    case pp::PpDirectiveElifdef:
    case pp::PpDirectiveElifndef:
    case pp::PpDirectiveElse: {
        /* the end of a group that was taken: on to #endif */
        uint32_t k = d->next_in_group;

        pp::directive_extra_tokens_check(p, c, d);
        while (
            pp::directive_extra_tokens_check(p, c, &c->skeleton->directives[k]),
            c->skeleton->directives[k].kind != pp::PpDirectiveEndif)
            k = c->skeleton->directives[k].next_in_group;
        if (p->options->verify_prefix_count) [[unlikely]]
            pp::verify_skip(p, c, e - 1, c->skeleton->directives[k].hash_token);
        if (pp::warning_is_possible(p, pp::PpWarningInvalidUtf8)) [[unlikely]]
            pp::comment_encoding_skip(p, c, e - 1,
                                      c->skeleton->directives[k].hash_token);
        c->index = c->skeleton->directives[k].end_token;
        c->next_directive = k + 1;
        if (p->output_text_mode > 1) [[unlikely]]
            p->files[c->file_index].comment_position = pp::comment_line_end(
                c->source + c->lexed_tokens[c->index - 1].off +
                c->lexed_tokens[c->index - 1].len);
        return 0;
    }
    case pp::PpDirectiveEndif:
        pp::directive_extra_tokens_check(p, c, d);
        return 0;
    case pp::PpDirectiveNull:
        return 0;
    case pp::PpDirectiveDefine:
        pp::macro_define(p, c, b + 1, e);
        return 0;
    case pp::PpDirectiveUndef:
        pp::directive_extra_tokens_check(p, c, d);
        if (b + 1 < e &&
            c->lexed_tokens[b + 1].kind == lex::LexTokenIdentifier) {
            if (c->lexed_tokens[b + 1].id == cc::KW_defined) {
                diag::report_at(
                    &p->diagnostics, c->location + c->lexed_tokens[b + 1].off,
                    "error", "'defined' cannot be used as a macro name");
                return 0;
            }
            if (pp::alternative_token_macro_name(
                    p, c->lexed_tokens[b + 1].id,
                    c->location + c->lexed_tokens[b + 1].off))
                return 0;
            /* -dD: the predefines' #undef of a macro they never defined (x86's feature macros) is
			   not clang's: it prints the predefined macros, not how vcc builds them */
            bool shown =
                (p->options->dump_defines) &&
                (c->lex_file != p->builtin_file ||
                 c->lexed_tokens[b + 1].off >= p->options->predef_cmdl ||
                 static_cast<bool>(
                     pp::macro_table_get(p, c->lexed_tokens[b + 1].id)));

            if (!p->unused_macros.empty()) [[unlikely]]
                pp::unused_macro_end(p, c->lexed_tokens[b + 1].id);
            if (p->prefix) [[unlikely]]
                pp::prefix_macro_defined(p, c->lexed_tokens[b + 1].id, nullptr);
            pp::macro_define_record(p, c->lexed_tokens[b + 1].id, nullptr);
            if (shown)
                pp::macro_define_event_record(p, c->lexed_tokens[b + 1].id,
                                              nullptr,
                                              c->lex_file == p->builtin_file);
        } else
            diag::report_at(&p->diagnostics, loc, "error",
                            "macro name must be an identifier");
        return 0;
    case pp::PpDirectiveInclude:
    case pp::PpDirectiveIncludeNext:
    case pp::PpDirectiveImport:
        if (p->prefix && d->kind == pp::PpDirectiveIncludeNext) [[unlikely]]
            pp::prefix_asks_next(p);
        if (p->collecting_arguments) [[unlikely]] {
            diag::Info n = {.what = "note",
                            .loc = p->collecting_location,
                            .r = nullptr,
                            .nr = 0,
                            .fx = nullptr,
                            .nfx = 0,
                            .ms = nullptr,
                            .mlen = 0};

            diag::report_at(
                &p->diagnostics,
                loc + (c->lexed_tokens[b].off - c->lexed_tokens[b - 1].off),
                "error",
                "embedding a #include directive within macro arguments is not "
                "supported");
            diag::report_extended(
                &p->diagnostics, &n, "expansion of macro '%.*s' requested here",
                static_cast<int>(port::intern_ents[p->collecting_name].len),
                port::intern_ents[p->collecting_name].s);
            return 0;
        }
        pp::include_run(p, c, b + 1, e, static_cast<int>(d->kind), loc);
        return 0;
    case pp::PpDirectiveEmbed:
        if (p->options->asm_mode)
            goto pass;
        pp::embed_run(
            p, c, b + 1, e, loc,
            loc + (c->lexed_tokens[b].off - c->lexed_tokens[b - 1].off));
        return 0;
    case pp::PpDirectiveImacros:
        if (c->lex_file == p->builtin_file) {
            pp::imacros_run(p, c, b, e, loc);
            return 0;
        }
        if (p->options->asm_mode)
            goto pass;
        diag::report_at(&p->diagnostics, c->location + c->lexed_tokens[b].off,
                        "error", "invalid preprocessing directive");
        return 0;
    case pp::PpDirectivePragma: {
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        return pp::pragma_run(p, c->source + f->off, l->off + l->len - f->off,
                              loc, out, c->location + f->off);
    }
    case pp::PpDirectiveIdent: {
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        memset(out, 0, sizeof(*out));
        out->kind = pp::PpTokenKindDirectiveLine;
        out->s = c->source + f->off;
        out->len = l->off + l->len - f->off;
        out->loc = loc;
        out->flags = lex::LexTokenFlagLineStart;
        return 1;
    }
    case pp::PpDirectiveError:
    case pp::PpDirectiveWarning: {
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        /* clang: the text after the directive name, at the name */
        uint32_t nloc = loc + (f->off - c->lexed_tokens[b - 1].off);

        if (e - b > 1)
            f = &c->lexed_tokens[b + 1];
        else
            f = l + 1;
        {
            int lv = 0;
            if (d->kind == pp::PpDirectiveError) {
                lv = diag::LevelError;
            } else {
                lv = diag::warning_level(&p->diagnostics, "#warnings", true,
                                         nullptr, UINT32_MAX);
            }
            diag::Record *r = nullptr;

            if (lv < 0)
                return 0;
            common::Buffer text{};
            if (e - b > 1)
                append_unspliced(&text, c->source + f->off,
                                 l->off + l->len - f->off);
            r = diag::record_begin(&p->diagnostics, lv, nloc, "%.*s",
                                   static_cast<int>(text.n),
                                   text.p ? text.p : "");
            common::buffer_release(&text);
            if (d->kind == pp::PpDirectiveError) {
                r->id = "err_pp_hash_error";
            } else {
                r->id = "pp_hash_warning";
            }
            if (d->kind == pp::PpDirectiveWarning)
                diag::record_flag_set(r, "#warnings"),
                    r->werror = lv == diag::LevelError;
            diag::record_emit(&p->diagnostics, r);
        }
        return 0;
    }
    case pp::PpDirectiveLineMarker:
        if (p->options->asm_mode)
            goto pass;
        [[fallthrough]];
    case pp::PpDirectiveLine: {
        uint32_t selected_3 = 0;
        if (d->kind == pp::PpDirectiveLine) {
            selected_3 = b + 1;
        } else {
            selected_3 = b;
        }
        pp::line_directive_run(p, c, selected_3, e,
                               d->kind == pp::PpDirectiveLine, loc);
    }
        return 0;
    default:
        if (p->options->asm_mode)
            goto pass;
        diag::report_at(&p->diagnostics, c->location + c->lexed_tokens[b].off,
                        "error", "invalid preprocessing directive");
        return 0;
    }
pass:
    {
        /* assembler: the line as written ("# comment") */
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        memset(out, 0, sizeof(*out));
        out->kind = pp::PpTokenKindDirectiveLine;
        out->s = c->source + f->off;
        out->len = l->off + l->len - f->off;
        out->loc = loc;
        out->flags = lex::LexTokenFlagLineStart;
        if (p->output_text_mode) [[unlikely]] {
            /* clang -E re-lexes the line as tokens: one space where there was
		 * any, and one before the end of the line if a blank or comment is */
            size_t n = 0,
                   cap = static_cast<size_t>(l->off + l->len - f->off) + 2;
            char *s = static_cast<char *>(
                common::region_alloc(&p->temporary_region, cap + 16));
            const char *q = c->source + l->off + l->len;

            for (uint32_t i = b; i < e; i++) {
                if (c->lexed_tokens[i].flags &
                    (lex::LexTokenFlagSpaceBefore | lex::LexTokenFlagLineStart))
                    s[n++] = ' ';
                memcpy(s + n, c->source + c->lexed_tokens[i].off,
                       c->lexed_tokens[i].len);
                n += c->lexed_tokens[i].len;
            }
            if (*q == ' ' || *q == '\t' || *q == '\f' || *q == '\v' ||
                (*q == '/' && (q[1] == '*' || q[1] == '/')))
                s[n++] = ' ';
            out->s = s;
            out->len = static_cast<uint32_t>(n);
            out->id =
                1; /* tokens, not a directive: indented like a line of them */
        }
        return 1;
    }
}

} // namespace pp

} // extern "C++"
