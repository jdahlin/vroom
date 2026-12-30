/* vcc preprocessor: what the C front end asks of header-cache hits: top-level events, hit regions, skipping a hit */
module;

#include <stdint.h>
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

const pp::Topev *top_events(const pp::Context *p, uint32_t *n)
{
    *n = p->top_event_count;
    if (p->top_events_full) {
        return nullptr;
    }
    if (p->top_events) {
        return p->top_events;
    }
    return reinterpret_cast<const pp::Topev *>("");
}

uint64_t token_count(const pp::Context *p)
{
    return p->tokens_delivered;
}

uint64_t skipped_token_count(const pp::Context *p)
{
    return p->tokens_skipped;
}

bool hit_open_get(const pp::Context *p, uint64_t *b, const void **he,
                  uint32_t *base, unsigned *ctr, uint32_t *span)
{
    if (!p->open_hit_count)
        return false;
    *b = p->open_hits[p->open_hit_count - 1].pos;
    *he = p->open_hits[p->open_hit_count - 1].he;
    if (base)
        *base = p->open_hits[p->open_hit_count - 1].base,
        *ctr = p->open_hits[p->open_hit_count - 1].ctr,
        *span = (static_cast<const pp::HeaderCacheEntry *>(*he))->token_span;
    return true;
}

uint64_t hit_token_count(const void *he)
{
    return (static_cast<const pp::HeaderCacheEntry *>(he))->total_length;
}

const pp::Hitreg *hit_regions(const pp::Context *p, uint32_t *n)
{
    *n = p->hit_region_count;
    return p->hit_regions;
}

/* VCC_DRCOV: a header-cache hit just applied; its replay (if any) is the context at depth d */
void coverage_hit_begin(pp::Context *p, int d0)
{
    if (!p->hit_regions)
        p->hit_regions = static_cast<pp::Hitreg *>(common::region_alloc(
            &p->permanent_region, PP_COVERAGE_HIT_MAX * sizeof(pp::Hitreg)));
    if (p->context_depth > d0 && p->contexts[d0].type == pp::PpContextServed &&
        p->contexts[d0].entry == p->header_cache_last_entry) {
        if (p->open_hit_count < 64) {
            p->open_hits[p->open_hit_count].pos = p->tokens_delivered,
            p->open_hits[p->open_hit_count].depth = p->context_depth;
            p->open_hits[p->open_hit_count].base = p->contexts[d0].location,
            p->open_hits[p->open_hit_count].ctr = p->contexts[d0].counter_base;
            p->open_hits[p->open_hit_count++].he = p->header_cache_last_entry;
        }
    }
}

/* VCC_DRCOV: the replay context at the top of the stack is done */
void coverage_hit_end(pp::Context *p)
{
    if (p->open_hit_count &&
        p->open_hits[p->open_hit_count - 1].depth == p->context_depth) {
        p->open_hit_count--;
        if (p->hit_region_count < PP_COVERAGE_HIT_MAX &&
            p->tokens_delivered > p->open_hits[p->open_hit_count].pos)
            p->hit_regions[p->hit_region_count++] = VCC_LITERAL(
                pp::Hitreg, p->open_hits[p->open_hit_count].pos,
                p->tokens_delivered, (uint32_t)p->file_context_count,
                p->open_hits[p->open_hit_count].he);
    }
}

int top_region_skip(pp::Context *p)
{
    const pp::Topev *s = nullptr;
    if (p->top_event_count && !p->top_events_full) {
        s = &p->top_events[p->top_event_count - 1];
    } else {
        s = nullptr;
    }
    int d0 = -1;

    if (!s || s->end || !s->hit || s->pos + 1 != p->tokens_delivered)
        return 0;
    for (int d = p->context_depth - 1; d >= 0; d--)
        if (p->contexts[d].type == pp::PpContextServed &&
            p->contexts[d].top_level == 2) {
            d0 = d;
            break;
        }
    if (d0 < 0 || p->contexts[d0].entry != s->e)
        return 0;
    for (int d = d0 + 1; d < p->context_depth; d++)
        if (p->contexts[d].type != pp::PpContextServed)
            return 0;
    p->tokens_skipped += p->contexts[d0].entry->total_length;
    while (p->open_hit_count && p->open_hits[p->open_hit_count - 1].depth > d0)
        p->open_hit_count--; /* (VCC_DRCOV: dropped, not counted as a hit) */
    p->owed_spacing |= p->contexts[d0].entry->owed_spacing_at_end;
    p->context_depth = d0;
    p->tokens_delivered = s->pos;
    pp::top_event_record(p, s->e, 0, 0, 1, 1);
    return 1;
}
/*
 * Per-region declaration replay (frontend/cplusplus/c/replay.cpp): drop the rest of the
 * innermost open hit, whose first token was the last one delivered, as
 * pp_top_region_skip does for a top-level region.  0 if that is not the case.
 */
int hit_skip(pp::Context *p, int dry)
{
    int d0 = 0, top = 0;

    if (!p->open_hit_count ||
        p->open_hits[p->open_hit_count - 1].pos + 1 != p->tokens_delivered)
        return 0;
    d0 = p->open_hits[p->open_hit_count - 1].depth - 1;
    if (d0 < 0 || p->contexts[d0].type != pp::PpContextServed ||
        p->contexts[d0].entry != p->open_hits[p->open_hit_count - 1].he)
        return 0;
    for (int d = d0 + 1; d < p->context_depth; d++)
        if (p->contexts[d].type != pp::PpContextServed)
            return 0;
    if (p->recording.on && !p->contexts[d0].unrecorded)
        return 0; /* an enclosing header is being recorded: it needs the tokens */
    top = p->contexts[d0].top_level;
    if (top == 2) {
        const pp::Topev *t = nullptr;
        if (p->top_event_count && !p->top_events_full) {
            t = &p->top_events[p->top_event_count - 1];
        } else {
            t = nullptr;
        }

        if (!t || t->end || !t->hit || t->pos + 1 != p->tokens_delivered ||
            t->e != p->contexts[d0].entry)
            return 0;
        if (dry) {
            return 1;
        }
        return pp::top_region_skip(p);
    }
    if (dry)
        return 1;
    p->tokens_skipped += p->contexts[d0].entry->total_length;
    while (p->open_hit_count && p->open_hits[p->open_hit_count - 1].depth > d0)
        p->open_hit_count--;
    if (top)
        p->owed_spacing |= p->contexts[d0].entry->owed_spacing_at_end;
    p->context_depth = d0;
    p->tokens_delivered--;
    return 1;
}

} // namespace pp

} // extern "C++"
