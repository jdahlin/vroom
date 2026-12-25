#ifndef VCC_FRONTEND_C_DECLARATION_CACHE_H
#define VCC_FRONTEND_C_DECLARATION_CACHE_H
/*
 * declaration-cache.h: the declaration cache's interface: the parser's state after a TU's leading headers,
 * kept and restored (frontend/c/declaration-cache.cpp has the model).
 *
 * The front end calls declaration_cache_begin and declaration_cache_end once per TU (frontend/c/translation-unit.cpp) and
 * declaration_cache_boundary at each file-scope declaration boundary; a boundary where the preprocessor has
 * reported a new top-level region is the slow path (declaration_cache_boundary_slow), which may restore a
 * snapshot instead of parsing the region again.  The state is "stale" while a restore is pending,
 * and anything that needs the real state first calls declaration_cache_materialize (token.c, before a pragma
 * acts); declaration_cache_kill turns the cache off for the rest of the TU (after an error, or a pending weak
 * pragma), since later snapshots would be wrong.  Per-TU state is struct DeclarationCacheState (cc->dc); the
 * snapshots are shared by the TUs of the process.  declaration_cache_statistics_format (cc.h) prints the counters.
 */
#include "frontend/c/ccint.h"

namespace cc
{

struct SnapshotNode;

struct DeclarationCacheState {
    cc::SnapshotNode *node; /* the chain so far */
    cc::SnapshotNode
        *target;       /* stale: the node whose snapshot is the real state */
    uint64_t position; /* where the next region must start */
    uint32_t events;   /* events consumed */
    uint32_t location_base;    /* location base of the chain's first region */
    pp::Topev open_event;      /* a region started, not ended */
    bool is_open, dead, stale; /* stale: a restore is pending */
};

void declaration_cache_begin(cc::Context *c);
void declaration_cache_end(cc::Context *c);
void declaration_cache_boundary_slow(cc::Context *c);
void declaration_cache_materialize(cc::Context *c);
void declaration_cache_kill(cc::Context *c);
/* frontend/c/token.cpp: the next token, pragmas applied */
void token_fetch_out_of_line(cc::Context *c, pp::Ptok *t);

/* at a file-scope declaration boundary (tk[0] fetched, nothing parsed of it) */
static inline void declaration_cache_boundary(cc::Context *c)
{
    cc::DeclarationCacheState *d = c->dc;
    uint32_t n = 0;

    if (!d || d->dead) [[likely]]
        return;
    if (pp::top_events(c->p, &n) && n == d->events && !d->stale)
        return;
    cc::declaration_cache_boundary_slow(c);
}

static inline bool declaration_cache_is_stale(const cc::Context *c)
{
    return c->dc && c->dc->stale;
}

} // namespace cc
#endif
