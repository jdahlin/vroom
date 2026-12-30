/*
 * spill-slots.cpp: spill slots of values that are never live together become one.
 */
#include <algorithm>
#include <array>
#include <bit>
#include "common/keep-extremum.h"
#include "common/literal.h"
#include "common/scoped-cleanup.h"
#include "common/span.h"
#include "state.h"

namespace vir
{

/* Spill slots shared by interference: after allocation, the values that have
 * a slot get an exact SSA liveness (a value out of its register is in its slot
 * only while it is live), and two slots meet when a value of one is defined
 * where a value of the other is live.  A block's parameters are written by
 * the edge moves at the end of each predecessor, so they also meet everything
 * live out of it, the predecessor's terminator operands and each other.
 * Slots of one size that never meet become one, across loops and branches,
 * phi webs included.  Out of memory or with private spills nothing changes. */
struct AllocSlotShare {
    uint32_t *key =
        nullptr; /* per value: its index among the values with a slot */
    uint32_t *value = nullptr;  /* per index: the value */
    uint32_t *colour = nullptr; /* per slot: its new slot */
    uint32_t *postorder =
        nullptr; /* the blocks, each after its successors; and scratch */
    uint64_t *live_in = nullptr, *live_out = nullptr, *live = nullptr;
    /* the slots of the values in live, and per slot how many of them it has */
    uint64_t *live_slots = nullptr;
    uint32_t *live_count = nullptr;
    /* per slot: the slots it meets (bits; one of two may alone have the
       other's until alloc_slot_meets_complete) */
    uint64_t *meet = nullptr;
    uint64_t *taken = nullptr; /* the new slots a slot cannot share (bits) */
    uint32_t kw = 0, sw = 0;

