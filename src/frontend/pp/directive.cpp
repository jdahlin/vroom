/* vcc preprocessor: directives: conditionals, #pragma, #line, the dispatcher */
#include <array>
#include "pp-internal.h"

namespace pp
{

/* ---------------- directives ---------------- */

/* -Wextra-tokens: tokens after a conditional's (or #undef's) operands */
static void directive_extra_tokens_location(pp::Context *p, uint32_t loc,
                                            const char *name, int nl)
{
    pp::diag_span r = {.b = loc, .e = loc};
    pp::diag_fixit fx = {.b = loc, .e = loc, .s = "//", .app = 0};
    pp::diag_info di = {.what = "warning",
                        .loc = loc,
                        .r = &r,
                        .nr = 0,
                        .fx = &fx,
                        .nfx = 1,
                        .ms = nullptr,
                        .mlen = 0};

    pp::diag_warning_report(p, "extra-tokens", true, nullptr, &di,
                            "extra tokens at end of #%.*s directive", nl, name);
}

VPRIV __attribute__((noinline)) void
directive_extra_token_warn(pp::Context *p, const pp::pp_context *c,
                           uint32_t name, uint32_t i)
{
    uint32_t loc = c->location + c->lexed_tokens[i].off;
    pp::diag_span r = {.b = loc, .e = loc};
    pp::diag_fixit fx = {.b = loc, .e = loc, .s = "//", .app = 0};
    pp::diag_info di = {.what = "warning",
                        .loc = loc,
                        .r = &r,
                        .nr = 0,
                        .fx = &fx,
                        .nfx = 1,
                        .ms = nullptr,
                        .mlen = 0};
    const lex::Token *n = &c->lexed_tokens[name];

    pp::diag_warning_report(p, "extra-tokens", true, nullptr, &di,
                            "extra tokens at end of #%.*s directive",
                            static_cast<int>(n->len), c->source + n->off);
}

static void directive_extra_token_at_warn(pp::Context *p,
                                          const pp::pp_context *c,
                                          const pp::DirectiveSpan *d,
                                          uint32_t i)
{
    pp::directive_extra_token_warn(p, c, d->hash_token + 1, i);
}

static inline void directive_extra_tokens_check(pp::Context *p,
                                                const pp::pp_context *c,
                                                const pp::DirectiveSpan *d)
{
    uint32_t i;

    switch (d->kind) {
    case pp::PP_DIRECTIVE_ELSE:
    case pp::PP_DIRECTIVE_ENDIF:
        i = d->hash_token + 2;
        break;
    case pp::PP_DIRECTIVE_IFDEF:
    case pp::PP_DIRECTIVE_IFNDEF:
    case pp::PP_DIRECTIVE_ELIFDEF:
    case pp::PP_DIRECTIVE_ELIFNDEF:
    case pp::PP_DIRECTIVE_UNDEF:
        i = d->hash_token + 3;
        if (d->hash_token + 2 >= d->end_token ||
            c->lexed_tokens[d->hash_token + 2].kind !=
                lex::LEX_TOKEN_IDENTIFIER)
            return;
        break;
    default:
        return;
    }
    if (i < d->end_token) [[unlikely]]
        pp::directive_extra_token_at_warn(p, c, d, i);
}

static bool conditional_is_true(pp::Context *p, const pp::pp_context *c,
                                const pp::DirectiveSpan *d)
{
    uint32_t b = d->hash_token + 2;

    switch (d->kind) {
    case pp::PP_DIRECTIVE_IFDEF:
    case pp::PP_DIRECTIVE_IFNDEF:
    case pp::PP_DIRECTIVE_ELIFDEF:
    case pp::PP_DIRECTIVE_ELIFNDEF: {
        bool def;

        if (b >= d->end_token ||
            c->lexed_tokens[b].kind != lex::LEX_TOKEN_IDENTIFIER) {
            PP_ERROR(p, c->location + c->lexed_tokens[d->hash_token].off,
                     "macro name missing");
            return false;
        }
        def = pp::macro_is_defined(p, c->lexed_tokens[b].id);
        if ((d->kind == pp::PP_DIRECTIVE_IFDEF ||
             d->kind == pp::PP_DIRECTIVE_ELIFDEF)) {
            return def;
        } else {
            return !def;
        }
    }
    default:
        return pp::if_evaluate(p, c, b, d->end_token);
    }
}

/* in a false group: run on from directive k to the group that is taken */
/* -C: the comments before directive line [b, e) are printed, those in it dropped */
static __attribute__((noinline, cold)) void
directive_comments_flush(pp::Context *p, pp::pp_context *c, uint32_t b,
                         uint32_t e)
{
    if (!p->collecting_arguments) /* in macro arguments they are dropped */
        pp::comments_flush(p, c, c->source + c->lexed_tokens[b].off);
    p->files[c->file_index].comment_position = pp::comment_line_end(
        c->source + c->lexed_tokens[e - 1].off + c->lexed_tokens[e - 1].len);
}

static void conditional_group_skip(pp::Context *p, pp::pp_context *c,
                                   uint32_t k)
{
    const pp::DirectiveSpan *dir = c->skeleton->directives;

    for (;;) {
        const pp::DirectiveSpan *d = &dir[k];

        pp::directive_extra_tokens_check(p, c, d);
        if ((d->kind == pp::PP_DIRECTIVE_ELIF ||
             d->kind == pp::PP_DIRECTIVE_ELIFDEF ||
             d->kind == pp::PP_DIRECTIVE_ELIFNDEF) &&
            !pp::conditional_is_true(p, c, d)) {
            k = d->next_in_group;
            continue;
        }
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
VPRIV const char *define_parse(const lex::Token *vt, uint32_t b, uint32_t e,
                               pp::Macro *m, void *(*mem)(void *, size_t),
                               void *mc, uint32_t *eoff)
{
    std::array<uint32_t, 256> params;
    uint32_t np = 0;
    uint32_t i = b + 1;
    uint8_t *pidx = nullptr;
    bool va = false;

    memset(m, 0, sizeof(*m));
    m->name = vt[b].id;
    m->kind = pp::PP_MACRO_OBJECT_LIKE;
    *eoff = b;
    if (i < e && vt[i].kind == lex::LEX_TOKEN_LEFT_PAREN &&
        !(vt[i].flags & lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) {
        m->kind = pp::PP_MACRO_FUNCTION_LIKE;
        i++;
        if (i < e && vt[i].kind == lex::LEX_TOKEN_RIGHT_PAREN) {
            i++;
        } else {
            for (;;) {
                if (i >= e)
                    return "invalid macro parameter list";
                if (vt[i].kind == lex::LEX_TOKEN_ELLIPSIS) {
                    params[np++] = cc::KW_VA_ARGS;
                    va = true;
                    i++;
                } else if (vt[i].kind == lex::LEX_TOKEN_IDENTIFIER &&
                           np < 256) {
                    params[np++] = vt[i++].id;
                    if (i < e && vt[i].kind == lex::LEX_TOKEN_ELLIPSIS) {
                        va = true; /* GNU named variadic */
                        i++;
                    }
                } else {
                    return "invalid macro parameter list";
                }
                if (i < e && vt[i].kind == lex::LEX_TOKEN_RIGHT_PAREN &&
                    (i++, 1))
                    break;
                if (va || i >= e || vt[i].kind != lex::LEX_TOKEN_COMMA)
                    return "invalid macro parameter list";
                i++;
            }
        }
    }
    m->body = vt + i;
    m->body_count = e - i;
    if (m->kind == pp::PP_MACRO_FUNCTION_LIKE) {
        m->parameter_list = vt + b + 1;
        uint16_t selected;
        if (i - b - 1 < 0xffff) {
            selected = static_cast<uint16_t>(i - b - 1);
        } else {
            selected = 0;
        }
        m->parameter_list_count = static_cast<uint16_t>(selected);
    }
    m->parameter_count = static_cast<uint16_t>(np);
    if (va)
        m->flags |= pp::PP_MACRO_FLAG_VARIADIC;
    for (uint32_t j = i; j < e; j++) {
        if (vt[j].kind == lex::LEX_TOKEN_HASH_HASH)
            m->flags |= pp::PP_MACRO_FLAG_PASTE;
        if (vt[j].kind == lex::LEX_TOKEN_IDENTIFIER &&
            vt[j].id == cc::KW_VA_OPT)
            m->flags |= pp::PP_MACRO_FLAG_VA_OPT;
        if (vt[j].kind == lex::LEX_TOKEN_HASH)
            m->flags |= pp::PP_MACRO_FLAG_HAS_HASH;
        if (vt[j].kind == lex::LEX_TOKEN_UNKNOWN)
            m->flags |= pp::PP_MACRO_FLAG_UNKNOWN_TOKEN;
    }
    if (m->body_count &&
        (m->body[0].kind == lex::LEX_TOKEN_HASH_HASH ||
         m->body[m->body_count - 1].kind == lex::LEX_TOKEN_HASH_HASH))
        return "'##' cannot appear at either end of a macro expansion";
    if (np) {
        pidx = static_cast<uint8_t *>(mem(mc, m->body_count + 1));
        for (uint32_t j = 0; j < m->body_count; j++) {
            pidx[j] = 0;
            if (m->body[j].kind != lex::LEX_TOKEN_IDENTIFIER)
                continue;
            for (uint32_t k = 0; k < np; k++)
                if (params[k] == m->body[j].id) {
                    pidx[j] = static_cast<uint8_t>(k + 1);
                    break;
                }
        }
        m->parameter_indices = pidx;
    }
    if (m->kind == pp::PP_MACRO_FUNCTION_LIKE)
        for (uint32_t j = 0; j < m->body_count; j++)
            if (m->body[j].kind == lex::LEX_TOKEN_HASH &&
                !(j + 1 < m->body_count && pidx && pidx[j + 1]) &&
                !(j + 1 < m->body_count &&
                  m->body[j + 1].kind == lex::LEX_TOKEN_IDENTIFIER &&
                  m->body[j + 1].id == cc::KW_VA_OPT)) {
                m->flags |= pp::PP_MACRO_FLAG_BAD_HASH;
                *eoff = i + j;
                break;
            }
    return nullptr;
}

VPRIV void *memory_permanent_allocate(void *a, size_t n)
{
    return common::arena_alloc(static_cast<common::Arena *>(a), n);
}
VPRIV void *memory_shared_allocate(void *a, size_t n)
{
    (void)a;
    return pp::shared_allocate(n);
}

/* the macro name in ("NAME") of push_macro/pop_macro, or 0 */
static uint32_t pragma_macro_name_read(const char *s, size_t n)
{
    const char *e = s + n, *q;

    while (s < e && *s != '"')
        s++;
    if (s == e)
        return 0;
    s++;
    q = static_cast<const char *>(memchr(s, '"', static_cast<size_t>(e - s)));
    if (!q || q == s)
        return 0;
    {
        char b[q - s + 17];

        memcpy(b, s, static_cast<size_t>(q - s));
        memset(b + (q - s), 0, 17);
        return common::intern_copy(b, static_cast<size_t>(q - s));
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
static __attribute__((cold, noinline)) void
pragma_message_run(pp::Context *p, bool err, const char *q, const char *e,
                   uint32_t loc)
{
    const char *b, *m;
    bool par = false;
    pp::diag_info d = {.what = err ? "error" : "warning",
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
        pp::diag_next_id = "err_pragma_message";
    } else {
        pp::diag_next_id = "warn_pragma_message";
    }
    if (err)
        pp::diag_report_extended(p, &d, "%.*s", static_cast<int>(m - b), b);
    else if (!pp::diag_warning_report(p, "#pragma-messages", true, nullptr, &d,
                                      "%.*s", static_cast<int>(m - b), b))
        pp::diag_next_id = nullptr; /* (off: no record took it) */
    return;
bad:
    d.what = "error";
    const char *selected;
    if (err) {
        selected = "error";
    } else {
        selected = "warning";
    }
    pp::diag_report_extended(p, &d, "pragma %s requires parenthesized string",
                             selected);
}

/*
 * A pragma, text "pragma ..." (from #pragma or _Pragma).  The ones the
 * preprocessor implements are run and dropped, as clang -E does; the rest
 * become a PP_TOKEN_KIND_DIRECTIVE_LINE token.  Returns 1 if *out was set.
 */
VPRIV int pragma_run(pp::Context *p, const char *s, size_t n, uint32_t loc,
                     pp::ptok *out, uint32_t sloc)
{
    const char *q = s + 6, *e = s + n; /* after "pragma" */

    if (pp::pragma_word_match(&q, e, "once")) {
        const pp::pp_context *fc = pp::file_context_current(p);

        if (fc)
            pp::once_file_add(p, fc->lex_file);
        return 0;
    }
    if (pp::pragma_word_match(&q, e, "push_macro")) {
        uint32_t id = pp::pragma_macro_name_read(q, static_cast<size_t>(e - q));

        PP_HEADER_CACHE_REGION_REJECT(p);
        if (id && p->pushed_macro_count < 4096) {
            p->pushed_macros[p->pushed_macro_count].id = id;
            p->pushed_macros[p->pushed_macro_count++].m =
                pp::macro_read(p, id) & ~static_cast<uintptr_t>(1);
        }
        return 0;
    }
    if (pp::pragma_word_match(&q, e, "pop_macro")) {
        uint32_t id = pp::pragma_macro_name_read(q, static_cast<size_t>(e - q));

        PP_HEADER_CACHE_REGION_REJECT(p);
        for (uint32_t i = p->pushed_macro_count; i-- > 0;)
            if (p->pushed_macros[i].id == id) {
                pp::macro_define_record(
                    p, id,
                    reinterpret_cast<const pp::Macro *>(p->pushed_macros[i].m));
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
            const pp::pp_context *fc =
                p->markers_on && sloc ? pp::file_context_current(p) : nullptr;

            if (fc && fc->lex_file != &p->builtin_file &&
                !pp::location_is_in_main_file(p, loc)) {
                if (!p->files[fc->file_index].is_system)
                    p->files[fc->file_index].is_system = 1,
                    p->marker_is_system = 1;
                pp::line_marker_file_rename(p, nullptr, 0,
                                            pp::location_line(p, loc) + 1);
            }
            return 0;
        }
        r = q;
        if (pp::pragma_word_match(&r, e, "GCC") &&
            (pp::pragma_word_match(&r, e, "poison") ||
             pp::pragma_word_match(&r, e, "dependency")))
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
            PP_HEADER_CACHE_REGION_REJECT(p); /* (a replay would not run it) */
            pp::diag_pragma_handle(
                p, r, e, loc); /* (and kept in the output, as clang -E) */
        }
        r = q;
        if (sloc &&
            pp::pragma_word_match(
                &r, e,
                "GCC")) { /* #pragma GCC warning/error "msg" (_Pragma: not modelled) */
            const char *w = r;
            bool err;

            while (w < e && (*w == ' ' || *w == '\t'))
                w++;
            if ((err = pp::pragma_word_match(&r, e, "error")) ||
                pp::pragma_word_match(&r, e, "warning"))
                pp::pragma_message_run(p, err, r, e,
                                       sloc + static_cast<uint32_t>(w - s));
        }
    }
    memset(out, 0, sizeof(*out));
    out->kind = pp::PP_TOKEN_KIND_DIRECTIVE_LINE;
    out->s = s;
    out->len = static_cast<uint32_t>(n);
    out->loc = loc;
    out->flags = lex::LEX_TOKEN_FLAG_LINE_START;
    return 1;
}

/* #line N ["file"] (macro-expanded) or # N "file" flags (GNU line marker) */
static void line_directive_run(pp::Context *p, pp::pp_context *c, uint32_t b,
                               uint32_t e, bool expand_line, uint32_t loc)
{
    int d = p->context_depth;
    const lex::Token *last = &c->lexed_tokens[e - 1];
    pp::LineMark *m;
    pp::ptok n, f;
    pp::IfValue v;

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
    if (n.kind != lex::LEX_TOKEN_NUMBER) {
        pp::context_pop_to(p, d);
        PP_ERROR(p, loc,
                 "#line directive requires a positive integer argument");
        return;
    }
    v = pp::number_parse(p, &n);
    if (p->line_mark_count == 65536) {
        pp::context_pop_to(p, d);
        return;
    }
    m = &p->line_marks[p->line_mark_count++];
    m->file = c->file_index;
    m->offset = last->off + last->len;
    m->physical_line =
        pp::file_line_of_offset(c->lex_file, c->skeleton, m->offset) + 1;
    m->line = static_cast<uint32_t>(v.v);
    m->name = nullptr;
    if (f.kind == lex::LEX_TOKEN_STRING) {
        char tmp[f.len + 1], *w;
        size_t l;
        const char *s = pp::token_spell(&f, tmp, &l);

        w = static_cast<char *>(
            common::arena_alloc(&p->permanent_region, l + 1));
        m->name = w;
        for (size_t i = 1; i + 1 < l; i++) {
            if (s[i] == '\\' && i + 2 < l)
                i++;
            *w++ = s[i];
        }
        m->name_length = static_cast<uint32_t>(w - m->name);
        if (expand_line) {
            pp::ptok x;

            p->in_directive++;
            pp::token_expanded_next(p, &x);
            p->in_directive--;
            if (x.kind != lex::LEX_TOKEN_EOF)
                pp::directive_extra_tokens_location(p, x.loc, "line", 4);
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
static __attribute__((cold, noinline)) void imacros_run(pp::Context *p,
                                                        pp::pp_context *c,
                                                        uint32_t b, uint32_t e,
                                                        uint32_t loc)
{
    int nfile = p->file_context_count;
    pp::ptok t;

    pp::include_run(p, c, b + 1, e, pp::PP_DIRECTIVE_INCLUDE, loc);
    do
        pp::token_expanded_next(p, &t);
    while (t.kind != lex::LEX_TOKEN_EOF &&
           !(t.kind == lex::LEX_TOKEN_HASH_HASH &&
             p->file_context_count == nfile));
}

/* run the directive at c->i; 1 if it produced a token in *out */
VPRIV int directive_run(pp::Context *p, pp::pp_context *c, pp::ptok *out)
{
    const pp::DirectiveSpan *d = &c->skeleton->directives[c->next_directive];
    uint32_t b = d->hash_token + 1, e = d->end_token,
             loc = c->location + c->lexed_tokens[d->hash_token].off;

    c->index = e;
    c->next_directive++;
    if (p->output_text_mode > 1) [[unlikely]]
        pp::directive_comments_flush(p, c, d->hash_token, e);
    if (p->markers_on && c->lex_file == &p->builtin_file &&
        c->lexed_tokens[d->hash_token].off >= p->options->predef_cmdl)
        [[unlikely]]
        pp::line_marker_builtin_count(
            p); /* the command line's first -D/-U/-include */
    switch (d->kind) {
    case pp::PP_DIRECTIVE_IF:
    case pp::PP_DIRECTIVE_IFDEF:
    case pp::PP_DIRECTIVE_IFNDEF:
        pp::directive_extra_tokens_check(p, c, d);
        if (!pp::conditional_is_true(p, c, d))
            pp::conditional_group_skip(p, c, d->next_in_group);
        return 0;
    case pp::PP_DIRECTIVE_ELIF:
    case pp::PP_DIRECTIVE_ELIFDEF:
    case pp::PP_DIRECTIVE_ELIFNDEF:
    case pp::PP_DIRECTIVE_ELSE: {
        /* the end of a group that was taken: on to #endif */
        uint32_t k = d->next_in_group;

        pp::directive_extra_tokens_check(p, c, d);
        while (
            pp::directive_extra_tokens_check(p, c, &c->skeleton->directives[k]),
            c->skeleton->directives[k].kind != pp::PP_DIRECTIVE_ENDIF)
            k = c->skeleton->directives[k].next_in_group;
        c->index = c->skeleton->directives[k].end_token;
        c->next_directive = k + 1;
        if (p->output_text_mode > 1) [[unlikely]]
            p->files[c->file_index].comment_position = pp::comment_line_end(
                c->source + c->lexed_tokens[c->index - 1].off +
                c->lexed_tokens[c->index - 1].len);
        return 0;
    }
    case pp::PP_DIRECTIVE_ENDIF:
        pp::directive_extra_tokens_check(p, c, d);
        return 0;
    case pp::PP_DIRECTIVE_NULL:
        return 0;
    case pp::PP_DIRECTIVE_DEFINE:
        pp::macro_define(p, c, b + 1, e);
        return 0;
    case pp::PP_DIRECTIVE_UNDEF:
        pp::directive_extra_tokens_check(p, c, d);
        if (b + 1 < e &&
            c->lexed_tokens[b + 1].kind == lex::LEX_TOKEN_IDENTIFIER) {
            /* -dD: the predefines' #undef of a macro they never defined (x86's feature macros) is
			   not clang's: it prints the predefined macros, not how vcc builds them */
            bool shown =
                (p->options->dump_defines) &&
                (c->lex_file != &p->builtin_file ||
                 c->lexed_tokens[b + 1].off >= p->options->predef_cmdl ||
                 (pp::macro_table_get(p, c->lexed_tokens[b + 1].id) &
                  ~static_cast<uintptr_t>(1)));

            pp::macro_define_record(p, c->lexed_tokens[b + 1].id, nullptr);
            if (shown)
                pp::macro_define_event_record(p, c->lexed_tokens[b + 1].id,
                                              nullptr,
                                              c->lex_file == &p->builtin_file);
        } else
            PP_ERROR(p, loc, "macro name must be an identifier");
        return 0;
    case pp::PP_DIRECTIVE_INCLUDE:
    case pp::PP_DIRECTIVE_INCLUDE_NEXT:
    case pp::PP_DIRECTIVE_IMPORT:
        if (p->collecting_arguments) [[unlikely]] {
            pp::diag_info n = {.what = "note",
                               .loc = p->collecting_location,
                               .r = nullptr,
                               .nr = 0,
                               .fx = nullptr,
                               .nfx = 0,
                               .ms = nullptr,
                               .mlen = 0};

            PP_ERROR(
                p, loc + (c->lexed_tokens[b].off - c->lexed_tokens[b - 1].off),
                "embedding a #include directive within macro arguments is not "
                "supported");
            pp::diag_report_extended(
                p, &n, "expansion of macro '%.*s' requested here",
                static_cast<int>(common::intern_ents[p->collecting_name].len),
                common::intern_ents[p->collecting_name].s);
            return 0;
        }
        pp::include_run(p, c, b + 1, e, static_cast<int>(d->kind), loc);
        return 0;
    case pp::PP_DIRECTIVE_EMBED:
        if (p->options->asm_mode)
            goto pass;
        pp::embed_run(
            p, c, b + 1, e, loc,
            loc + (c->lexed_tokens[b].off - c->lexed_tokens[b - 1].off));
        return 0;
    case pp::PP_DIRECTIVE_IMACROS:
        if (c->lex_file == &p->builtin_file) {
            pp::imacros_run(p, c, b, e, loc);
            return 0;
        }
        if (p->options->asm_mode)
            goto pass;
        PP_ERROR(p, loc, "invalid preprocessing directive");
        return 0;
    case pp::PP_DIRECTIVE_PRAGMA: {
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        return pp::pragma_run(p, c->source + f->off, l->off + l->len - f->off,
                              loc, out, c->location + f->off);
    }
    case pp::PP_DIRECTIVE_IDENT: {
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        memset(out, 0, sizeof(*out));
        out->kind = pp::PP_TOKEN_KIND_DIRECTIVE_LINE;
        out->s = c->source + f->off;
        out->len = l->off + l->len - f->off;
        out->loc = loc;
        out->flags = lex::LEX_TOKEN_FLAG_LINE_START;
        return 1;
    }
    case pp::PP_DIRECTIVE_ERROR:
    case pp::PP_DIRECTIVE_WARNING: {
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        /* clang: the text after the directive name, at the name */
        uint32_t nloc = loc + (f->off - c->lexed_tokens[b - 1].off);

        if (e - b > 1)
            f = &c->lexed_tokens[b + 1];
        else
            f = l + 1;
        {
            int lv;
            if (d->kind == pp::PP_DIRECTIVE_ERROR) {
                lv = pp::DIAG_LEVEL_ERROR;
            } else {
                lv = pp::diag_warning_level(p, "#warnings", true, nullptr,
                                            UINT32_MAX);
            }
            pp::diag_record *r;

            if (lv < 0)
                return 0;
            int selected;
            if (e - b > 1) {
                selected = static_cast<int>(l->off + l->len - f->off);
            } else {
                selected = 0;
            }
            const char *selected_2;
            if (e - b > 1) {
                selected_2 = c->source + f->off;
            } else {
                selected_2 = "";
            }
            r = pp::diag_record_begin(p, lv, nloc, "%.*s", selected,
                                      selected_2);
            if (d->kind == pp::PP_DIRECTIVE_ERROR) {
                r->id = "err_pp_hash_error";
            } else {
                r->id = "pp_hash_warning";
            }
            if (d->kind == pp::PP_DIRECTIVE_WARNING)
                pp::diag_record_flag_set(r, "#warnings"),
                    r->werror = lv == pp::DIAG_LEVEL_ERROR;
            pp::diag_record_emit(p, r);
        }
        return 0;
    }
    case pp::PP_DIRECTIVE_LINE_MARKER:
        if (p->options->asm_mode)
            goto pass;
        __attribute__((fallthrough));
    case pp::PP_DIRECTIVE_LINE: {
        uint32_t selected_3;
        if (d->kind == pp::PP_DIRECTIVE_LINE) {
            selected_3 = b + 1;
        } else {
            selected_3 = b;
        }
        pp::line_directive_run(p, c, selected_3, e,
                               d->kind == pp::PP_DIRECTIVE_LINE, loc);
    }
        return 0;
    default:
        if (p->options->asm_mode)
            goto pass;
        PP_ERROR(p, loc, "invalid preprocessing directive");
        return 0;
    }
pass:
    {
        /* assembler: the line as written ("# comment") */
        const lex::Token *f = &c->lexed_tokens[b], *l = &c->lexed_tokens[e - 1];

        memset(out, 0, sizeof(*out));
        out->kind = pp::PP_TOKEN_KIND_DIRECTIVE_LINE;
        out->s = c->source + f->off;
        out->len = l->off + l->len - f->off;
        out->loc = loc;
        out->flags = lex::LEX_TOKEN_FLAG_LINE_START;
        if (p->output_text_mode) [[unlikely]] {
            /* clang -E re-lexes the line as tokens: one space where there was
		 * any, and one before the end of the line if a blank or comment is */
            size_t n = 0,
                   cap = static_cast<size_t>(l->off + l->len - f->off) + 2;
            char *s = static_cast<char *>(
                common::arena_alloc(&p->temporary_region, cap + 16));
            const char *q = c->source + l->off + l->len;

            for (uint32_t i = b; i < e; i++) {
                if (c->lexed_tokens[i].flags &
                    (lex::LEX_TOKEN_FLAG_SPACE_BEFORE |
                     lex::LEX_TOKEN_FLAG_LINE_START))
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
