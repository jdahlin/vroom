/* vcc preprocessor: header cache: serving a valid entry, as tokens to pp_token_next or as text to pp_text_render */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

static void header_cache_serve_push(pp::Context *p,
                                    const pp::HeaderCacheEntry *e,
                                    uint32_t base, unsigned cbase, uint8_t top,
                                    uint8_t norec)
{
    pp::PpContext *c = pp::context_push(p);

    c->type = pp::PpContextServed;
    c->stored_tokens = e->own_tokens;
    c->tokens = e->escape_tokens;
    c->source = pp::shared_base();
    c->count = static_cast<uint32_t>(e->own_length);
    c->location = base;
    c->entry = e;
    c->next_segment = c->next_counter_run = 0;
    c->counter_base = cbase;
    c->top_level = top;
    c->unrecorded = norec;
}

/* a child entry's tokens go before the next own token: pushed */
bool header_cache_serve_child(pp::Context *p, pp::PpContext *c)
{
    const pp::HeaderCacheEntry *e = c->entry;
    const pp::HeaderCacheSegment *g = nullptr;

    if (c->next_segment >= e->segment_count ||
        e->segments[c->next_segment].at != c->index)
        return false;
    g = &e->segments[c->next_segment++];
    pp::header_cache_serve_push(
        p, g->child, c->location + g->location_base_delta,
        c->counter_base + g->counter_delta, 0, c->unrecorded);
    return true;
}

/* __COUNTER__ digits in the spelling of own token k: this TU's values */
static VNOINLINE void header_cache_counter_spell(pp::Context *p,
                                                 const pp::HeaderCacheEntry *e,
                                                 uint32_t *ci, uint32_t k,
                                                 unsigned cbase, pp::Ptok *t)
{
    char *b = static_cast<char *>(
             common::region_alloc(&p->permanent_region, t->len + 24 * 4 + 32)),
         *w = b;
    uint32_t at = 0;

    while (*ci < e->counter_run_count && e->counter_runs[*ci].off == k) {
        const pp::HeaderCacheCounterRun *h = &e->counter_runs[(*ci)++];
        uint32_t bo = h->len >> 16, bl = h->len & 0xffff;

        memcpy(w, t->s + at, bo - at);
        w += bo - at;
        w += pp::unsigned_format(w, cbase + h->relative);
        at = bo + bl;
    }
    memcpy(w, t->s + at, t->len - at);
    w += t->len - at;
    memset(w, 0, 16);
    t->s = b;
    t->len = static_cast<uint32_t>(w - b);
    if (t->kind == lex::LexTokenIdentifier)
        t->id = port::intern_copy(b, t->len);
}

void header_cache_serve_token(pp::Context *p, pp::PpContext *c, pp::Ptok *t)
{
    const pp::HeaderCacheEntry *e = c->entry;

    pp::header_cache_token_load(t, &c->stored_tokens[c->index], c->tokens,
                                c->source, c->location);
    t->ctr = 0;
    p->token_unrecorded = c->unrecorded;
    if (t->kind == lex::LexTokenIdentifier)
        t->flags |= pp::
            PpTokenFlagNoExpand; /* handed out as recorded: expanded already */
    if (c->next_counter_run < e->counter_run_count &&
        e->counter_runs[c->next_counter_run].off == c->index) [[unlikely]]
        pp::header_cache_counter_spell(p, e, &c->next_counter_run, c->index,
                                       c->counter_base, t);
    c->index++;
}

/* ---------------- lazy bodies (pp.h) ---------------- */

