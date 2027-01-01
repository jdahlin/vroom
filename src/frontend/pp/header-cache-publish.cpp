/* vcc preprocessor: header cache: building a region's entry when it ends and publishing it */
module;

#include <algorithm>
#include <array>
#include <atomic>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module pp;

import :internal;

extern "C++" {

namespace pp
{

static void *header_cache_copy(pp::Context *p, const void *s, size_t n)
{
    void *d = nullptr;
    if (n) {
        d = pp::header_cache_allocate(p, n);
    } else {
        d = nullptr;
    }

    if (n)
        memcpy(d, s, n);
    return d;
}

static const char *header_cache_string_share(pp::Context *p, const char *s,
                                             size_t n)
{
    const char *sb = pp::shared_base();

    if (s >= sb && s < sb + (1ull << 34) && !s[n])
        return s; /* already shared (a replayed entry's): immortal */
    return static_cast<const char *>(
        pp::header_cache_blob_get(p, s, n)); /* NUL-terminated, shared */
}

/* pp_header_cache_blob_get of a token's spelling, through a small cache of recent ones */
static const char *header_cache_spelling_blob(pp::Context *p, const char *s,
                                              uint32_t len, uint8_t kind)
{
    uint64_t w = 0;
    uint32_t h = 0;
    const char *d = nullptr;

    if (kind >= lex::LexTokenLeftSquare && kind < lex::LexTokenKindCount &&
        len <= 4) {
        /* punctuators: one spelling per kind (digraphs aside) */
        uint32_t x = 0, y = 0, mk = len == 4 ? ~0u : (1u << (8 * len)) - 1;

        d = p->punctuator_blobs[kind];
        memcpy(&x, s, 4); /* (readable past the end) */
        if (d) {
            memcpy(&y, d, 4);
            if ((static_cast<const pp::HeaderCacheChunk *>(
                     static_cast<const void *>(d -
                                               sizeof(pp::HeaderCacheChunk))))
                        ->n == len &&
                !((x ^ y) & mk))
                return d;
        }
        return p->punctuator_blobs[kind] = static_cast<const char *>(
                   pp::header_cache_blob_get(p, s, len));
    }
    memcpy(&w, s, 8); /* (spellings are readable 16 bytes past their end) */
    if (len < 8)
        w &= ~(~0ull << (8 * len));
    h = common::hash_u64(w ^ len) >> 20;
    d = static_cast<const char *>(p->blob_cache[h]);
    if (d &&
        (static_cast<const pp::HeaderCacheChunk *>(
             static_cast<const void *>(d - sizeof(pp::HeaderCacheChunk))))
                ->n == len &&
        !memcmp(d, s, len))
        return d;
    d = static_cast<const char *>(pp::header_cache_blob_get(p, s, len));
    p->blob_cache[h] = d;
    return d;
}

/* tokens [L->text0, end) minus the children's: e's own tokens */
static void header_cache_tokens_collect(pp::Context *p,
                                        const pp::HeaderCacheLevel *level,
                                        size_t end, pp::HeaderCacheEntry *e)
{
    pp::Recording *r = &p->recording;
    uint32_t ns = r->segment_count - level->segments_at_start,
             nc = r->counter_position_count - level->counter_positions_at_start;
    size_t own = end - level->text_at_start, w = 0, at = level->text_at_start,
           skipped = 0;
    auto *sg = static_cast<pp::HeaderCacheSegment *>(pp::header_cache_allocate(
        p, (ns ? ns : 1) * sizeof(pp::HeaderCacheSegment)));
    auto *ct =
        static_cast<pp::HeaderCacheCounterRun *>(pp::header_cache_allocate(
            p, (nc ? nc : 1) * sizeof(pp::HeaderCacheCounterRun)));
    uint32_t ci = level->counter_positions_at_start;
    pp::HeaderCacheToken *tk = nullptr;
    common::vector<pp::Ptok, common::RegionAllocator> escaped(
        common::RegionAllocator{&p->temporary_region});
    const char *sb = pp::shared_base();

    for (uint32_t i = level->segments_at_start; i < r->segment_count; i++)
        own -= r->segments[i].end - r->segments[i].start;
    tk = static_cast<pp::HeaderCacheToken *>(common::region_alloc(
        &p->temporary_region, (own ? own : 1) * sizeof(pp::HeaderCacheToken)));
    for (uint32_t i = level->segments_at_start; i <= r->segment_count; i++) {
        size_t to = 0;
        if (i < r->segment_count) {
            to = r->segments[i].start;
        } else {
            to = end;
        }

        for (; ci < r->counter_position_count &&
               r->counter_positions[ci].position < to;
             ci++)
            ct[ci - level->counter_positions_at_start] = VCC_LITERAL(
                pp::HeaderCacheCounterRun,
                (uint32_t)(r->counter_positions[ci].position -
                           level->text_at_start - skipped),
                r->counter_positions[ci].len,
                r->counter_positions[ci].val - level->counter_at_start);
        for (; at < to; at++, w++) {
            pp::Ptok t = r->tokens[at];
            pp::HeaderCacheToken *h = &tk[w];

            if (t.loc) {
                t.loc = t.loc - level->location_base_at_start + 1;
            } else {
                t.loc = 0;
            }
            t.ctr = 0;
            *h = VCC_LITERAL(pp::HeaderCacheToken, 0, t.loc, t.kind, t.flags,
                             (uint16_t)t.len);
            /* (a clean identifier is spelled as its id: --vcc-tokhash checks both) */
            if (t.kind == lex::LexTokenIdentifier && t.id &&
                !(t.flags & lex::LexTokenFlagSpliced) && t.len <= 0xffff &&
                /* (C++'s module and import marks are spelled longer) */
                t.len == port::intern_ents[t.id].len) {
                h->spelling = t.id;
                continue;
            }
            if (t.kind != lex::LexTokenIdentifier && !t.id && t.len <= 0xffff &&
                !(t.flags & PP_HEADER_CACHE_TOKEN_ESCAPE)) {
                const char *d =
                    pp::header_cache_spelling_blob(p, t.s, t.len, t.kind);

                if (!sb)
                    sb = pp::shared_base();
                h->spelling =
                    static_cast<uint32_t>(static_cast<size_t>(d - sb) >> 4) + 1;
                continue;
            }
            /* escape: the full token, its spelling stored */
            t.s = static_cast<const char *>(
                pp::header_cache_blob_get(p, t.s, t.len));
            *h = VCC_LITERAL(pp::HeaderCacheToken, escaped.size(), t.loc,
                             t.kind, PP_HEADER_CACHE_TOKEN_ESCAPE, 0);
            escaped.push_back(t);
        }
        if (i < r->segment_count) {
            sg[i - level->segments_at_start] = VCC_LITERAL(
                pp::HeaderCacheSegment, (uint32_t)w,
                r->segments[i].counter_at_start - level->counter_at_start,
                r->segments[i].child,
                r->segments[i].location_base_at_start -
                    level->location_base_at_start);
            skipped += r->segments[i].end - r->segments[i].start;
            at = r->segments[i].end;
        }
    }
    {
        /* outermost brace pairs with no child spliced in (pp_lazy_body_skip) */
        uint32_t nb = 0, depth = 0, open = 0, si = 0, *br = nullptr;

        for (size_t k = 0; k < w; k++)
            nb += tk[k].kind == lex::LexTokenLeftBrace;
        br = static_cast<uint32_t *>(
            pp::header_cache_allocate(p, (nb ? nb : 1) * 2 * sizeof(uint32_t)));
        nb = 0;
        for (size_t k = 0; k < w; k++) {
            if (tk[k].kind == lex::LexTokenLeftBrace) {
                if (!depth++)
                    open = static_cast<uint32_t>(k);
            } else if (tk[k].kind == lex::LexTokenRightBrace && depth &&
                       !--depth) {
                while (si < ns && sg[si].at <= open)
                    si++;
                if (si >= ns || sg[si].at > k)
                    br[2 * nb] = open,
                           br[2 * nb + 1] = static_cast<uint32_t>(k), nb++;
            }
        }
        e->brace_pairs = br;
        e->brace_pair_count = nb;
    }
    e->own_tokens =
        static_cast<const pp::HeaderCacheToken *>(pp::header_cache_blob_get(
            p, tk, own * sizeof(pp::HeaderCacheToken))); /* (16-aligned) */
    e->escape_tokens = static_cast<const pp::Ptok *>(
        !escaped.empty()
            ? pp::header_cache_copy(p, escaped.data(),
                                    escaped.size() * sizeof(pp::Ptok))
            : nullptr);
    e->own_length = own;
    e->total_length = end - level->text_at_start;
    e->segments = sg;
    e->segment_count = ns;
    e->counter_runs = ct;
    e->counter_run_count = nc;
    e->has_content = 1;
}

/* bytes an entry holds before sharing, by kind (VXX_HC_DEBUG; VXX_HC_PUB=1: a line per entry) */
static void header_cache_bytes_account(const pp::HeaderCacheEntry *e,
                                       const pp::HeaderCacheKey *k)
{
    static std::atomic<int> pub_ = -1;
    size_t rd =
        common::align_up_power<size_t>(
            e->guard_reads.n * sizeof(pp::HeaderCacheRead), 16) +
        common::align_up_power<size_t>(e->undefined_reads.n * 4, 16) +
        common::align_up_power<size_t>(
            e->value_reads.n * sizeof(pp::HeaderCacheRead), 16) +
        common::align_up_power<size_t>(
            e->counter_name_read_count * sizeof(pp::HeaderCacheCounterNameRead),
            16);
    size_t dl = common::align_up_power<size_t>(
               e->writes.n * sizeof(pp::HeaderCacheRead), 16),
           on = common::align_up_power<size_t>(
                    e->once_mark_count * sizeof(pp::HeaderCacheOnceMark), 16) +
                common::align_up_power<size_t>(e->once_addition_count * 8, 16);
    size_t fe = common::align_up_power<size_t>(
               e->file_count * sizeof(pp::HeaderCacheFile), 16),
           tx = 0,
           sg = common::align_up_power<size_t>(
                    e->segment_count * sizeof(pp::HeaderCacheSegment), 16) +
                common::align_up_power<size_t>(
                    e->counter_run_count * sizeof(pp::HeaderCacheCounterRun),
                    16);
    int pub = 0;

    for (uint32_t i = 0; i < e->file_count; i++)
        fe += common::align_up_power<size_t>(e->files[i].namelen + 1, 16) +
              common::align_up_power<size_t>(strlen(e->files[i].spath) + 1, 16);
    tx = e->own_tokens ? common::align_up_power<size_t>(
                             e->own_length * sizeof(*e->own_tokens), 16)
                       : common::align_up_power<size_t>(e->own_length + 1, 16);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.b_rd, rd,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.b_dl, dl,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.b_once, on,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.b_fe, fe,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.b_text, tx,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.b_seg, sg,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(
        &pp::header_cache_statistics.b_ent,
        common::align_up_power<size_t>(sizeof(pp::HeaderCacheEntry), 16),
        std::memory_order_relaxed);
    if ((pub = std::atomic_load_explicit(&pub_, std::memory_order_relaxed)) < 0)
        std::atomic_store_explicit(&pub_, pub = getenv("VXX_HC_PUB") != nullptr,
                                   std::memory_order_relaxed);
    if (pub) {
        std::array<char, 600> b;
        int n =
            snprintf(b.data(), sizeof(b), "hc-pub %s %zu %zu %zu %zu %zu %zu\n",
                     k->spath, rd, dl, on, fe, tx, sg);

        (void)!port::file_write_bytes(2, b.data(), static_cast<size_t>(n));
    }
}

/* the entry for the innermost level, which ends at output offset end */
static pp::HeaderCacheEntry *
header_cache_entry_publish(pp::Context *p, const pp::HeaderCacheLevel *level,
                           size_t end)
{
    pp::Recording *r = &p->recording;
    auto *e = static_cast<pp::HeaderCacheEntry *>(
        pp::header_cache_allocate(p, sizeof(pp::HeaderCacheEntry)));
    uint32_t nrg = 0, nru = 0, nrv = 0, ndl = 0, *ru = nullptr;
    pp::HeaderCacheRead *rg = nullptr, *rv = nullptr, *dl = nullptr;
    pp::HeaderCacheFile *fe = nullptr;

    memset(e, 0, sizeof(*e));
    for (uint32_t i = level->touches_at_start; i < r->touch_count; i++) {
        const pp::HeaderCacheTouchRecord *t = &r->touches[i];

        if (t->flags & pp::PpHeaderCacheTouchRead) {
            if ((t->flags & pp::PpHeaderCacheTouchGuard) &&
                (t->v == pp::MacroEntry::defined_only() || !t->v))
                nrg++;
            else if (t->v)
                nrv++;
            else
                nru++;
        }
        ndl += (t->flags & pp::PpHeaderCacheTouchOwn) != 0;
    }
    /* scratch in tmp: the stored form is the shared chunks */
    rg = static_cast<pp::HeaderCacheRead *>(common::region_alloc(
        &p->temporary_region, (nrg ? nrg : 1) * sizeof(*rg)));
    ru = static_cast<uint32_t *>(common::region_alloc(
        &p->temporary_region, (nru ? nru : 1) * sizeof(*ru)));
    rv = static_cast<pp::HeaderCacheRead *>(common::region_alloc(
        &p->temporary_region, (nrv ? nrv : 1) * sizeof(*rv)));
    dl = static_cast<pp::HeaderCacheRead *>(common::region_alloc(
        &p->temporary_region, (ndl ? ndl : 1) * sizeof(*dl)));
    nrg = nru = nrv = ndl = 0;
    for (uint32_t i = level->touches_at_start; i < r->touch_count; i++) {
        const pp::HeaderCacheTouchRecord *t = &r->touches[i];

        if (t->flags & pp::PpHeaderCacheTouchRead) {
            if ((t->flags & pp::PpHeaderCacheTouchGuard) &&
                (t->v == pp::MacroEntry::defined_only() || !t->v))
                rg[nrg++] = VCC_LITERAL(pp::HeaderCacheRead, t->id, 0, t->v);
            else if (t->v)
                rv[nrv++] = VCC_LITERAL(pp::HeaderCacheRead, t->id, 0, t->v);
            else
                ru[nru++] = t->id;
        }
        if (t->flags &
            pp::PpHeaderCacheTouchOwn) /* (a child's last write is in the child) */
            dl[ndl++] = VCC_LITERAL(pp::HeaderCacheRead, t->id, 0,
                                    pp::macro_table_get(p, t->id).enabled());
    }
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.nru, nru,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.nrv, nrv,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.ndl, ndl,
                                   std::memory_order_relaxed);
    std::atomic_fetch_add_explicit(&pp::header_cache_statistics.nfe,
                                   p->file_count - level->files_at_start,
                                   std::memory_order_relaxed);
    e->guard_reads = pp::header_cache_vector_store(p, rg, nrg, sizeof(*rg));
    e->undefined_reads = pp::header_cache_vector_store(p, ru, nru, sizeof(*ru));
    e->value_reads = pp::header_cache_vector_store(p, rv, nrv, sizeof(*rv));
    e->writes = pp::header_cache_vector_store(p, dl, ndl, sizeof(*dl));
    {
        uint32_t nk = r->child_count - level->children_at_start;
        auto *kd =
            static_cast<pp::HeaderCacheChild *>(pp::header_cache_allocate(
                p, (nk ? nk : 1) * sizeof(pp::HeaderCacheChild)));

        for (uint32_t i = 0; i < nk; i++) {
            const pp::HeaderCacheRecordedChild *k =
                &r->children[level->children_at_start + i];

            const uint32_t *exclusions = nullptr;
            if (k->exclusion_count)
                exclusions =
                    static_cast<const uint32_t *>(pp::header_cache_copy(
                        p, r->child_exclusions + k->exclusions_start,
                        k->exclusion_count * sizeof(uint32_t)));
            kd[i] = pp::HeaderCacheChild{.e = k->e,
                                         .exclusions = exclusions,
                                         .exclusion_count = k->exclusion_count};
        }
        e->children = kd;
        e->child_count = nk;
    }
    e->lookup_count = r->lookup_count - level->lookups_at_start;
    if (e->lookup_count) {
        auto *lk =
            static_cast<pp::HeaderCacheLookup *>(pp::header_cache_allocate(
                p, e->lookup_count * sizeof(pp::HeaderCacheLookup)));

        for (uint32_t i = 0; i < e->lookup_count; i++) {
            const pp::HeaderCacheLookup *l =
                &r->lookups[level->lookups_at_start + i];

            lk[i] = *l;
            lk[i].name =
                pp::header_cache_string_share(p, l->name, l->name_length);
            if (l->from) {
                lk[i].from =
                    pp::header_cache_string_share(p, l->from, strlen(l->from));
            } else {
                lk[i].from = nullptr;
            }
            if (l->path) {
                lk[i].path =
                    pp::header_cache_string_share(p, l->path, strlen(l->path));
            } else {
                lk[i].path = nullptr;
            }
        }
        e->lookups = lk;
    }
    e->once_marks =
        static_cast<const pp::HeaderCacheOnceMark *>(pp::header_cache_copy(
            p, r->once_marks + level->once_marks_at_start,
            (r->once_mark_count - level->once_marks_at_start) *
                sizeof(pp::HeaderCacheOnceMark)));
    e->once_mark_count = r->once_mark_count - level->once_marks_at_start;
    e->once_additions =
        static_cast<const lex::File *const *>(pp::header_cache_copy(
            p, p->once_files.data() + level->once_files_at_start,
            (p->once_files.size() - level->once_files_at_start) *
                sizeof(p->once_files[0])));
    e->once_addition_count = p->once_files.size() - level->once_files_at_start;
    e->file_count = p->file_count - level->files_at_start;
    fe = static_cast<pp::HeaderCacheFile *>(pp::header_cache_allocate(
        p, (e->file_count ? e->file_count : 1) * sizeof(pp::HeaderCacheFile)));
    for (uint32_t i = 0; i < e->file_count; i++) {
        const pp::FileEntry *f = &p->files[level->files_at_start + i];

        fe[i] = VCC_LITERAL(
            pp::HeaderCacheFile, f->lex_file, f->skeleton,
            pp::header_cache_string_share(p, f->name, f->name_length),
            pp::header_cache_string_share(p, f->spelled_path,
                                          strlen(f->spelled_path)),
            f->name_length, f->location_base - level->location_base_at_start,
            f->is_system, f->guard_open);
    }
    e->files = fe;
    e->token_span = p->next_location_base - level->location_base_at_start;
    e->counter_delta = p->counter_value - level->counter_at_start;
    e->owed_spacing_at_end = p->owed_spacing;
    if (level->uses_level) {
        e->include_level = static_cast<int32_t>(level->nfile);
    } else {
        e->include_level = -1;
    }
    e->search_directory_count = level->ndirs;
    e->search_path_signature = p->search_path_signatures[level->ndirs];
    {
        auto *cr = static_cast<pp::HeaderCacheCounterNameRead *>(
            pp::header_cache_allocate(
                p, (r->counter_read_count - level->counter_reads_at_start
                        ? r->counter_read_count - level->counter_reads_at_start
                        : 1) *
                       sizeof(pp::HeaderCacheCounterNameRead)));

        for (uint32_t i = level->counter_reads_at_start;
             i < r->counter_read_count; i++) {
            const pp::HeaderCacheCounterRead *c = &r->counter_reads[i];

            cr[i - level->counter_reads_at_start] = VCC_LITERAL(
                pp::HeaderCacheCounterNameRead,
                pp::header_cache_string_share(p, c->s, c->len), c->len, c->off,
                c->dlen, c->val - level->counter_at_start);
        }
        e->counter_name_reads = cr;
        e->counter_name_read_count =
            r->counter_read_count - level->counter_reads_at_start;
    }
    if (p->output_mode == 2) {
        if (end > level->text_at_start)
            pp::header_cache_tokens_collect(p, level, end, e);
    } else if (level->text_started) {
        /* own text: the output minus the children's texts */
        uint32_t ns = r->segment_count - level->segments_at_start,
                 nc = r->counter_position_count -
                      level->counter_positions_at_start;
        size_t own = end - level->text_at_start;
        char *t = nullptr;
        auto *sg =
            static_cast<pp::HeaderCacheSegment *>(pp::header_cache_allocate(
                p, (ns ? ns : 1) * sizeof(pp::HeaderCacheSegment)));
        auto *ct =
            static_cast<pp::HeaderCacheCounterRun *>(pp::header_cache_allocate(
                p, (nc ? nc : 1) * sizeof(pp::HeaderCacheCounterRun)));
        size_t w = 0, at = level->text_at_start, skipped = 0;
        uint32_t ci = level->counter_positions_at_start;

        for (uint32_t i = level->segments_at_start; i < r->segment_count; i++)
            own -= r->segments[i].end - r->segments[i].start;
        t = static_cast<char *>(
            common::region_alloc(&p->temporary_region, own + 1));
        for (uint32_t i = level->segments_at_start; i <= r->segment_count;
             i++) {
            size_t to = 0;
            if (i < r->segment_count) {
                to = r->segments[i].start;
            } else {
                to = end;
            }

            for (; ci < r->counter_position_count &&
                   r->counter_positions[ci].position < to;
                 ci++)
                ct[ci - level->counter_positions_at_start] = VCC_LITERAL(
                    pp::HeaderCacheCounterRun,
                    (uint32_t)(r->counter_positions[ci].position -
                               level->text_at_start - skipped),
                    r->counter_positions[ci].len,
                    r->counter_positions[ci].val - level->counter_at_start);
            memcpy(t + w, p->output + at, to - at);
            w += to - at;
            if (i < r->segment_count) {
                sg[i - level->segments_at_start] = VCC_LITERAL(
                    pp::HeaderCacheSegment, (uint32_t)w,
                    r->segments[i].counter_at_start - level->counter_at_start,
                    r->segments[i].child, 0);
                skipped += r->segments[i].end - r->segments[i].start;
                at = r->segments[i].end;
            }
        }
        e->own_text = static_cast<const char *>(pp::header_cache_blob_get(
            p, t, own)); /* variants often print the same */
        e->own_length = own;
        e->total_length = end - level->text_at_start;
        e->segments = sg;
        e->segment_count = ns;
        e->counter_runs = ct;
        e->counter_run_count = nc;
        e->has_content = 1;
        e->first_at_line_start = level->first_sol;
        e->end_column = p->output_column != 0;
        e->directive_on_line_at_end = p->directive_on_line;
        e->previous_kind = p->previous_kind,
        e->previous_is_wide_prefix = p->previous_is_wide_prefix,
        e->previous_after_period = p->previous_after_period;
    }
    pp::header_cache_bytes_account(e, level->key);
    return e;
}

/* the innermost region's file context is being popped */
void header_cache_region_end(pp::Context *p)
{
    pp::Recording *r = &p->recording;
    pp::HeaderCacheLevel *level = &r->levels[r->level_count - 1],
                         *header_cache_level = nullptr;
    pp::HeaderCacheKey *k = level->key;
    pp::HeaderCacheEntry *e = nullptr;
    bool linked = false;
    size_t sz = 0;

    if (r->level_count - 1 < r->uncacheable_levels ||
        p->diagnostics.error_count != level->errors_at_start ||
        p->diagnostics.warning_count != level->warnings_at_start ||
        p->line_mark_count != level->line_marks_at_start ||
        p->pushed_macro_count != level->pushed_macros_at_start ||
        p->once_files.size() < level->once_files_at_start) {
        if (r->level_count - 1 >= r->uncacheable_levels)
            r->uncacheable_levels =
                r->level_count; /* the enclosing regions saw it too */
        std::atomic_fetch_add_explicit(&pp::header_cache_statistics.uncacheable,
                                       1, std::memory_order_relaxed);
        if (getenv("VXX_HC_DEBUG")) {
            std::array<char, 512> b;
            int n = snprintf(
                b.data(), sizeof(b),
                "hc-bad %s: line %d errors %d warns %d nlm %u\n", k->spath,
                r->uncacheable_line,
                p->diagnostics.error_count - level->errors_at_start,
                p->diagnostics.warning_count - level->warnings_at_start,
                p->line_mark_count - level->line_marks_at_start);

            (void)!port::file_write_bytes(2, b.data(), static_cast<size_t>(n));
        }
    } else {
        sz = (r->touch_count - level->touches_at_start) * 16 +
             (p->file_count - level->files_at_start) *
                 (sizeof(pp::HeaderCacheFile) + 64) +
             sizeof(pp::HeaderCacheEntry);
        if (pp::header_cache_memory_limit &&
            std::atomic_load_explicit(&pp::header_cache_statistics.mem,
                                      std::memory_order_relaxed) +
                    sz >
                pp::header_cache_memory_limit) {
            /* full: the enclosing entries would need this one as a child */
            std::atomic_fetch_add_explicit(&pp::header_cache_statistics.full, 1,
                                           std::memory_order_relaxed);
            r->uncacheable_levels = r->level_count;
        } else {
            p->entry_bytes = 0;
            size_t selected = 0;
            if (p->output_mode == 2) {
                selected = r->token_count;
            } else {
                selected = p->output_length;
            }
            e = pp::header_cache_entry_publish(p, level, selected);
            std::atomic_fetch_add_explicit(&pp::header_cache_statistics.mem,
                                           p->entry_bytes,
                                           std::memory_order_relaxed);
            std::atomic_fetch_add_explicit(
                &pp::header_cache_statistics.bytes_rec, e->own_length,
                std::memory_order_relaxed);
            if (std::atomic_load_explicit(&k->variant_count,
                                          std::memory_order_relaxed) >=
                PP_HEADER_CACHE_VARIANT_MAX) {
                /* not listed (too many variants), but a child of the enclosing entries */
                std::atomic_fetch_add_explicit(
                    &pp::header_cache_statistics.full, 1,
                    std::memory_order_relaxed);
            } else {
                linked = true;
                std::atomic_fetch_add_explicit(&pp::header_cache_statistics.rec,
                                               1, std::memory_order_relaxed);
                std::atomic_fetch_add_explicit(&k->variant_count, 1,
                                               std::memory_order_relaxed);
                e->next_variant = std::atomic_load_explicit(
                    &k->head, std::memory_order_relaxed);
                while (!std::atomic_compare_exchange_weak_explicit(
                    &k->head, &e->next_variant, e, std::memory_order_release,
                    std::memory_order_relaxed))
                    ;
            }
        }
    }
    if (r->level_count == 1 && p->top_region_recording) {
        const void *selected_2 = nullptr;
        if (linked) {
            selected_2 = e;
        } else {
            selected_2 = nullptr;
        }
        pp::top_event_record(p, selected_2, 0, 0, 1, 0);
        p->top_region_recording = 0;
    }
    r->level_count--;
    r->uncacheable_levels = std::min(r->uncacheable_levels, r->level_count);
    if (!r->level_count) {
        r->on = 0;
        return;
    }
    /* the level's touches end (its reads and writes are in e, which the enclosing level gets as a child) */
    header_cache_level = &r->levels[r->level_count - 1];
    for (uint32_t i = r->touch_count; i-- > level->touches_at_start;)
        *pp::header_cache_stamp_slot(p, r->touches[i].id) =
            r->touches[i].previous_stamp;
    r->touch_count = level->touches_at_start;
    r->child_count = level->children_at_start;
    r->child_exclusion_count = level->child_exclusions_at_start;
    r->lookup_count =
        level
            ->lookups_at_start; /* (they are in e, or the enclosing levels are not cacheable either) */
    {
        uint32_t w = level->once_marks_at_start;

        for (uint32_t i = level->once_marks_at_start; i < r->once_mark_count;
             i++)
            if (!r->once_marks[i].was_present ||
                pp::once_file_find(p, r->once_marks[i].f) <
                    static_cast<int>(header_cache_level->once_files_at_start))
                r->once_marks[w++] = r->once_marks[i];
        r->once_mark_count = w;
    }
    if (e) {
        /* the level's own counter digits and children are inside its entry */
        r->counter_position_count = level->counter_positions_at_start;
        r->segment_count = level->segments_at_start;
        if (e->has_content)
            r->segments[r->segment_count++] = VCC_LITERAL(
                pp::HeaderCacheRecordedSegment, level->text_at_start,
                p->output_mode == 2 ? r->token_count : p->output_length, e,
                level->counter_at_start, level->location_base_at_start);
        pp::header_cache_child_attach(p, e);
    }
}

} // namespace pp

} // extern "C++"
