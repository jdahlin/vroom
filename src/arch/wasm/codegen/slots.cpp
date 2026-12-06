/* Exact frame-cell optimization over typed emission events. Instruction text
 * remains opaque: only operations recorded at typed load/store sites change.
 * The serializer preserves every address and RHS evaluation and consumes the
 * same typed operand-stack inputs as the original operation.
 */
#include "common/literal.h"
#include "wimpl.h"
#include "common/fail.h"

constexpr auto WMAXMEM = 65536u;

static void *wm_grow(void *p, uint32_t *cap, uint32_t n, size_t size)
{
    if (n <= *cap)
        return p;
    *cap = n * 2;
    p = realloc(p, (size_t)*cap * size);
    if (!p)
        common::out_of_memory();
    return p;
}

VPRIV void wmem_begin(ecx *e)
{
    Wst *W = e->w;

    W->memopt = e->c->o->opt && !e->E->noopt;
    W->memfailed = W->memchanged = false;
    W->memopaque = W->nmem = 0;
    W->nalloc = 1;
    wflow_begin(e);
}

VPRIV void wmem_alloc(ecx *e, uint64_t off, uint64_t size)
{
    Wst *W = e->w;

    if (!W->memopt || W->memfailed)
        return;
    if (W->nalloc == WMAXMEM || off > INT64_MAX || size > UINT32_MAX ||
        size > INT64_MAX - off) {
        W->memfailed = true;
        return;
    }
    W->alloc = (Walloc *)wm_grow(W->alloc, &W->capalloc, W->nalloc + 1,
                                 sizeof(*W->alloc));
    W->alloc[W->nalloc++] = VCC_LITERAL(Walloc, off, size, false);
}

VPRIV uint32_t wmem_id(ecx *e, uint64_t off)
{
    Wst *W = e->w;
    uint32_t lo = 1, hi = W->nalloc;

    if (!W->memopt || W->memfailed)
        return 0;
    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        if (W->alloc[mid].off <= off)
            lo = mid + 1;
        else
            hi = mid;
    }
    return lo > 1 && off - W->alloc[lo - 1].off < W->alloc[lo - 1].size ? lo - 1
                                                                        : 0;
}

/* Only for compiler-known direct frame addresses, never pointer provenance. */
VPRIV void wmem_lval(ecx *e, Wlv *l, uint64_t off)
{
    l->cellid = wmem_id(e, off);
    l->celloff = off;
}

VPRIV void wmem_escape(ecx *e, uint32_t id)
{
    Wst *W = e->w;

    if (id && id < W->nalloc && W->memopt && !W->memfailed)
        W->alloc[id].escaped = true;
    wmem_fence(e);
}

static Wmem *wm_event(ecx *e, uint8_t kind)
{
    Wst *W = e->w;

    if (!W->memopt || W->memfailed)
        return NULL;
    if (W->nmem == WMAXMEM) {
        W->memfailed = true;
        return NULL;
    }
    W->mem = (Wmem *)wm_grow(W->mem, &W->capmem, W->nmem + 1, sizeof(*W->mem));
    Wmem *m = &W->mem[W->nmem++];
    *m = VCC_LITERAL(Wmem, .source = UINT32_MAX, .cache = UINT32_MAX,
                     .kind = kind);
    return m;
}

VPRIV void wmem_fence(ecx *e)
{
    Wst *W = e->w;

    if (!W->nmem)
        return;
    if (W->mem[W->nmem - 1].kind == WmFence &&
        W->mem[W->nmem - 1].epoch == W->nflow) {
        /* Upgrade only within one topology interval. Moving an effect
		 * barrier back across an empty else/join would miss another path. */
        W->mem[W->nmem - 1].control = false;
        return;
    }
    Wmem *m = wm_event(e, WmFence);
    if (m)
        m->epoch = W->nflow;
}

VPRIV void wmem_control_fence(ecx *e)
{
    Wst *W = e->w;
    Wmem *m;

    if (!W->nmem || W->mem[W->nmem - 1].kind == WmFence)
        return;
    m = wm_event(e, WmFence);
    if (m) {
        m->control = true;
        m->epoch = W->nflow;
    }
}

VPRIV void wmem_poison(ecx *e, const Wlv *l, uint64_t size)
{
    Wmem *m;

    wmem_fence(e);
    if (!l->cellid || !size || size > UINT32_MAX)
        return;
    m = wm_event(e, WmPoison);
    if (m) {
        m->off = l->celloff;
        m->size = (uint32_t)size;
    }
}