int lazy_body_skip(pp::Context *p, const pp::Ptok *lb, pp::Lazy *z)
{
    pp::PpContext *c = &p->contexts[p->context_depth - 1];
    const pp::HeaderCacheEntry *e = nullptr;
    uint32_t k = 0, lo = 0, hi = 0;

    if (c->type != pp::PpContextServed || !c->index ||
        lb->kind != lex::LexTokenLeftBrace || p->owed_spacing ||
        (p->recording.on && !c->unrecorded))
        return 0;
    e = c->entry;
    k = c->index - 1;
    if (e->own_tokens[k].kind != lex::LexTokenLeftBrace ||
        !e->own_tokens[k].loc ||
        lb->loc != c->location + e->own_tokens[k].loc - 1)
        return 0;
    lo = 0, hi = e->brace_pair_count;
    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (e->brace_pairs[2 * m] < k)
            lo = m + 1;
        else
            hi = m;
    }
    if (lo >= e->brace_pair_count || e->brace_pairs[2 * lo] != k)
        return 0;
    *z = VCC_LITERAL(pp::Lazy, e, k, e->brace_pairs[2 * lo + 1], c->location,
                     c->counter_base, c->next_counter_run, k, 0, 0);
    if (e->own_tokens[z->close].loc) {
        z->rloc = c->location + e->own_tokens[z->close].loc - 1;
    } else {
        z->rloc = 0;
    }
    z->rflags = e->own_tokens[z->close].flags;
    c->index = z->close + 1;
    while (c->next_counter_run < e->counter_run_count &&
           e->counter_runs[c->next_counter_run].off <= z->close)
        c->next_counter_run++;
    p->tokens_delivered += z->close - k;
    return 1;
}

void lazy_body_token_get(pp::Context *p, pp::Lazy *z, pp::Ptok *t)
{
    const auto *e = static_cast<const pp::HeaderCacheEntry *>(z->e);
    uint32_t k = z->k++;

    pp::header_cache_token_load(t, &e->own_tokens[k], e->escape_tokens,
                                pp::shared_base(), z->base);
    if (t->kind == lex::LexTokenIdentifier)
        t->flags |= pp::PpTokenFlagNoExpand;
    while (z->ci < e->counter_run_count && e->counter_runs[z->ci].off < k)
        z->ci++;
    if (z->ci < e->counter_run_count && e->counter_runs[z->ci].off == k)
        [[unlikely]]
        pp::header_cache_counter_spell(p, e, &z->ci, k, z->cbase, t);
}
/* e's delta: its children's in order, then its own */
static void header_cache_delta_apply(pp::Context *p,
                                     const pp::HeaderCacheEntry *e)
{
    for (uint32_t i = 0; i < e->child_count; i++)
        pp::header_cache_delta_apply(p, e->children[i].e);
    for (const pp::HeaderCacheRead *x :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->writes))
        pp::macro_table_set(p, x->id, x->value.macro());
}

