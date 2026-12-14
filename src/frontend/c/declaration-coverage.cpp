/* vcc front end: VCC_DRCOV, coverage of a per-region declaration replay */
#include <atomic>

#include "cc-internal.h"
#include "common/span.h"

namespace cc
{

/* ---------------- VCC_DRCOV: coverage of a per-region declaration replay ---------------- */

static int replay_coverage_on;

CC_PRIVATE void replay_coverage_init()
{
    cc::replay_coverage_on = getenv("VCC_DRCOV") != nullptr;
}

CC_PRIVATE bool replay_coverage_is_active()
{
    return cc::replay_coverage_on;
}

static std::atomic<uint64_t> replay_coverage_tokens, replay_coverage_hits,
    replay_coverage_hit_tokens, replay_coverage_ok, replay_coverage_ok_tokens,
    replay_coverage_ok_top_level, replay_coverage_end_bad,
    replay_coverage_start_bad, replay_coverage_declarations;

CC_PRIVATE void replay_coverage_boundary(cc::Context *c)
{
    if (c->ndrb == c->cdrb) {
        if (c->cdrb) {
            c->cdrb = c->cdrb * 2;
        } else {
            c->cdrb = 4096;
        }
        c->drb = static_cast<uint64_t *>(
            realloc(c->drb, c->cdrb * sizeof(uint64_t)));
    }
    if (c->ntk == 1)
        c->drb[c->ndrb++] = pp::token_count(c->p) - 1;
}

static bool replay_coverage_has_boundary(const cc::Context *c, uint64_t x)
{
    uint32_t lo = 0, hi = c->ndrb; /* (ascending) */

    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (c->drb[m] < x)
            lo = m + 1;
        else
            hi = m;
    }
    return lo < c->ndrb && c->drb[lo] == x;
}

CC_PRIVATE void replay_coverage_finish(cc::Context *c)
{
    uint32_t n = 0;
    const pp::Hitreg *h = pp::hit_regions(c->p, &n);
    uint64_t ok = 0, oktok = 0, oktop = 0, htok = 0, eb = 0, sb = 0;

    for (const auto &hitreg : common::vspan(h, n)) {
        uint64_t len = hitreg.e - hitreg.b;
        bool s = cc::replay_coverage_has_boundary(c, hitreg.b),
             e = cc::replay_coverage_has_boundary(c, hitreg.e);

        htok += len;
        if (s && e)
            ok++, oktok += len, oktop += hitreg.nfile == 1 ? len : 0;
        else if (s)
            eb += len;
        else
            sb += len;
    }
    std::atomic_fetch_add(&cc::replay_coverage_tokens, pp::token_count(c->p));
    std::atomic_fetch_add(&cc::replay_coverage_hits, n);
    std::atomic_fetch_add(&cc::replay_coverage_hit_tokens, htok);
    std::atomic_fetch_add(&cc::replay_coverage_ok, ok);
    std::atomic_fetch_add(&cc::replay_coverage_ok_tokens, oktok);
    std::atomic_fetch_add(&cc::replay_coverage_ok_top_level, oktop);
    std::atomic_fetch_add(&cc::replay_coverage_end_bad, eb);
    std::atomic_fetch_add(&cc::replay_coverage_start_bad, sb);
    std::atomic_fetch_add(&cc::replay_coverage_declarations,
                          pp::skipped_token_count(c->p));
    free(c->drb);
    c->drb = nullptr;
}

void replay_coverage_statistics(char *buf, size_t n)
{
    if (!cc::replay_coverage_on) {
        *buf = 0;
        return;
    }
    snprintf(
        buf, n,
        "drcov: %.1f M tokens delivered (+%.1f M dc-skipped); %llu hits %.1f M "
        "tokens; "
        "at boundaries %llu hits %.1f M tokens (%.1f M top-level); end not at "
        "one %.1f M, start not at one %.1f M",
        cc::replay_coverage_tokens / 1e6,
        cc::replay_coverage_declarations / 1e6,
        static_cast<unsigned long long>(cc::replay_coverage_hits),
        cc::replay_coverage_hit_tokens / 1e6,
        static_cast<unsigned long long>(cc::replay_coverage_ok),
        cc::replay_coverage_ok_tokens / 1e6,
        cc::replay_coverage_ok_top_level / 1e6,
        cc::replay_coverage_end_bad / 1e6, cc::replay_coverage_start_bad / 1e6);
}

} // namespace cc