VPRIV void wmem_access(ecx *e, const Wlv *l, ast_qualified_type t, bool store,
                       size_t begin)
{
    Wst *W = e->w;
    uint64_t sz;
    int type;
    uint32_t id = l->cellid;
    Wmem *m;

    if (!W->memopt || W->memfailed || W->nalloc == 1)
        return;
    sz = tsize(e->c, t);
    type = wty(e->c, t);
    if (l->vol || (AST_QUALIFIED_TYPE_QUALIFIERS(t) & AST_QUALIFIER_VOLATILE) ||
        (T(e->c, t)->flags & AST_TYPE_FLAG_ATOMIC)) {
        wmem_poison(e, l, sz);
        return;
    }
    if (!id || W->memopaque || (sz != 4 && sz != 8) ||
        (type != WtI32 && type != WtI64 && type != WtF32 && type != WtF64)) {
        if (id)
            wmem_poison(e, l, sz);
        else
            wmem_fence(e);
        return;
    }
    /* A member access outside its allocation must not acquire a neighboring ID. */
    const Walloc *a = &W->alloc[id];
    if (l->celloff < a->off || l->celloff - a->off > a->size ||
        sz > a->size - (l->celloff - a->off)) {
        W->memfailed = true;
        return;
    }
    m = wm_event(e, store ? WmStore : WmLoad);
    if (m) {
        m->begin = begin;
        m->end = W->b.n;
        m->id = id;
        m->off = l->celloff;
        m->size = (uint32_t)sz;
        m->type = (uint8_t)type;
        W->flowstores += store;
    }
}

VPRIV void wmem_optimize(ecx *e)
{
    Wst *W = e->w;
    em_slot_cells *s = &W->cells;
    uint32_t gen = 1, caches = 0;

    if (!W->memopt || W->memfailed || W->dyn || W->nsj || !W->nmem ||
        !em_slot_begin(s, W->nalloc))
        return;
    for (uint32_t id = 1; id < W->nalloc; id++)
        if (W->alloc[id].escaped)
            em_slot_escape(s, id);
    for (uint32_t i = 0; i < W->nmem; i++) {
        Wmem *m = &W->mem[i];
        if (m->kind != WmFence)
            em_slot_collect(s, m->id, (int64_t)m->off, m->size);
    }
    if (!em_slot_finish(s) || !em_slot_values_begin(&W->values, s->count))
        return;
    for (uint32_t i = 0; i < W->nmem; i++) {
        Wmem *m = &W->mem[i];
        if (m->kind == WmFence || m->kind == WmPoison) {
            gen++;
            continue;
        }
        uint32_t cell = em_slot_find(s, m->id, (int64_t)m->off, m->size);
        if (!cell || s->flags[cell]) {
            gen++;
            continue;
        }
        bool load = m->kind == WmLoad;
        em_slot_value *a = em_slot_value_get(&W->values, cell, gen, load);
        if (load && em_slot_value_available(a, 0, 0, false) &&
            W->mem[a->value].type == m->type) {
            m->source = a->value;
            if (!W->mem[a->value].capture)
                caches++;
            W->mem[a->value].capture = true;
            W->memchanged = true;
            continue;
        }
        uint32_t prev = em_slot_value_record(a, load, false, i, 0, 0, i);
        if (prev != EM_SLOT_NO_STORE) {
            W->mem[prev].dead = true;
            W->memchanged = true;
        }
    }
    if (caches > WMAXLOC - W->nloc) {
        W->memchanged = false;
        return;
    }
    for (uint32_t i = 0; i < W->nmem; i++)
        if (W->mem[i].capture)
            W->mem[i].cache = wnewloc(e, W->mem[i].type);
    wflow_optimize(e);
}

VPRIV void wmem_render(ecx *e, tbuf *out)
{
    Wst *W = e->w;
    size_t pos = 0;

    if (!W->memchanged) {
        vtext_append(out, W->b.p, W->b.n);
        return;
    }
    for (uint32_t i = 0; i < W->nmem; i++) {
        const Wmem *m = &W->mem[i];
        if (!m->dead && !m->capture && m->source == UINT32_MAX)
            continue;
        vtext_append(out, W->b.p + pos, m->begin - pos);
        if (m->source != UINT32_MAX) {
            vtext_string_append(out, "\tdrop\n\tlocal.get\t");
            vtext_unsigned_append(out, W->mem[m->source].cache);
            vtext_char_append(out, '\n');
        } else if (m->dead) {
            if (m->capture) {
                vtext_string_append(out, "\tlocal.set\t");
                vtext_unsigned_append(out, m->cache);
                vtext_string_append(out, "\n\tdrop\n");
            } else
                vtext_string_append(out, "\tdrop\n\tdrop\n");
        } else {
            if (m->capture && m->kind == WmStore) {
                vtext_string_append(out, "\tlocal.tee\t");
                vtext_unsigned_append(out, m->cache);
                vtext_char_append(out, '\n');
            }
            vtext_append(out, W->b.p + m->begin, m->end - m->begin);
            if (m->capture && m->kind == WmLoad) {
                vtext_string_append(out, "\tlocal.tee\t");
                vtext_unsigned_append(out, m->cache);
                vtext_char_append(out, '\n');
            }
        }
        pos = m->end;
    }
    vtext_append(out, W->b.p + pos, W->b.n - pos);
}