    ~AllocSlotShare()
    {
        free(key);
        free(value);
        free(colour);
        free(postorder);
        free(live_in);
        free(live_out);
        free(live);
        free(live_slots);
        free(live_count);
        free(meet);
        free(taken);
    }
};

static void alloc_slot_meet(AllocSlotShare *x, uint32_t s, uint32_t t)
{
    x->meet[static_cast<size_t>(s) * x->sw + t / 64] |= 1ull << (t % 64);
}

/* slot s meets the slot of every value in x->live */
static void alloc_slot_meet_live(AllocSlotShare *x, uint32_t s)
{
    uint64_t *row = &x->meet[static_cast<size_t>(s) * x->sw];

    for (uint32_t q = 0; q < x->sw; q++)
        row[q] |= x->live_slots[q];
}

/* value index k goes into x->live, its slot into x->live_slots */
static void alloc_slot_live_add(const vir::Allocator *a, AllocSlotShare *x,
                                uint32_t k)
{
    uint32_t s = ax.slot[x->value[k]];

    if (x->live[k / 64] >> (k % 64) & 1)
        return;
    x->live[k / 64] |= 1ull << (k % 64);
    if (!x->live_count[s]++)
        x->live_slots[s / 64] |= 1ull << (s % 64);
}

static void alloc_slot_live_remove(const vir::Allocator *a, AllocSlotShare *x,
                                   uint32_t k)
{
    uint32_t s = ax.slot[x->value[k]];

    if (!(x->live[k / 64] >> (k % 64) & 1))
        return;
    x->live[k / 64] &= ~(1ull << (k % 64));
    if (!--x->live_count[s])
        x->live_slots[s / 64] &= ~(1ull << (s % 64));
}

/* x->live becomes the set `values` */
static void alloc_slot_live_set(const vir::Allocator *a, AllocSlotShare *x,
                                const uint64_t *values)
{
    for (uint32_t q = 0; q < x->kw; q++) {
        for (uint64_t m = x->live[q] & ~values[q]; m; m &= m - 1)
            vir::alloc_slot_live_remove(
                a, x, q * 64 + static_cast<uint32_t>(std::countr_zero(m)));
        for (uint64_t m = values[q] & ~x->live[q]; m; m &= m - 1)
            vir::alloc_slot_live_add(
                a, x, q * 64 + static_cast<uint32_t>(std::countr_zero(m)));
    }
}

/* bit c of row r becomes bit r of row c (Hacker's Delight, 7-3) */
static void bits_transpose(std::array<uint64_t, 64> &rows)
{
    uint64_t mask = 0xffffffffull;

    for (uint32_t width = 32; width; width >>= 1, mask ^= mask << width)
        for (uint32_t r = 0; r < 64; r = (r + width + 1) & ~width) {
            uint64_t t = (rows[r] >> width ^ rows[r + width]) & mask;
            rows[r] ^= t << width;
            rows[r + width] ^= t;
        }
}

/* a slot has every lower slot that has it: 64 by 64 slots at a time */
static void alloc_slot_meets_complete(AllocSlotShare *x, uint32_t ns)
{
    for (uint32_t i = 0; i < x->sw; i++)
        for (uint32_t j = i; j < x->sw; j++) {
            std::array<uint64_t, 64> rows{};
            uint64_t any = 0;

            for (uint32_t r = 0; r < 64 && i * 64 + r < ns; r++) {
                rows[r] =
                    x->meet[(static_cast<size_t>(i) * 64 + r) * x->sw + j];
                any |= rows[r];
            }
            if (!any)
                continue;
            vir::bits_transpose(rows);
            for (uint32_t r = 0; r < 64 && j * 64 + r < ns; r++)
                x->meet[(static_cast<size_t>(j) * 64 + r) * x->sw + i] |=
                    rows[r];
        }
}

/* the first of `colours` new slots of slot s's size none of whose slots it
   meets, `colours` if none; the first `own` slots have each its own number */
static uint32_t alloc_slot_colour(const vir::Allocator *a, AllocSlotShare *x,
                                  uint32_t s, uint32_t colours, uint32_t own)
{
    const uint64_t *row = &x->meet[static_cast<size_t>(s) * x->sw];

    memset(x->taken, 0, x->sw * 8);
    for (uint32_t q = 0; q <= s / 64; q++) {
        uint64_t m = row[q];
        if (q == s / 64)
            m &= (1ull << (s % 64)) - 1;
        if (q * 64 + 64 <= own) {
            x->taken[q] |= m;
            continue;
        }
        for (; m; m &= m - 1) {
            uint32_t c =
                x->colour[q * 64 + static_cast<uint32_t>(std::countr_zero(m))];
            x->taken[c / 64] |= 1ull << (c % 64);
        }
    }
    for (uint32_t q = 0; q * 64 < colours; q++)
        for (uint64_t m = ~x->taken[q]; m; m &= m - 1) {
            uint32_t c = q * 64 + static_cast<uint32_t>(std::countr_zero(m));
            if (c >= colours)
                return colours;
            /* (key: each new slot's first slot) */
            if (ax.ssz[x->key[c]] == ax.ssz[s])
                return c;
        }
    return colours;
}

enum class SlotUse : uint8_t {
    Live,      /* set in x->live alone */
    LiveSlots, /* and its slot in x->live_slots */
    Meet       /* its slot meets s */
};

/* the values that block b defines leave x->live: b's instructions are numbered in a row, and so
   are the values with a slot among them */
static void alloc_slot_live_drop_defined(const vir::Function *f,
                                         AllocSlotShare *x, uint32_t nk,
                                         uint32_t b)
{
    const vir::Block &block = f->blocks[b];
    const uint32_t *k = std::lower_bound(x->value, x->value + nk, block.first);

    for (; k < x->value + nk && *k < block.first + block.insn_count; k++) {
        const uint32_t key = x->key[*k];
        x->live[key / 64] &= ~(1ull << (key % 64));
    }
}

/* the values with a slot that instruction i uses */
static void alloc_slot_uses(vir::Allocator *a, AllocSlotShare *x, uint32_t i,
                            SlotUse what, uint32_t s)
{
    vir::Function *f = a->function;
    vir::Insn copy = f->insns[i];
    uint32_t *p = nullptr;

    vir::OperandIterator it = vir::operand_iterator(f, &copy, false);
    while ((p = vir::operand_iterator_next(&it))) {
        if (*p >= f->insn_count || x->key[*p] == vir::BLOCK_NONE)
            continue;
        if (what == SlotUse::Live)
            x->live[x->key[*p] / 64] |= 1ull << (x->key[*p] % 64);
        else if (what == SlotUse::LiveSlots)
            vir::alloc_slot_live_add(a, x, x->key[*p]);
        else
            vir::alloc_slot_meet(x, s, ax.slot[*p]);
    }
}

void alloc_spill_slots_share(vir::Allocator *a)
{
    vir::Function *f = a->function;
    uint32_t ns = a->spill_count, nb = f->block_count, ni = f->insn_count,
             nk = 0, colours = 0;
    AllocSlotShare x;
    bool changed = false;

    if (ns < 2 || (a->options && a->options->private_spills))
        return;
    x.key = static_cast<uint32_t *>(malloc(static_cast<size_t>(ni) * 4));
    x.value = static_cast<uint32_t *>(malloc(static_cast<size_t>(ni) * 4));
    x.colour = static_cast<uint32_t *>(malloc(static_cast<size_t>(ns) * 4));
    x.postorder =
        static_cast<uint32_t *>(malloc(static_cast<size_t>(nb) * 3 * 4));
    if (!x.key || !x.value || !x.colour || !x.postorder)
        return;
    for (uint32_t v = 0; v < ni; v++) {
        x.key[v] = vir::BLOCK_NONE;
        if (v >= f->constant_count && ax.slot[v] < ns) {
            x.value[nk] = v;
            x.key[v] = nk++;
        }
    }
    if (!nk)
        return;
    x.kw = (nk + 63) / 64;
    x.sw = (ns + 63) / 64;
    /* the liveness and meet sets: at most 128 MB */
    if ((static_cast<uint64_t>(nb) * x.kw + static_cast<uint64_t>(ns) * x.sw) *
            2 >
        (16u << 20))
        return;
    x.live_in =
        static_cast<uint64_t *>(calloc(static_cast<size_t>(nb) * x.kw, 8));
    x.live_out =
        static_cast<uint64_t *>(calloc(static_cast<size_t>(nb) * x.kw, 8));
    x.live = static_cast<uint64_t *>(calloc(x.kw, 8));
    x.meet = static_cast<uint64_t *>(calloc(static_cast<size_t>(ns) * x.sw, 8));
    x.live_slots = static_cast<uint64_t *>(calloc(x.sw, 8));
    x.live_count = static_cast<uint32_t *>(calloc(ns, 4));
    x.taken = static_cast<uint64_t *>(calloc(x.sw, 8));
    if (!x.live_in || !x.live_out || !x.live || !x.meet || !x.live_slots ||
        !x.live_count || !x.taken)
        return;

    /* liveness: live_in = uses before a definition | (live_out - definitions).  The uses are read
       once: a block that defines a value uses it only behind that */
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];

