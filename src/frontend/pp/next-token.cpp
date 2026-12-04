/* vcc preprocessor: pp_token_next, the pull interface that returns one expanded token */
#include "pp-internal.h"

namespace pp
{

/* the header cache's mode: text for pp_text_render, tokens for pp_token_next */
static int header_cache_disabled;
int coverage_enabled;

/* once: a thread that saw the flag but not pp_header_cache_memory_limit stored without a cap (TSan) */
static void header_cache_environment_read(void)
{
    const char *m = getenv("VPP_HC_MAX_MB");

    if (m) {
        pp::header_cache_memory_limit = static_cast<size_t>(atol(m)) << 20;
    } else {
        pp::header_cache_memory_limit = static_cast<size_t>(8) << 30;
    }
    pp::header_cache_disabled = getenv("VPP_NOHC") != nullptr;
    pp::coverage_enabled =
        getenv("VCC_DRCOV") || getenv("VCC_DRREC") || getenv("VCC_DR");
}

VPRIV void header_cache_mode_set(pp::Context *p, int mode)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;

    pthread_once(&once, pp::header_cache_environment_read);
    p->header_cache_on =
        !pp::header_cache_disabled && !p->options->show_includes &&
        !p->options->dump_defines && !p->options->comments &&
        !p->options->markers &&
        !p->options->imacros; /* -H: a replay has no nesting to print */
    p->output_mode = mode;
}

static __attribute__((noinline)) void token_next_slow(pp::Context *p,
                                                      pp::ptok *t)
{
    if (!p->output_mode) [[unlikely]]
        pp::header_cache_mode_set(p, 2);
    p->token_unrecorded = 0;
    pp::token_next_resetting_temporary(p, t);
    p->tokens_delivered++;
    if (p->recording.on && !p->token_unrecorded) [[unlikely]]
        pp::header_cache_token_record(p, t);
}

/* t names a macro (entry e): pp_token_next's expansion path (not recording) */
static __attribute__((noinline)) void token_next_macro(pp::Context *p,
                                                       pp::ptok *t, uintptr_t e)
{
    pp::token_expanded_next_slow(p, t, e);
    p->tokens_delivered++;
}

void temporary_hold(pp::Context *p, int on)
{
    p->temporary_held = on != 0;
}

void token_next(pp::Context *p, pp::ptok *t)
{
    pp::pp_context *c = &p->contexts[p->context_depth - 1];

    /* a cached header's tokens: straight out, unless a child or __COUNTER__ digits come next */
    if (c->type == pp::PP_CONTEXT_SERVED && c->index < c->count) {
        const pp::HeaderCacheEntry *e = c->entry;

        if ((c->next_segment >= e->segment_count ||
             e->segments[c->next_segment].at != c->index) &&
            (c->next_counter_run >= e->counter_run_count ||
             e->counter_runs[c->next_counter_run].off != c->index)) {
            p->tokens_delivered++;
            pp::header_cache_token_load(t, &c->stored_tokens[c->index++],
                                        c->tokens, c->source, c->location);
            if (t->kind == lex::LEX_TOKEN_IDENTIFIER)
                t->flags |= pp::PP_TOKEN_FLAG_NO_EXPAND;
            if (p->recording.on && !c->unrecorded) [[unlikely]]
                pp::header_cache_token_record(p, t);
            return;
        }
    }
    /* a plain token with nothing owed and no macro: inline, no frame (the rest are tail calls) */
    if (p->output_mode && !p->recording.on && c->index < c->count &&
        !(c->first_flags | p->owed_spacing)) [[likely]] {
        uintptr_t m;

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
        } else if (c->type == pp::PP_CONTEXT_FILE &&
                   !((c->lexed_tokens[c->index].flags &
                      lex::LEX_TOKEN_FLAG_LINE_START) &&
                     c->lexed_tokens[c->index].kind == lex::LEX_TOKEN_HASH)) {
            const lex::Token *v = &c->lexed_tokens[c->index++];

            if (p->context_depth == p->file_context_count &&
                !p->scratch_token_count && !p->temporary_held)
                vregion_truncate(
                    &p->temporary_region,
                    0); /* nothing above file level refers to tmp */
            pp::token_fill_from_lexer(t, v, c->source, c->location + v->off);
        } else {
            pp::token_next_slow(p, t);
            return;
        }
        if (t->kind == lex::LEX_TOKEN_IDENTIFIER &&
            !(t->flags & pp::PP_TOKEN_FLAG_NO_EXPAND) &&
            (m = pp::macro_table_get(p, t->id))) {
            pp::token_next_macro(p, t, m);
            return;
        }
        p->tokens_delivered++;
        return;
    }
    pp::token_next_slow(p, t);
}

} // namespace pp
