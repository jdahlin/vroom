/* vcc preprocessor: what the C front end asks of header-cache hits: top-level events, skipping a region */
module;

#include "common/bytes.h"
#include <stdint.h>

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
    return common::object_at<const pp::Topev>("");
}

uint64_t token_count(const pp::Context *p)
{
    return p->tokens_delivered;
}

uint64_t skipped_token_count(const pp::Context *p)
{
    return p->tokens_skipped;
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
    p->owed_spacing |= p->contexts[d0].entry->owed_spacing_at_end;
    p->context_depth = d0;
    p->tokens_delivered = s->pos;
    pp::top_event_record(p, s->e, 0, 0, 1, 1);
    return 1;
}

} // namespace pp

} // extern "C++"
