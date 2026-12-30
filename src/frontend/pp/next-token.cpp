/* vcc preprocessor: pp_token_next, the pull interface that returns one expanded token */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "port/sync.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* the header cache's mode: text for pp_text_render, tokens for pp_token_next */
static int header_cache_disabled;
int coverage_enabled;

/* once: a thread that saw the flag but not pp_header_cache_memory_limit stored without a cap (TSan) */
static void header_cache_environment_read()
{
    const char *m = getenv("VXX_HC_MAX_MB");

    if (m) {
        pp::header_cache_memory_limit = static_cast<size_t>(atol(m)) << 20;
    } else {
        pp::header_cache_memory_limit = static_cast<size_t>(8) << 30;
    }
    pp::header_cache_disabled = getenv("VXX_NOHC") != nullptr;
    pp::coverage_enabled =
        getenv("VCC_DRCOV") || getenv("VCC_DRREC") || getenv("VCC_DR");
}

void header_cache_mode_set(pp::Context *p, int mode)
{
    static port::Once once = PORT_ONCE_INIT;

    port::once(&once, pp::header_cache_environment_read);
    p->header_cache_on =
        !pp::header_cache_disabled && !p->options->show_includes &&
        !p->options->dump_defines && !p->options->comments &&
        !p->options->verify_prefix_count && !p->options->markers &&
        !p->options->imacros; /* -H: a replay has no nesting to print */
    p->output_mode = mode;
}

/* how clang's -E prints the keywords ([ext:clang]), of one length */
static constexpr std::array<char, 32> module_keyword{"__preprocessed_module"};
static constexpr std::array<char, 32> import_keyword{"__preprocessed_import"};
static constexpr uint32_t directive_keyword_length =
    sizeof "__preprocessed_module" - 1;

CxxDirectiveKeyword cxx_directive_keyword(const pp::CxxToken &t)
{
    if (t.token.len != directive_keyword_length ||
        t.token.kind != lex::LexTokenIdentifier)
        return CxxDirectiveKeyword::None;
    if (!memcmp(t.token.s, module_keyword.data(), directive_keyword_length))
        return CxxDirectiveKeyword::Module;
    if (!memcmp(t.token.s, import_keyword.data(), directive_keyword_length))
        return CxxDirectiveKeyword::Import;
    return CxxDirectiveKeyword::None;
}

/*
 * C++20's `module` and `import` that start a directive ([cpp.pre]/1): the
 * first token of a line, or right after an `export` that is, with what makes
 * them one following on the line, and no object-like macro of that name
 * ([cpp.module]/1).  t has just been read from the file on top; phase 4
 * replaces it by a keyword ([cpp.module]/3, [cpp.import]/4), spelled here as
 * [ext:clang] -E prints it.
 */
static void module_keyword_mark(pp::Context *p, pp::Ptok *t)
{
    const pp::PpContext *c = &p->contexts[p->context_depth - 1];

    if (c->type != pp::PpContextFile || !c->index || c->index >= c->count)
        return;
    const lex::File *f = c->lex_file;
    const lex::Token *v = &c->lexed_tokens[c->index - 1];
    if (t->loc != c->location + v->off)
        return;
    bool is_import = pp::token_spelling_equals(f, v, "import");
    if (!is_import && !pp::token_spelling_equals(f, v, "module"))
        return;
    bool starts_line = v->flags & lex::LexTokenFlagLineStart;
    bool exported = c->index >= 2 &&
                    (v[-1].flags & lex::LexTokenFlagLineStart) &&
                    pp::token_spelling_equals(f, &v[-1], "export");
    if (starts_line == exported)
        return;
    pp::MacroEntry m = pp::macro_table_get(p, v->id);
    if (m && m.macro()->kind == pp::PpMacroObjectLike)
        return;
    const lex::Token *n = v + 1;
    if (n->flags & lex::LexTokenFlagLineStart)
        return;
    bool follows = n->kind == lex::LexTokenIdentifier ||
                   pp::token_spelling_equals(f, n, ":");
    if (is_import)
        follows |= n->kind == lex::LexTokenString ||
                   pp::token_spelling_equals(f, n, "<");
    else
        follows |= pp::token_spelling_equals(f, n, ";");
    if (!follows)
        return;
    if (is_import)
        t->s = import_keyword.data();
    else
        t->s = module_keyword.data();
    t->len = directive_keyword_length;
}

VNOINLINE void identifier_hooks_run(pp::Context *p, pp::Ptok *t)
{
    if (p->prefix)
        pp::prefix_name_read(p, t->id, nullptr);
    if (t->len == 6 && p->options->cxx >= 20 && p->options->cxx < 98)
        pp::module_keyword_mark(p, t);
}

static VNOINLINE void token_next_slow(pp::Context *p, pp::Ptok *t)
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
static VNOINLINE void token_next_macro(pp::Context *p, pp::Ptok *t,
                                       pp::MacroEntry e)
{
    if (p->prefix) [[unlikely]]
        pp::prefix_name_read(p, t->id, e.macro());
    pp::token_expanded_next_slow(p, t, e);
    p->tokens_delivered++;
}

void temporary_hold(pp::Context *p, int on)
{
    p->temporary_held = on != 0;
}

void token_next(pp::Context *p, pp::Ptok *t)
{
    pp::PpContext *c = &p->contexts[p->context_depth - 1];

    /* a cached header's tokens: straight out, unless a child or __COUNTER__ digits come next */
    if (c->type == pp::PpContextServed && c->index < c->count) {
        const pp::HeaderCacheEntry *e = c->entry;

        if ((c->next_segment >= e->segment_count ||
             e->segments[c->next_segment].at != c->index) &&
            (c->next_counter_run >= e->counter_run_count ||
             e->counter_runs[c->next_counter_run].off != c->index)) {
            p->tokens_delivered++;
            pp::header_cache_token_load(t, &c->stored_tokens[c->index++],
                                        c->tokens, c->source, c->location);
            if (t->kind == lex::LexTokenIdentifier)
                t->flags |= pp::PpTokenFlagNoExpand;
            if (p->recording.on && !c->unrecorded) [[unlikely]]
                pp::header_cache_token_record(p, t);
            return;
        }
    }
    /* a plain token with nothing owed and no macro: inline, no frame (the rest are tail calls) */
    if (p->output_mode && !p->recording.on && c->index < c->count &&
        !(c->first_flags | p->owed_spacing)) [[likely]] {
        pp::MacroEntry m;

        if (c->type == pp::PpContextTokens) {
            *t = c->tokens[c->index++];
        } else if (c->type == pp::PpContextLexed) {
            const lex::Token *v = &c->lexed_tokens[c->index++];

            uint32_t selected = 0;
            if (c->location_per_token) {
                selected = c->location + v->off;
            } else {
                selected = c->location;
            }
            pp::token_fill_from_lexer(t, v, c->source, selected);
        } else if (c->type == pp::PpContextFile &&
                   !((c->lexed_tokens[c->index].flags &
                      lex::LexTokenFlagLineStart) &&
                     c->lexed_tokens[c->index].kind == lex::LexTokenHash)) {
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
        if (t->kind == lex::LexTokenIdentifier &&
            !(t->flags & pp::PpTokenFlagNoExpand)) {
            if ((m = pp::macro_table_get(p, t->id))) {
                pp::token_next_macro(p, t, m);
                return;
            }
            if (p->identifier_hooks) [[unlikely]]
                pp::identifier_hooks_run(p, t);
        }
        p->tokens_delivered++;
        return;
    }
    pp::token_next_slow(p, t);
}

} // namespace pp

} // extern "C++"
