/* SHF_MERGE sections: splitting into pieces and deduplicating them in 32 parallel shards. */

#include "ld-internal.h"
#include "common/span.h"

namespace ld
{

/* ---------------- merge pieces ---------------- */

static void merge_pieces_split(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::MergeInput *m = &ctx->inputs.merge_inputs.v[i];
    ld::InputSection *is = &ctx->inputs.sections.v[m->input_section];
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
                len = strlen(reinterpret_cast<const char *>(d) + p);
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
    ld::MergeSection *mg = &ctx->inputs.merge_sections.v[mi];
    uint32_t total = 0;
    for (auto member : mg->members)
        total += ctx->inputs.merge_inputs.v[member].piece_count;
    uint32_t cap = 16;
    while (cap < total / 16 + 16)
        cap *= 2;
    /* table of (mergein, piece) packed in u64; key compare by content */
    auto *tab = static_cast<uint64_t *>(
        ld::region_alloc(static_cast<uint64_t>(cap) * 8));
    memset(tab, 0xff, static_cast<uint64_t>(cap) * 8);
    auto *thash = static_cast<uint32_t *>(
        ld::region_alloc(static_cast<uint64_t>(cap) * 4));
    uint32_t used = 0;
    uint64_t size = 0;
    for (auto member : mg->members) {
        uint32_t mid = member;
        ld::MergeInput *m = &ctx->inputs.merge_inputs.v[mid];
        const uint8_t *d = ctx->inputs.sections.v[m->input_section].data;
        for (uint32_t p = 0; p < m->piece_count; p++) {
            uint32_t h = m->hash[p];
            if ((h >> 26) != shard)
                continue;
            uint64_t len = ld::merge_piece_length(ctx, m, p);
            if ((used + 1) * 2 > cap) {
                /* grow */
                uint32_t nc = cap * 2;
                auto *nt = static_cast<uint64_t *>(
                    ld::region_alloc(static_cast<uint64_t>(nc) * 8));
                auto *nh = static_cast<uint32_t *>(
                    ld::region_alloc(static_cast<uint64_t>(nc) * 4));
                memset(nt, 0xff, static_cast<uint64_t>(nc) * 8);
                for (uint32_t j = 0; j < cap; j++)
                    if (tab[j] != UINT64_MAX) {
                        uint32_t x = (thash[j] * 0x9E3779B1u) & (nc - 1);
                        while (nt[x] != UINT64_MAX)
                            x = (x + 1) & (nc - 1);
                        nt[x] = tab[j];
                        nh[x] = thash[j];
                    }
                tab = nt;
                thash = nh;
                cap = nc;
            }
            uint32_t x = (h * 0x9E3779B1u) & (cap - 1);
            for (;;) {
                if (tab[x] == UINT64_MAX) {
                    size = ld::value_align_up(size, mg->alignment);
                    m->output_offsets[p] = static_cast<uint32_t>(size);
                    size += len;
                    tab[x] = static_cast<uint64_t>(mid) << 32 | p;
                    thash[x] = h;
                    used++;
                    VVEC_PUSH(mg->unique_pieces[shard], tab[x],
                              ld::region_alloc);
                    break;
                }
                if (thash[x] == h) {
                    ld::MergeInput *m2 =
                        &ctx->inputs.merge_inputs.v[tab[x] >> 32];
                    auto p2 = static_cast<uint32_t>(tab[x]);
                    if (ld::merge_piece_length(ctx, m2, p2) == len &&
                        !memcmp(ctx->inputs.sections.v[m2->input_section].data +
                                    m2->input_offsets[p2],
                                d + m->input_offsets[p], len)) {
                        m->output_offsets[p] = m2->output_offsets[p2];
                        break;
                    }
                }
                x = (x + 1) & (cap - 1);
            }
        }
    }
    mg->shard_sizes[shard] = size;
}

static void merge_input_fix(void *arg, size_t i)
{
    auto *ctx = static_cast<ld::Context *>(arg);
    ld::MergeInput *m = &ctx->inputs.merge_inputs.v[i];
    ld::MergeSection *mg =
        &ctx->inputs.merge_sections
             .v[ctx->inputs.sections.v[m->synthetic_section].auxiliary_index];
    for (uint32_t p = 0; p < m->piece_count; p++)
        m->output_offsets[p] +=
            static_cast<uint32_t>(mg->shard_offsets[m->hash[p] >> 26]);
}

VPRIV void merges_finalize(ld::Context *ctx)
{
    ld::parallel_for(ctx->inputs.merge_inputs.n, ld::merge_pieces_split, ctx);
    ld::parallel_for(static_cast<size_t>(ctx->inputs.merge_sections.n) * 32,
                     ld::merge_shard_deduplicate, ctx);
    for (auto &merge_section : ctx->inputs.merge_sections) {
        ld::MergeSection *mg = &merge_section;
        uint64_t off = 0;
        for (int s = 0; s < 32; s++) {
            if (mg->shard_sizes[s])
                off = ld::value_align_up(off, mg->alignment);
            mg->shard_offsets[s] = off;
            off += mg->shard_sizes[s];
        }
        ctx->inputs.sections.v[mg->synthetic_section].size = off;
    }
    ld::parallel_for(ctx->inputs.merge_inputs.n, ld::merge_input_fix, ctx);
}

} // namespace ld