static void header_cache_entry_apply(pp::Context *p,
                                     const pp::HeaderCacheEntry *e)
{
    unsigned c0 = p->counter_value;
    pp::Recording *r = &p->recording;
    pp::HeaderCacheLevel *level = nullptr;
    if (r->level_count) {
        level = &r->levels[r->level_count - 1];
    } else {
        level = nullptr;
    }

    p->header_cache_last_entry = e;

    if (p->output_mode == 2) {
        if (e->has_content) {
            /*
			 * Recording: the entry's tokens are a segment of the enclosing
			 * levels, which publish skips; reserve their positions instead of
			 * copying every token (pp_header_cache_token_record was ~13% of a build).
			 */
            bool reserve = false;

            if (level) {
                if (r->segment_count < PP_HEADER_CACHE_SEGMENT_MAX &&
                    r->token_count + e->total_length <
                        PP_HEADER_CACHE_TOKEN_MAX) {
                    r->segments[r->segment_count++] = VCC_LITERAL(
                        pp::HeaderCacheRecordedSegment, r->token_count,
                        r->token_count + e->total_length, e, c0,
                        p->next_location_base);
                    r->token_count += e->total_length;
                    reserve = true;
                } else {
                    pp::header_cache_region_reject(p, __LINE__);
                }
            }
            pp::header_cache_serve_push(p, e, p->next_location_base, c0, 1,
                                        reserve);
        }
    } else if (e->has_content) {
        size_t st = 0;

        if (level)
            pp::header_cache_text_start(p, e->first_at_line_start);
        pp::output_reserve(p, e->total_length + 16 * static_cast<size_t>(
                                                         e->counter_run_count));
        st = p->output_length;
        pp::header_cache_text_serve(p, e, c0);
        p->output_column = e->end_column;
        p->directive_on_line = e->directive_on_line_at_end;
        p->previous_kind = e->previous_kind,
        p->previous_is_wide_prefix = e->previous_is_wide_prefix,
        p->previous_after_period = e->previous_after_period,
        p->previous_end = nullptr;
        if (level) {
            if (r->segment_count < PP_HEADER_CACHE_SEGMENT_MAX)
                r->segments[r->segment_count++] =
                    VCC_LITERAL(pp::HeaderCacheRecordedSegment, st,
                                p->output_length, e, c0, 0);
            else
                pp::header_cache_region_reject(p, __LINE__);
        }
    }
    if (p->output_mode != 2 && p->output_text_mode)
        pp::output_file_change(p, pp::file_context_current(p), 0);
    if (level) {
        /* the entry's inputs and writes are the enclosing level's too */
        for (int i = 0; i < r->level_count; i++) {
            if (e->include_level >= 0)
                r->levels[i].uses_level = 1;
            r->levels[i].ndirs =
                std::max(r->levels[i].ndirs, e->search_directory_count);
        }
        pp::header_cache_child_attach(
            p, e); /* (its reads and writes stay in it) */
        for (uint32_t i = 0; i < e->once_mark_count; i++) {
            if (e->once_marks[i].was_present &&
                pp::once_file_find(p, e->once_marks[i].f) >=
                    static_cast<int>(level->once_files_at_start))
                continue; /* marked by this level itself */
            if (r->once_mark_count < PP_HEADER_CACHE_ONCE_MARK_MAX)
                r->once_marks[r->once_mark_count++] = e->once_marks[i];
            else
                pp::header_cache_region_reject(p, __LINE__);
        }
        for (uint32_t i = 0; i < e->counter_name_read_count; i++) {
            const pp::HeaderCacheCounterNameRead *c = &e->counter_name_reads[i];

            if (r->counter_read_count < PP_HEADER_CACHE_COUNTER_READ_MAX)
                r->counter_reads[r->counter_read_count++] =
                    VCC_LITERAL(pp::HeaderCacheCounterRead, c->s, c->len,
                                c->off, c->digit_length, c0 + c->relative);
            else
                pp::header_cache_region_reject(p, __LINE__);
        }
    }
    for (uint32_t i = 0; i < e->file_count; i++) {
        const pp::HeaderCacheFile *h = &e->files[i];
        pp::FileEntry *d = &p->files[p->file_count++];

        d->location_base = p->next_location_base + h->record_base;
        d->diagnostic_state = p->diagnostics.pragma_state;
        d->lex_file = h->f;
        d->skeleton = h->fi;
        d->name = h->name;
        d->name_length = h->namelen;
        d->spelled_path = h->spath;
        d->is_system = h->sys;
        d->guard_open = h->guard_open;
    }
    p->next_location_base += e->token_span;
    pp::header_cache_delta_apply(p, e);
    for (uint32_t i = 0; i < e->once_addition_count; i++)
        pp::once_file_add(p, e->once_additions[i]);
    p->counter_value += e->counter_delta;
    if (p->output_mode != 2 || !e->has_content)
        p->owed_spacing =
            e->owed_spacing_at_end; /* (tokens: when the replay is done) */
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.hit, 1,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.bytes_replayed,
                                   e->total_length, std::memory_order_relaxed);
}

