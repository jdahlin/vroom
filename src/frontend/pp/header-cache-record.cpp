/* vcc preprocessor: header cache: recording what a region reads and writes while it runs */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <stdint.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

/* a child entry wrote id: not the level's own write any more */
static inline void header_cache_touch_write_child(pp::Context *p, uint32_t id)
{
    bool isnew = false;
    pp::HeaderCacheTouchRecord *t = pp::header_cache_touch(p, id, &isnew);

    if (t)
        t->flags = (t->flags | pp::PpHeaderCacheTouchWrite) &
                   ~static_cast<uint32_t>(pp::PpHeaderCacheTouchOwn);
}

uint64_t *header_cache_stamp_slot(pp::Context *p, uint32_t id)
{
    uint64_t **pg = &p->recording_stamps[id >> PP_MACRO_PAGE_BITS];

    if (!*pg) [[unlikely]] {
        *pg = static_cast<uint64_t *>(common::region_alloc(
            &p->permanent_region, PP_MACRO_PAGE_SIZE * sizeof(uint64_t)));
        memset(*pg, 0, PP_MACRO_PAGE_SIZE * sizeof(uint64_t));
    }
    return &(*pg)[id & (PP_MACRO_PAGE_SIZE - 1)];
}

/* a read of id (entry e) while recording; def: only definedness matters */
VNOINLINE void header_cache_read_record(pp::Context *p, uint32_t id,
                                        pp::MacroEntry e, int def)
{
    e = e.enabled();
    pp::MacroEntry selected;
    if (def) {
        if (e) {
            selected = pp::MacroEntry::defined_only();
        } else {
            selected = {};
        }
    } else {
        selected = e;
    }
    uint32_t selected_2 = 0;
    if (def == 2) {
        selected_2 = pp::PpHeaderCacheTouchGuard;
    } else {
        selected_2 = 0;
    }
    pp::header_cache_touch_read(p, id, selected, selected_2);
}

uint16_t header_cache_counter_provenance_new(pp::Context *p, uint32_t val,
                                             uint32_t off, uint32_t len,
                                             uint16_t next)
{
    if (p->recording.counter_provenance_count >=
            PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX ||
        len > 0xffff) {
        pp::header_cache_region_reject(p, __LINE__);
        return 0;
    }
    p->recording.counter_provenance[++p->recording.counter_provenance_count] =
        VCC_LITERAL(pp::HeaderCacheCounterProvenance, val, off, (uint16_t)len,
                    next);
    return static_cast<uint16_t>(p->recording.counter_provenance_count);
}

/* chain a shifted by d, followed by chain tail (shared) */
uint16_t header_cache_counter_provenance_chain(pp::Context *p, uint16_t a,
                                               uint32_t d, uint16_t tail)
{
    if (!a)
        return tail;
    {
        const pp::HeaderCacheCounterProvenance c =
            p->recording.counter_provenance[a];
        uint16_t n =
            pp::header_cache_counter_provenance_chain(p, c.next_run, d, tail);

        return pp::header_cache_counter_provenance_new(p, c.value, c.offset + d,
                                                       c.length, n);
    }
}

/* a read of an identifier with __COUNTER__ digits: at replay its name differs */
VNOINLINE void header_cache_counter_read_record(pp::Context *p,
                                                const pp::Ptok *t,
                                                pp::MacroEntry e)
{
    const pp::HeaderCacheCounterProvenance *c =
        &p->recording.counter_provenance[t->ctr];
    char *d = nullptr;

    if (e || c->next_run ||
        p->recording.counter_read_count >= PP_HEADER_CACHE_COUNTER_READ_MAX ||
        t->len > 4096) {
        pp::header_cache_region_reject(
            p,
            __LINE__); /* such a name defined as a macro, or two runs: give up */
        return;
    }
    d = static_cast<char *>(
        common::region_alloc(&p->permanent_region, t->len + 1));
    memcpy(d, t->s, t->len); /* pasted: the spelling is clean */
    p->recording.counter_reads[p->recording.counter_read_count++] = VCC_LITERAL(
        pp::HeaderCacheCounterRead, d, t->len, c->offset, c->length, c->value);
}

/* #define / #undef / pop_macro */
void macro_define_record(pp::Context *p, uint32_t id, const pp::Macro *m)
{
    if (p->recording.on) [[unlikely]]
        pp::header_cache_touch_write(p, id);
    pp::macro_table_set(p, id, m);
}

