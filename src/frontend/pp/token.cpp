/* vcc preprocessor: token contexts: the stack of token sources pp_token_next reads from */
#include "common/literal.h"
#include "pp-internal.h"

namespace pp
{

/* ---------------- tokens ---------------- */

_Static_assert(offsetof(lex::Token, id) == offsetof(lex::Token, len) + 4 &&
                   offsetof(pp::ptok, id) == offsetof(pp::ptok, len) + 4 &&
                   offsetof(lex::Token, flags) ==
                       offsetof(lex::Token, kind) + 1 &&
                   offsetof(pp::ptok, kind) == offsetof(pp::ptok, loc) + 4 &&
                   offsetof(pp::ptok, flags) == offsetof(pp::ptok, kind) + 1 &&
                   offsetof(pp::ptok, ctr) == offsetof(pp::ptok, kind) + 2 &&
                   sizeof(lex::Token) == offsetof(lex::Token, kind) + 4,
               "vfill's layout");

static inline void token_eof_make(pp::ptok *t)
{
    memset(t, 0, sizeof(*t));
    t->kind = lex::LEX_TOKEN_EOF;
}

static size_t splice_length(const char *s, size_t i, size_t n)
{
    size_t j;

    if (s[i] != '\\')
        return 0;
    for (j = i + 1;
         j < n && (s[j] == ' ' || s[j] == '\t' || s[j] == '\f' || s[j] == '\v');
         j++)
        ;
    if (j < n && s[j] == '\n')
        return j + 1 - i;
    if (j < n && s[j] == '\r')
        return j + 1 - i + (j + 1 < n && s[j + 1] == '\n');
    return 0;
}

const char *token_spell(const pp::ptok *t, char *buf, size_t *len)
{
    size_t n = 0, l;

    if (!(t->flags & lex::LEX_TOKEN_FLAG_SPLICED)) {
        *len = t->len;
        return t->s;
    }
    for (size_t i = 0; i < t->len;) {
        if ((l = pp::splice_length(t->s, i, t->len))) {
            i += l;
            continue;
        }
        buf[n++] = t->s[i++];
    }
    *len = n;
    return buf;
}

/* clean spelling appended to dst; returns the new end */
VPRIV char *token_spell_to(char *dst, const pp::ptok *t)
{
    size_t n;
    const char *s = pp::token_spell(t, dst, &n);

    if (s != dst)
        memcpy(dst, s, n);
    return dst + n;
}

/* sv[base..svn) to tmp; svn = base */
VPRIV pp::ptok *scratch_tokens_take(pp::Context *p, size_t base, uint32_t *n)
{
    size_t k = p->scratch_token_count - base;
    pp::ptok *r = static_cast<pp::ptok *>(common::arena_alloc(
        &p->temporary_region, (k ? k : 1) * sizeof(pp::ptok)));

    memcpy(r, p->scratch_tokens + base, k * sizeof(pp::ptok));
    p->scratch_token_count = base;
    *n = static_cast<uint32_t>(k);
    return r;
}

VPRIV void context_tokens_push(pp::Context *p, const pp::ptok *t, uint32_t n,
                               uint32_t mid, uint8_t first, int barrier)
{
    pp::pp_context *c = pp::context_push(p);

    c->type = pp::PP_CONTEXT_TOKENS;
    c->tokens = t;
    c->count = n;
    c->macro_to_enable = mid;
    c->first_flags = first;
    c->trailing_space = 0;
    c->barrier = static_cast<uint8_t>(barrier);
}

/* tokens [b, e) of the current directive line as a barrier context */
VPRIV void context_directive_line_push(pp::Context *p, const pp::pp_context *fc,
                                       uint32_t b, uint32_t e)
{
    pp::pp_context *c = pp::context_push(p);

    c->type = pp::PP_CONTEXT_LEXED;
    c->lexed_tokens = fc->lexed_tokens + b;
    if (e > b) {
        c->count = e - b;
    } else {
        c->count = 0;
    }
    c->source = fc->source;
    c->location = fc->location;
    c->location_per_token = 1;
    c->barrier = 1;
}

/* pop everything down to and including the barrier context at depth d */
VPRIV void context_pop_to(pp::Context *p, int d)
{
    while (p->context_depth > d) {
        pp::pp_context *c = &p->contexts[p->context_depth - 1];

        if (c->type == pp::PP_CONTEXT_FILE) {
            p->file_context_count--;
        } else if (c->macro_to_enable) {
            pp::macro_table_enable(p, c->macro_to_enable);
        }
        p->context_depth--;
    }
}

/* a top-level region event (pp_top_events) at the current delivered position */
VPRIV void top_event_record(pp::Context *p, const void *e, uint32_t base,
                            unsigned ctr, uint8_t end, uint8_t hit)
{
    if (p->top_events_full)
        return;
    if (!p->top_events)
        p->top_events = static_cast<pp::Topev *>(common::arena_alloc(
            &p->permanent_region, 1024 * sizeof(pp::Topev)));
    if (p->top_event_count == 1024) {
        p->top_events_full = 1;
        return;
    }
    p->top_events[p->top_event_count++] =
        VCC_LITERAL(pp::Topev, e, p->tokens_delivered, base, ctr, end, hit);
}

/* the next token, no macro expansion; runs directives in file contexts */
VPRIV __attribute__((noinline)) void token_raw_next(pp::Context *p, pp::ptok *t)
{
    for (;;) {
        pp::pp_context *c = &p->contexts[p->context_depth - 1];

        if (c->index < c->count) [[likely]] {
            if (c->type == pp::PP_CONTEXT_TOKENS) {
                *t = c->tokens[c->index++];
            } else if (c->type == pp::PP_CONTEXT_LEXED) {
                const lex::Token *v = &c->lexed_tokens[c->index++];

                uint32_t selected;
                if (c->location_per_token) {
                    selected = c->location + v->off;
                } else {
                    selected = c->location;
                }
                pp::token_fill_from_lexer(t, v, c->source, selected);
            } else if (c->type == pp::PP_CONTEXT_SERVED) {
                if (pp::header_cache_serve_child(p, c))
                    continue;
                pp::header_cache_serve_token(p, c, t);
            } else {
                const lex::Token *v = &c->lexed_tokens[c->index];

                if ((v->flags & lex::LEX_TOKEN_FLAG_LINE_START) &&
                    v->kind == lex::LEX_TOKEN_HASH) [[unlikely]] {
                    if (pp::directive_run(p, c, t))
                        return;
                    continue;
                }
                c->index++;
                pp::token_fill_from_lexer(t, v, c->source,
                                          c->location + v->off);
            }
            if (c->first_flags) {
                t->flags = (t->flags & ~(lex::LEX_TOKEN_FLAG_LINE_START |
                                         lex::LEX_TOKEN_FLAG_SPACE_BEFORE)) |
                           (c->first_flags & 3);
                c->first_flags = 0;
            }
            if (p->owed_spacing) {
                t->flags |= p->owed_spacing;
                p->owed_spacing = 0;
            }
            return;
        }
        if (c->type == pp::PP_CONTEXT_SERVED) {
            if (pp::header_cache_serve_child(p, c))
                continue;
            if (c->top_level)
                p->owed_spacing |= c->entry->owed_spacing_at_end;
            if (c->top_level == 2)
                pp::top_event_record(p, c->entry, 0, 0, 1, 1);
            if (pp::coverage_enabled) [[unlikely]]
                pp::coverage_hit_end(p);
            p->context_depth--;
            continue;
        }
        if (c->barrier) {
            pp::token_eof_make(t);
            return;
        }
        if (c->type == pp::PP_CONTEXT_FILE) {
            if (p->output_text_mode > 1) [[unlikely]]
                pp::comments_flush(p, c, c->source + c->lex_file->size);
            if (p->file_context_count == 1) {
                pp::token_eof_make(t);
                return;
            }
            if (p->recording.on &&
                p->context_depth ==
                    p->recording.levels[p->recording.level_count - 1].depth)
                [[unlikely]]
                pp::header_cache_region_end(p);
            if (p->diagnostic_transition_count) [[unlikely]]
                pp::diag_pragma_file_end(p, c->file_index);
            p->file_context_count--;
            p->context_depth--;
            if (p->output_text_mode) [[unlikely]]
                pp::output_file_change(p, pp::file_context_current(p), 0);
            continue;
        }
        if (c->macro_to_enable)
            pp::macro_table_enable(p, c->macro_to_enable);
        if (c->first_flags)
            p->owed_spacing |= c->first_flags & 3;
        if (c->type == pp::PP_CONTEXT_TOKENS && c->trailing_space)
            p->owed_spacing |= lex::LEX_TOKEN_FLAG_SPACE_BEFORE;
        p->context_depth--;
        if (p->line_start_name_active &&
            p->context_depth <= p->line_start_context_depth &&
            !p->collecting_arguments) [[unlikely]]
            p->line_start_name_active =
                0; /* the line's first expansion printed nothing */
    }
}

/* pp_token_raw_fast_next's fallback: pops exhausted macro contexts (as pp_token_raw_next() does) without pp_token_raw_next()'s frame */
VPRIV __attribute__((noinline)) void token_raw_pop(pp::Context *p, pp::ptok *t)
{
    pp::pp_context *c = &p->contexts[p->context_depth - 1];

    while (
        c->index >= c->count &&
        (c->type == pp::PP_CONTEXT_TOKENS || c->type == pp::PP_CONTEXT_LEXED) &&
        !c->barrier) {
        if (c->macro_to_enable)
            pp::macro_table_enable(p, c->macro_to_enable);
        if (c->first_flags)
            p->owed_spacing |= c->first_flags & 3;
        if (c->type == pp::PP_CONTEXT_TOKENS && c->trailing_space)
            p->owed_spacing |= lex::LEX_TOKEN_FLAG_SPACE_BEFORE;
        p->context_depth--;
        if (p->line_start_name_active &&
            p->context_depth <= p->line_start_context_depth &&
            !p->collecting_arguments) [[unlikely]]
            p->line_start_name_active =
                0; /* the line's first expansion printed nothing */
        c--;
    }
    if (pp::token_raw_plain_next(p, c, t))
        return;
    pp::token_raw_next(p, t);
}

/* is the next token '(' ?  (clang's isNextPPTokenLParen: no popping) */
static bool next_is_left_paren(const pp::Context *p)
{
    for (int d = p->context_depth - 1; d >= 0; d--) {
        const pp::pp_context *c = &p->contexts[d];

        if (c->index < c->count) {
            int selected;
            if (c->type == pp::PP_CONTEXT_TOKENS) {
                selected = static_cast<int>(c->tokens[c->index].kind);
            } else if (c->type == pp::PP_CONTEXT_SERVED) {
                selected = static_cast<int>(c->stored_tokens[c->index].kind);
            } else {
                selected = static_cast<int>(c->lexed_tokens[c->index].kind);
            }
            return selected == lex::LEX_TOKEN_LEFT_PAREN;
        }
        if (c->type == pp::PP_CONTEXT_FILE || c->barrier)
            return false;
    }
    return false;
}

/* pp_token_expanded_next() from an identifier t whose entry e is a macro (or disabled) */
VPRIV __attribute__((noinline)) void
token_expanded_next_slow(pp::Context *p, pp::ptok *t, uintptr_t e)
{
    for (;;) {
        const pp::Macro *m;

        if (e & 1) {
            t->flags |= pp::PP_TOKEN_FLAG_NO_EXPAND;
            return;
        }
        m = reinterpret_cast<const pp::Macro *>(e);
        if (m->kind == pp::PP_MACRO_FUNCTION_LIKE && !pp::next_is_left_paren(p))
            return;
        switch (pp::macro_expand(p, m, t)) {
        case 1:
            return; /* t is the result */
        case 0:
            pp::token_raw_fast_next(p, t);
            break;
        default:
            break; /* t is the next raw token */
        }
        if (t->kind != lex::LEX_TOKEN_IDENTIFIER ||
            (t->flags & pp::PP_TOKEN_FLAG_NO_EXPAND))
            return;
        e = pp::macro_read_token(p, t, 0);
        if (!e) [[likely]]
            return;
    }
}

/*
 * assembler-with-cpp: '$' is no identifier character (clang), so in "$APIC_ID"
 * the macro APIC_ID expands: t becomes the '$' and the name is read next.
 * (vcc's lexer is shared with C, where '$' is one: the split is made here.)
 */
VPRIV __attribute__((noinline, cold)) void dollar_split(pp::Context *p,
                                                        pp::ptok *t)
{
    uint32_t id;

    if (t->len < 2 || t->s[0] != '$' ||
        (t->flags & lex::LEX_TOKEN_FLAG_SPLICED) || t->s[1] == '$' ||
        (t->s[1] >= '0' && t->s[1] <= '9'))
        return;
    id = common::intern_find(t->s + 1, t->len - 1,
                             common::intern_hash(t->s + 1, t->len - 1));
    if (!id || !pp::macro_table_get(p, id))
        return;
    {
        pp::ptok *n = static_cast<pp::ptok *>(
            common::arena_alloc(&p->temporary_region, sizeof(*n)));

        *n = *t;
        n->s = t->s + 1, n->len = t->len - 1, n->id = id, n->loc = t->loc + 1;
        n->flags &= static_cast<uint8_t>(~(lex::LEX_TOKEN_FLAG_LINE_START |
                                           lex::LEX_TOKEN_FLAG_SPACE_BEFORE));
        pp::context_tokens_push(p, n, 1, 0, 0, 0);
        t->len = 1, t->id = 0, t->kind = lex::LEX_TOKEN_UNKNOWN;
    }
}

} // namespace pp