static void header_cache_miss_explain(const pp::Context *p,
                                      const pp::HeaderCacheKey *k,
                                      const pp::HeaderCacheEntry *e)
{
    std::array<char, 512> b;
    int n = 0;

    for (const pp::HeaderCacheRead *x :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->guard_reads))
        if (!n && static_cast<bool>(pp::macro_table_get(p, x->id)) !=
                      static_cast<bool>(x->value)) {
            const port::Vident *d = &port::intern_ents[x->id];

            const char *selected = nullptr;
            if (x->value) {
                selected = "def/undef";
            } else {
                selected = "undef/def";
            }
            n = snprintf(b.data(), sizeof(b), "hc-miss %s: guard %.*s %s\n",
                         k->spath, static_cast<int>(d->len), d->s, selected);
        }
    for (uint32_t i = 0; i < e->once_mark_count && !n; i++)
        if ((pp::once_file_find(p, e->once_marks[i].f) >= 0) !=
            static_cast<bool>(e->once_marks[i].was_present))
            n = snprintf(b.data(), sizeof(b), "hc-miss %s: once %s\n", k->spath,
                         e->once_marks[i].f->path);
    for (const uint32_t *x :
         pp::header_cache_elements<uint32_t>(e->undefined_reads))
        if (!n && pp::macro_table_get(p, *x)) {
            const port::Vident *d = &port::intern_ents[*x];

            n = snprintf(b.data(), sizeof(b), "hc-miss %s: %.*s undef/def\n",
                         k->spath, static_cast<int>(d->len), d->s);
        }
    for (const pp::HeaderCacheRead *x :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->value_reads)) {
        pp::MacroEntry c = pp::macro_table_get(p, x->id).enabled(),
                       v = x->value;

        if (!n && (v == pp::MacroEntry::defined_only() ? !c : c != v)) {
            const port::Vident *d = &port::intern_ents[x->id];

            const char *selected_2 = nullptr;
            if (c) {
                selected_2 = "def";
            } else {
                selected_2 = "undef";
            }
            const char *selected_3 = nullptr;
            if (v == pp::MacroEntry::defined_only()) {
                selected_3 = "def";
            } else {
                selected_3 = "val";
            }
            n = snprintf(b.data(), sizeof(b), "hc-miss %s: %.*s %s/%s\n",
                         k->spath, static_cast<int>(d->len), d->s, selected_3,
                         selected_2);
        }
    }
    if (!n)
        n = snprintf(b.data(), sizeof(b),
                     "hc-miss %s: counter name or a child entry\n", k->spath);
    (void)!port::file_write_bytes(2, b.data(), static_cast<size_t>(n));
}

/* replay a matching entry for this #include; true if done */
bool header_cache_entry_serve(pp::Context *p, pp::HeaderCacheKey *k)
{
    static std::atomic<int> dbg_ = -1;
    int dbg = 0;
    const pp::HeaderCacheEntry *h =
        std::atomic_load_explicit(&k->head, std::memory_order_acquire);

    p->child_verdict_generation++; /* (child entry verdicts are for one state) */
    for (const pp::HeaderCacheEntry *e = h; e; e = e->next_variant)
        if (pp::header_cache_entry_is_valid(p, e) &&
            (!p->contained.on || pp::contained_cached_is_valid(p, e))) {
            pp::header_cache_entry_apply(p, e);
            return true;
        }
    if ((dbg = std::atomic_load_explicit(&dbg_, std::memory_order_relaxed)) < 0)
        std::atomic_store_explicit(&dbg_,
                                   dbg = getenv("VXX_HC_DEBUG") != nullptr,
                                   std::memory_order_relaxed);
    if (dbg && h)
        pp::header_cache_miss_explain(p, k, h);
    return false;
}
/* an entry's text, children spliced in, __COUNTER__ values from base */
void header_cache_text_serve(pp::Context *p, const pp::HeaderCacheEntry *e,
                             unsigned base)
{
    uint32_t pos = 0, ci = 0;

    for (uint32_t si = 0; si <= e->segment_count; si++) {
        uint32_t to = 0;
        if (si < e->segment_count) {
            to = e->segments[si].at;
        } else {
            to = static_cast<uint32_t>(e->own_length);
        }

        while (ci < e->counter_run_count && e->counter_runs[ci].off < to) {
            const pp::HeaderCacheCounterRun *c = &e->counter_runs[ci++];

            pp::output_append(p, e->own_text + pos, c->off - pos);
            pp::output_reserve(p, 24);
            p->output_length += static_cast<size_t>(pp::unsigned_format(
                p->output + p->output_length, base + c->relative));
            pos = c->off + c->len;
        }
        pp::output_append(p, e->own_text + pos, to - pos);
        pos = to;
        if (si < e->segment_count)
            pp::header_cache_text_serve(p, e->segments[si].child,
                                        base + e->segments[si].counter_delta);
    }
}

} // namespace pp

} // extern "C++"