static inline bool memory_is_translation_unit(const pp::Context *p,
                                              const char *s)
{
    const auto *u = reinterpret_cast<const uint8_t *>(s);

    return (u >= p->temporary_region.base &&
            u < p->temporary_region.base + p->temporary_region.cap) ||
           (u >= p->permanent_region.base &&
            u < p->permanent_region.base + p->permanent_region.cap);
}

/* a token pp_token_next hands out while recording */
void header_cache_token_record(pp::Context *p, const pp::Ptok *t)
{
    pp::Recording *r = &p->recording;
    const pp::HeaderCacheLevel *level = &r->levels[r->level_count - 1];
    pp::Ptok *d = nullptr;

    if (t->kind == lex::LexTokenEof)
        return;
    if (r->token_count >= PP_HEADER_CACHE_TOKEN_MAX ||
        (t->loc && t->loc < level->location_base_at_start)) [[unlikely]] {
        pp::header_cache_region_reject(p, __LINE__);
        return;
    }
    d = &r->tokens[r->token_count++];
    *d = *t;
    if (pp::memory_is_translation_unit(p, t->s)) {
        if (r->spelling_bytes + t->len + 16 >
            PP_HEADER_CACHE_SPELLING_BYTES_MAX) {
            pp::header_cache_region_reject(p, __LINE__);
            return;
        }
        d->s = r->spellings + r->spelling_bytes;
        memcpy(r->spellings + r->spelling_bytes, t->s, t->len);
        memset(r->spellings + r->spelling_bytes + t->len, 0, 16);
        r->spelling_bytes += t->len + 16;
    }
    if (t->ctr) [[unlikely]] {
        if (t->flags & lex::LexTokenFlagSpliced)
            pp::header_cache_region_reject(p, __LINE__);
        for (uint16_t q = t->ctr; q; q = r->counter_provenance[q].next_run) {
            const pp::HeaderCacheCounterProvenance *c =
                &r->counter_provenance[q];

            if (r->counter_position_count <
                PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX)
                r->counter_positions[r->counter_position_count++] = VCC_LITERAL(
                    pp::HeaderCacheCounterPosition, r->token_count - 1,
                    (uint32_t)c->offset << 16 | c->length, c->value);
            else
                pp::header_cache_region_reject(p, __LINE__);
        }
    }
}

/* ---------------- entries as trees of child entries ---------------- */

struct HeaderCacheExclusionRun {
    const uint32_t *ex;
    uint32_t n;
};

static bool
header_cache_child_exclusion_has(const pp::HeaderCacheExclusionRun *xs,
                                 int lex_character_next, uint32_t id)
{
    for (int f = 0; f < lex_character_next; f++)
        for (uint32_t i = 0; i < xs[f].n; i++) /* (short, sorted) */
            if (xs[f].ex[i] >= id) {
                if (xs[f].ex[i] == id)
                    return true;
                break;
            }
    return false;
}

/* id was written by the innermost level so far */
static inline bool header_cache_level_wrote(pp::Context *p, uint32_t id)
{
    const uint64_t *st = pp::header_cache_stamp_slot(p, id);

    return static_cast<uint32_t>(*st >> 32) ==
               p->recording.levels[p->recording.level_count - 1].serial &&
           (p->recording.touches[static_cast<uint32_t>(*st)].flags &
            pp::PpHeaderCacheTouchWrite);
}

/* e's reads (all of them, as inputs) that the innermost level wrote already: into rec.child_exclusions */
static void header_cache_child_exclusions_collect(
    pp::Context *p, const pp::HeaderCacheEntry *e,
    pp::HeaderCacheExclusionRun *xs, int lex_character_next)
{
    pp::Recording *r = &p->recording;

#define KX(id)                                                                 \
    do {                                                                       \
        uint32_t id_ = (id);                                                   \
        if (pp::header_cache_level_wrote(p, id_) &&                            \
            !(lex_character_next && pp::header_cache_child_exclusion_has(      \
                                        xs, lex_character_next, id_))) {       \
            if (r->child_exclusion_count <                                     \
                PP_HEADER_CACHE_CHILD_EXCLUSION_MAX)                           \
                r->child_exclusions[r->child_exclusion_count++] = id_;         \
            else                                                               \
                pp::header_cache_region_reject(p, __LINE__);                   \
        }                                                                      \
    } while (0)
    for (const pp::HeaderCacheRead *x :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->guard_reads))
        KX(x->id);
    for (const uint32_t *x :
         pp::header_cache_elements<uint32_t>(e->undefined_reads))
        KX(*x);
    for (const pp::HeaderCacheRead *x :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->value_reads))
        KX(x->id);