        memset(x.live, 0, x.kw * 8);
        for (uint32_t i = k->first + k->parameter_count;
             i < k->first + k->insn_count; i++)
            vir::alloc_slot_uses(a, &x, i, SlotUse::Live, 0);
        vir::alloc_slot_live_drop_defined(f, &x, nk, b);
        memcpy(&x.live_in[static_cast<size_t>(b) * x.kw], x.live, x.kw * 8);
    }
    vir::blocks_postorder(f, ax.soff, ax.succ, x.postorder, x.postorder + nb,
                          x.postorder + 2 * static_cast<size_t>(nb));
    do {
        changed = false;
        for (const uint32_t b : common::vspan(x.postorder, nb)) {
            uint64_t *out = &x.live_out[static_cast<size_t>(b) * x.kw];

            for (uint32_t e = ax.soff[b]; e < ax.soff[b + 1]; e++)
                for (uint32_t q = 0; q < x.kw; q++)
                    out[q] |=
                        x.live_in[static_cast<size_t>(ax.succ[e]) * x.kw + q];
            memcpy(x.live, out, x.kw * 8);
            vir::alloc_slot_live_drop_defined(f, &x, nk, b);
            for (uint32_t q = 0; q < x.kw; q++) {
                uint64_t *in = &x.live_in[static_cast<size_t>(b) * x.kw + q];

                changed = changed || (*in | x.live[q]) != *in;
                *in |= x.live[q];
            }
        }
    } while (changed);

    /* where slots meet */
    memset(x.live, 0, x.kw * 8);
    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t term = 0;

        vir::alloc_slot_live_set(a, &x,
                                 &x.live_out[static_cast<size_t>(b) * x.kw]);
        if (k->insn_count)
            term = k->first + k->insn_count - 1;
        /* the edge moves into each successor's parameters */
        for (uint32_t e = ax.soff[b]; e < ax.soff[b + 1]; e++) {
            const vir::Block *t = &f->blocks[ax.succ[e]];

            for (uint32_t p = t->first; p < t->first + t->parameter_count;
                 p++) {
                if (x.key[p] == vir::BLOCK_NONE)
                    continue;
                vir::alloc_slot_meet_live(&x, ax.slot[p]);
                if (k->insn_count)
                    vir::alloc_slot_uses(a, &x, term, SlotUse::Meet,
                                         ax.slot[p]);
                for (uint32_t r = t->first; r < t->first + t->parameter_count;
                     r++)
                    if (x.key[r] != vir::BLOCK_NONE)
                        vir::alloc_slot_meet(&x, ax.slot[p], ax.slot[r]);
            }
        }
        uint32_t ei = ax.boff[nb + 2 + b];
        for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
            if (x.key[i] != vir::BLOCK_NONE) {
                vir::alloc_slot_live_remove(a, &x, x.key[i]);
                vir::alloc_slot_meet_live(&x, ax.slot[i]);
            }
            if (i >= k->first + k->parameter_count)
                vir::alloc_slot_uses(a, &x, i, SlotUse::LiveSlots, 0);
            /* a store in front of i writes the slot even where its value
             * is dead (the allocator's ranges can be longer than SSA's) */
            for (; ei > ax.boff[nb + 1 + b] && ax.edit[ei - 1].pos >= i; ei--) {
                const vir::Edit *d = &ax.edit[ei - 1];

                if (d->kind != vir::VirEditStore || d->pos != i ||
                    d->value >= ni || x.key[d->value] == vir::BLOCK_NONE)
                    continue;
                vir::alloc_slot_meet_live(&x, ax.slot[d->value]);
                for (uint32_t r = k->first; r < k->first + k->parameter_count;
                     r++)
                    if (x.key[r] != vir::BLOCK_NONE)
                        vir::alloc_slot_meet(&x, ax.slot[d->value], ax.slot[r]);
            }
        }
    }
    /* an edge move into a slot meets everything live out of the edge's
     * source and every other location of the edge's parallel move */
    for (uint32_t g = 0; g < a->edge_count; g++) {
        const vir::AllocEdge *ed = &ax.edge[g];

        if (ed->from >= nb)
            continue;
        vir::alloc_slot_live_set(
            a, &x, &x.live_out[static_cast<size_t>(ed->from) * x.kw]);
        for (uint32_t m = ed->first; m < ed->first + ed->count; m++) {
            uint32_t d = ax.move[m].dst;

            if (!(d & vir::LOCATION_SLOT))
                continue;
            d &= ~vir::LOCATION_SLOT;
            vir::alloc_slot_meet_live(&x, d);
            /* and the arguments the edge passes, read where they are (an
             * argument already in its parameter's slot is moved by no
             * edge move), and the successor's parameters */
            const vir::Block *from = &f->blocks[ed->from];
            if (from->insn_count)
                vir::alloc_slot_uses(a, &x, from->first + from->insn_count - 1,
                                     SlotUse::Meet, d);
            if (ed->to < nb) {
                const vir::Block *t = &f->blocks[ed->to];
                for (uint32_t r = t->first; r < t->first + t->parameter_count;
                     r++)
                    if (x.key[r] != vir::BLOCK_NONE)
                        vir::alloc_slot_meet(&x, d, ax.slot[r]);
            }
            for (uint32_t o = ed->first; o < ed->first + ed->count; o++) {
                if (o == m)
                    continue;
                if (ax.move[o].dst & vir::LOCATION_SLOT)
                    vir::alloc_slot_meet(&x, d,
                                         ax.move[o].dst & ~vir::LOCATION_SLOT);
                if (ax.move[o].src & vir::LOCATION_SLOT)
                    vir::alloc_slot_meet(&x, d,
                                         ax.move[o].src & ~vir::LOCATION_SLOT);
            }
        }
    }

    vir::alloc_slot_meets_complete(&x, ns);

    /* greedy, in slot order */
    uint32_t own = 0;
    for (uint32_t s = 0; s < ns; s++) {
        uint32_t c = vir::alloc_slot_colour(a, &x, s, colours, own);
        if (c == colours)
            x.key[colours++] = s; /* (key is free now) */
        x.colour[s] = c;
        if (own == s && c == s)
            own++;
    }
    if (colours == ns)
        return;
    for (uint32_t s = 0; s < ns; s++)
        ax.ssz[x.colour[s]] = ax.ssz[s]; /* colour[s] <= s: in place */
    for (uint32_t v = 0; v < ni; v++)
        if (ax.slot[v] < ns)
            ax.slot[v] = x.colour[ax.slot[v]];
    for (uint32_t i = 0; i < a->move_count; i++) {
        vir::EdgeMove *mv = &ax.move[i];

        if (mv->dst & vir::LOCATION_SLOT)
            mv->dst = vir::LOCATION_SLOT |
                      x.colour[(mv->dst & ~vir::LOCATION_SLOT) % ns];
        if (mv->src & vir::LOCATION_SLOT)
            mv->src = vir::LOCATION_SLOT |
                      x.colour[(mv->src & ~vir::LOCATION_SLOT) % ns];
    }
    a->spill_count = colours;
}

} // namespace vir
