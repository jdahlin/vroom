/* SHF_MERGE sections: splitting into pieces and deduplicating them in 32 parallel shards. */
module;

#include "common/bytes.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- merge pieces ---------------- */

static void merge_pieces_split(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::MergeInput *m = &ctx->inputs.merge_inputs[i];
    ld::InputSection *is = &ctx->inputs.sections[m->input_section];
    const uint8_t *d = is->data;
    uint64_t n = is->size, es = is->entry_size;
    uint32_t cnt = 0;
    if (is->flags & ld::ShfStrings) {
        /* count */
        for (uint64_t p = 0; p < n;) {
            uint64_t q = p;
            if (es == 1) {
                const auto *z =
                    static_cast<const uint8_t *>(memchr(d + p, 0, n - p));
                if (!z) {
                    ld::error_report(ctx, "%s: string is not null terminated",
                                     is->name);
                    return;
                }
                q = static_cast<uint64_t>(z - d + 1);
            } else {
                bool zero = false;
                while (!zero && q + es <= n) {
                    zero = true;
                    for (uint64_t k = 0; k < es; k++)
                        zero &= d[q + k] == 0;
                    q += es;
                }
                if (!zero) {
                    ld::error_report(ctx, "%s: string is not null terminated",
                                     is->name);
                    return;
                }
            }
            cnt++;
            p = q;
        }
        m->input_offsets = static_cast<uint32_t *>(ld::region_alloc(cnt * 4));
        m->hash = static_cast<uint32_t *>(ld::region_alloc(cnt * 4));
        m->output_offsets = static_cast<uint32_t *>(ld::region_alloc(cnt * 4));
        uint32_t k = 0;
        for (uint64_t p = 0; p < n;) {
            uint64_t q = 0, len = 0;
            if (es == 1) {
                len = strlen(common::object_at<const char>(d) + p);
                q = p + len + 1;
            } else {
                q = p;
                for (;;) {
                    bool zero = true;
                    for (uint64_t j = 0; j < es; j++)
                        zero &= d[q + j] == 0;
                    if (zero)
                        break;
                    q += es;
                }
                len = q - p;
                q += es;
            }
            m->input_offsets[k] = static_cast<uint32_t>(p);
            m->hash[k] =
                static_cast<uint32_t>(common::digest_xxh3(d + p, len)) >> 1;
            k++;
            p = q;
        }
    } else {
        cnt = static_cast<uint32_t>(n / es);
        m->input_offsets = static_cast<uint32_t *>(ld::region_alloc(cnt * 4));
        m->hash = static_cast<uint32_t *>(ld::region_alloc(cnt * 4));
        m->output_offsets = static_cast<uint32_t *>(ld::region_alloc(cnt * 4));
        for (uint32_t k = 0; k < cnt; k++) {
            m->input_offsets[k] = static_cast<uint32_t>(k * es);
            m->hash[k] = static_cast<uint32_t>(common::digest_xxh3(
                             d + static_cast<uint64_t>(k) * es, es)) >>
                         1;
        }
    }
    m->piece_count = cnt;
}

/* one shard of one merge section: dedup in insertion order */
static void merge_shard_deduplicate(void *arg, size_t job_i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    uint32_t mi = static_cast<uint32_t>(job_i / 32), shard = job_i % 32;
    ld::MergeSection *mg = &ctx->inputs.merge_sections[mi];
    uint32_t total = 0;
    for (auto member : mg->members)
        total += ctx->inputs.merge_inputs[member].piece_count;
    /* the distinct pieces, by content: indexes of mg->unique_pieces[shard],
       each (merge input, piece) packed in 64 bits */
    auto &unique = mg->unique_pieces[shard];
    ld::RegionIndex pieces;
    pieces.reserve(total / 32 + 8);
    uint64_t size = 0;
    for (auto member : mg->members) {
        uint32_t mid = member;
        ld::MergeInput *m = &ctx->inputs.merge_inputs[mid];
        const uint8_t *d = ctx->inputs.sections[m->input_section].data;
        for (uint32_t p = 0; p < m->piece_count; p++) {
            uint32_t h = m->hash[p];
            if ((h >> 26) != shard)
                continue;
            uint64_t len = ld::merge_piece_length(ctx, m, p);
            auto [at, added] =
                pieces.try_emplace(h, unique.size(), [&](uint32_t i) {
                    const ld::MergeInput *m2 =
                        &ctx->inputs.merge_inputs[unique[i] >> 32];
                    auto p2 = static_cast<uint32_t>(unique[i]);
                    return ld::merge_piece_length(ctx, m2, p2) == len &&
                           !memcmp(
                               ctx->inputs.sections[m2->input_section].data +
                                   m2->input_offsets[p2],
                               d + m->input_offsets[p], len);
                });
            if (added) {
                size = common::valign_up(size, mg->alignment);
                m->output_offsets[p] = static_cast<uint32_t>(size);
                size += len;
                uint64_t piece = common::pair_key(mid, p);
                unique.push_back(piece);
                continue;
            }
            uint64_t first = unique[at];
            m->output_offsets[p] =
                ctx->inputs.merge_inputs[first >> 32]
                    .output_offsets[static_cast<uint32_t>(first)];
        }
    }
    mg->shard_sizes[shard] = size;
}

static void merge_input_fix(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::MergeInput *m = &ctx->inputs.merge_inputs[i];
    ld::MergeSection *mg =
        &ctx->inputs.merge_sections[ctx->inputs.sections[m->synthetic_section]
                                        .auxiliary_index];
    for (uint32_t p = 0; p < m->piece_count; p++)
        m->output_offsets[p] +=
            static_cast<uint32_t>(mg->shard_offsets[m->hash[p] >> 26]);
}

void merges_finalize(ld::Context *ctx)
{
    ld::parallel_for(ctx->inputs.merge_inputs.size(), ld::merge_pieces_split,
                     ctx);
    ld::parallel_for(static_cast<size_t>(ctx->inputs.merge_sections.size()) *
                         32,
                     ld::merge_shard_deduplicate, ctx);
    for (auto &merge_section : ctx->inputs.merge_sections) {
        ld::MergeSection *mg = &merge_section;
        uint64_t off = 0;
        for (int s = 0; s < 32; s++) {
            if (mg->shard_sizes[s])
                off = common::valign_up(off, mg->alignment);
            mg->shard_offsets[s] = off;
            off += mg->shard_sizes[s];
        }
        ctx->inputs.sections[mg->synthetic_section].size = off;
    }
    ld::parallel_for(ctx->inputs.merge_inputs.size(), ld::merge_input_fix, ctx);
}

} // namespace ld

} // extern "C++"