#undef KX
    for (uint32_t i = 0; i < e->child_count; i++) {
        int m = lex_character_next;

        if (e->children[i].exclusion_count &&
            lex_character_next < PP_HEADER_CACHE_LEVEL_MAX)
            xs[m++] = VCC_LITERAL(pp::HeaderCacheExclusionRun,
                                  e->children[i].exclusions,
                                  e->children[i].exclusion_count);
        pp::header_cache_child_exclusions_collect(p, e->children[i].e, xs, m);
    }
}

/* every id e (with its children) writes: the innermost level's, not its own */
static void header_cache_child_writes_mark(pp::Context *p,
                                           const pp::HeaderCacheEntry *e)
{
    for (uint32_t i = 0; i < e->child_count; i++)
        pp::header_cache_child_writes_mark(p, e->children[i].e);
    for (const pp::HeaderCacheRead *x :
         pp::header_cache_elements<pp::HeaderCacheRead>(e->writes))
        pp::header_cache_touch_write_child(p, x->id);
}

/* e becomes a child entry of the innermost level (replayed or recorded in it) */
void header_cache_child_attach(pp::Context *p, const pp::HeaderCacheEntry *e)
{
    pp::Recording *r = &p->recording;
    std::array<pp::HeaderCacheExclusionRun, PP_HEADER_CACHE_LEVEL_MAX + 1> xs;
    uint32_t x0 = r->child_exclusion_count, n = 0, w = 0;

    if (r->child_count >= PP_HEADER_CACHE_CHILD_MAX) {
        pp::header_cache_region_reject(p, __LINE__);
        return;
    }
    pp::header_cache_child_exclusions_collect(p, e, xs.data(), 0);
    n = r->child_exclusion_count - x0;
    if (n > 1) {
        std::sort(r->child_exclusions + x0, r->child_exclusions + x0 + n,
                  [](uint32_t x, uint32_t y) { return x < y; });
        for (uint32_t i = 0; i < n; i++)
            if (!w ||
                r->child_exclusions[x0 + i] != r->child_exclusions[x0 + w - 1])
                r->child_exclusions[x0 + w++] = r->child_exclusions[x0 + i];
        n = w;
        r->child_exclusion_count = x0 + n;
    }
    r->children[r->child_count++] =
        VCC_LITERAL(pp::HeaderCacheRecordedChild, e, x0, n);
    pp::header_cache_child_writes_mark(p, e);
}
thread_local pp::Ptok *recording_spare_tokens;
thread_local char *recording_spare_spellings;
thread_local pp::RecordingSpareBufferSet recording_spare_buffers;

/* the region's file was just entered (top of the stack) */
void header_cache_region_begin(pp::Context *p, pp::HeaderCacheKey *k)
{
    pp::Recording *r = &p->recording;
    pp::HeaderCacheLevel *level = nullptr;

    if (!r->touches && pp::recording_spare_buffers.t) {
        /* this thread's last pp's buffers: counts are reset below, contents need no clearing */
        r->touches = pp::recording_spare_buffers.t,
        r->once_marks = pp::recording_spare_buffers.ord,
        r->counter_positions = pp::recording_spare_buffers.ctr;
        r->counter_reads = pp::recording_spare_buffers.crd,
        r->segments = pp::recording_spare_buffers.seg,
        r->counter_provenance = pp::recording_spare_buffers.cp;
        r->children = pp::recording_spare_buffers.kid,
        r->child_exclusions = pp::recording_spare_buffers.kex,
        r->lookups = pp::recording_spare_buffers.lk;
        pp::recording_spare_buffers.t = nullptr;
    }
    if (!r->touches) {
        r->touches = static_cast<pp::HeaderCacheTouchRecord *>(
            pp::address_space_reserve(PP_HEADER_CACHE_TOUCH_MAX *
                                      sizeof(pp::HeaderCacheTouchRecord)));
        r->once_marks = static_cast<pp::HeaderCacheOnceMark *>(
            pp::address_space_reserve(PP_HEADER_CACHE_ONCE_MARK_MAX *
                                      sizeof(pp::HeaderCacheOnceMark)));
        r->counter_positions = static_cast<pp::HeaderCacheCounterPosition *>(
            pp::address_space_reserve(PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX *
                                      sizeof(pp::HeaderCacheCounterPosition)));
        r->counter_reads = static_cast<pp::HeaderCacheCounterRead *>(
            pp::address_space_reserve(PP_HEADER_CACHE_COUNTER_READ_MAX *
                                      sizeof(pp::HeaderCacheCounterRead)));
        r->segments = static_cast<pp::HeaderCacheRecordedSegment *>(
            pp::address_space_reserve(PP_HEADER_CACHE_SEGMENT_MAX *
                                      sizeof(pp::HeaderCacheRecordedSegment)));
        r->counter_provenance = static_cast<pp::HeaderCacheCounterProvenance *>(
            pp::address_space_reserve(
                (PP_HEADER_CACHE_COUNTER_PROVENANCE_MAX + 1) *
                sizeof(pp::HeaderCacheCounterProvenance)));
        r->children = static_cast<pp::HeaderCacheRecordedChild *>(
            pp::address_space_reserve(PP_HEADER_CACHE_CHILD_MAX *
                                      sizeof(pp::HeaderCacheRecordedChild)));
        r->child_exclusions = static_cast<uint32_t *>(pp::address_space_reserve(
            PP_HEADER_CACHE_CHILD_EXCLUSION_MAX * sizeof(uint32_t)));
        r->lookups =
            static_cast<pp::HeaderCacheLookup *>(pp::address_space_reserve(
                PP_HEADER_CACHE_LOOKUP_MAX * sizeof(pp::HeaderCacheLookup)));
    }
    if (p->output_mode == 2 && !r->tokens) {
        if (pp::recording_spare_tokens) {
            r->tokens = pp::recording_spare_tokens,
            r->spellings = pp::recording_spare_spellings;
            pp::recording_spare_tokens = nullptr;
        } else {
            r->tokens = static_cast<pp::Ptok *>(pp::address_space_reserve(
                PP_HEADER_CACHE_TOKEN_MAX * sizeof(pp::Ptok)));
            r->spellings = static_cast<char *>(
                pp::address_space_reserve(PP_HEADER_CACHE_SPELLING_BYTES_MAX));
        }
    }
    if (!r->level_count) {
        r->touch_count = r->once_mark_count = r->counter_position_count =
            r->counter_read_count = r->segment_count =
                r->counter_provenance_count = 0;
        r->child_count = r->child_exclusion_count = 0;
        r->lookup_count = 0;
        r->token_count = 0;
        r->spelling_bytes = 0;
        r->uncacheable_levels = 0;
    }
    level = &r->levels[r->level_count++];
    r->on = 1;
    level->key = k;
    level->serial = ++r->serial;
    level->depth = p->context_depth;
    level->touches_at_start = r->touch_count;
    level->once_marks_at_start = r->once_mark_count;
    level->counter_positions_at_start = r->counter_position_count;
    level->counter_reads_at_start = r->counter_read_count;
    level->segments_at_start = r->segment_count;
    level->children_at_start = r->child_count;
    level->child_exclusions_at_start = r->child_exclusion_count;
    level->lookups_at_start = r->lookup_count;
    level->files_at_start = p->contexts[p->context_depth - 1].file_index;
    level->location_base_at_start =
        p->files[level->files_at_start].location_base;
    level->once_files_at_start = p->once_files.size();
    level->line_marks_at_start = p->line_mark_count;
    level->pushed_macros_at_start = p->pushed_macro_count;
    level->errors_at_start = p->diagnostics.error_count;
    level->warnings_at_start = p->diagnostics.warning_count;
    level->counter_at_start = p->counter_value;
    level->text_started =
        p->output_mode == 2; /* tokens: positions count from here */
    level->text_at_start = r->token_count;
    level->uses_level = 0;
    level->ndirs = 0;
    level->nfile = static_cast<uint32_t>(p->file_context_count -
                                         1); /* before the region's file */
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.miss, 1,
                                   std::memory_order_relaxed);
}

} // namespace pp

} // extern "C++"
