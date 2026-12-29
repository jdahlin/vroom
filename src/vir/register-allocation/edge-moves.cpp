/*
 * edge-moves.cpp: the moves on an edge, which turn the state at the end of one block into that at the entry of the
 * next, put in an order in which none overwrites what another reads.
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

static inline uint32_t alloc_location_index(uint32_t l)
{
    if (l & VIR_LOCATION_SLOT) {
        return 256 + (l & ~VIR_LOCATION_SLOT);
    }
    return l;
}

static void alloc_move_add(vir::Allocator *a, uint32_t kind, uint32_t dst,
                           uint32_t src, uint32_t v)
{
    if (a->move_count == edits_most)
        common::job_fail("function too large");
    vir::EdgeMove *m = &ax.move[a->move_count++];
    vir::AllocStatistics *s = &a->out->statistics;

    m->dst = dst;
    m->src = src;
    m->value = v;
    m->kind = static_cast<uint8_t>(kind);
    m->pad[0] = m->pad[1] = m->pad[2] = 0;
    if (kind == vir::VirEditExchange)
        s->exchanges++;
    else if (kind == vir::VirEditRematerialize)
        s->edge_rematerializations++;
    else if (dst & VIR_LOCATION_SLOT)
        s->edge_stores++;
    else if (src & VIR_LOCATION_SLOT)
        s->edge_reloads++;
    else
        s->edge_moves++;
    if (!(dst & VIR_LOCATION_SLOT) && dst < 128 &&
        (a->registers->callee[VIR_REGISTER_CLASS(dst)] >>
             VIR_REGISTER_NUMBER(dst) &
         1)) {
        a->used_callee[VIR_REGISTER_CLASS(dst)] |= 1ull
                                                   << VIR_REGISTER_NUMBER(dst);
    }
}

/* move i of ax.pm is in a cycle of more than two registers and no slot: one trip through the
   scratch register is k + 1 moves, exchanges are 3 (k - 1).  (The pending moves are cycles alone:
   each destination is read by one of them.) */
static bool alloc_cycle_is_long(const vir::Allocator *a, uint32_t i)
{
    const vir::AllocParallelMove *pm = ax.pm;
    uint32_t length = 1;

    if (pm[i].dst & VIR_LOCATION_SLOT)
        return false;
    for (uint32_t at = pm[i].src; at != pm[i].dst; length++) {
        if (at & VIR_LOCATION_SLOT)
            return false;
        at = pm[ax.ldm[at]].src;
    }
    return length > 2;
}

/* whether the scratch register may hold a value over the n moves in ax.pm.  Not on arm64 when one of
   them is of a slot or makes a constant: that takes its second scratch register then, with which
   it addresses the slots of a large frame. */
static bool alloc_scratch_may_hold(const vir::Allocator *a, uint32_t n)
{
    bool holds = true;

    if (a->function->target == vir::Target::X8664linux)
        return true;
    for (const auto &move : common::vspan(ax.pm, n))
        holds &= move.kind == vir::VirEditMove &&
                 !((move.dst | move.src) & VIR_LOCATION_SLOT);
    return holds;
}

/* the pending moves that read location l (alloc_moves_sequence) */
static uint32_t alloc_readers_left(const vir::Allocator *a, uint32_t l)
{
    return ax.lcs[l] == ax.lgen ? ax.lcnt[l] : 0;
}

/* sequence the n parallel moves in ax.pm (unique destinations) into a->move; nmask: the
 * registers of the target's entry state (not free as temporaries) */
static void alloc_moves_sequence(vir::Allocator *a, uint32_t n,
                                 const uint64_t *nmask)
{
    vir::AllocParallelMove *pm = ax.pm;
    const bool scratch_holds = vir::alloc_scratch_may_hold(a, n);
    uint32_t g = ++ax.lgen, done = 0;

    if (!g) {
        memset(ax.lcs, 0, (256 + static_cast<size_t>(a->spill_count)) * 4);
        memset(ax.lds, 0, (256 + static_cast<size_t>(a->spill_count)) * 4);
        g = ax.lgen = 1;
    }
    for (uint32_t i = 0; i < n; i++) {
        uint32_t d = vir::alloc_location_index(pm[i].dst);

        ax.lds[d] = g;
        ax.ldm[d] = i;
        if (pm[i].kind != vir::VirEditRematerialize) {
            uint32_t s = vir::alloc_location_index(pm[i].src);

            if (ax.lcs[s] != g) {
                ax.lcs[s] = g;
                ax.lcnt[s] = 0;
            }
            ax.lcnt[s]++;
        }
    }
    /* a worklist of moves whose destination nobody still reads; a move done may free the
	 * move that writes its source */
    uint32_t *rq = ax.rq, nr = 0,
             h = 0; /* a queue: moves keep their order where they can */

    for (uint32_t i = 0; i < n; i++)
        if (!alloc_readers_left(a, vir::alloc_location_index(pm[i].dst)))
            rq[nr++] = i;
    while (done < n) {
        while (h < nr) {
            uint32_t i = rq[h++], d = 0, kind = pm[i].kind;

            if (kind == 0xff ||
                alloc_readers_left(a, d = vir::alloc_location_index(pm[i].dst)))
                continue;
            vir::alloc_move_add(a, kind, pm[i].dst, pm[i].src, pm[i].value);
            ax.lds[d] = 0;
            pm[i].kind = 0xff;
            done++;
            if (kind != vir::VirEditRematerialize) {
                uint32_t s = vir::alloc_location_index(pm[i].src);

                if (!--ax.lcnt[s] && ax.lds[s] == g)
                    rq[nr++] = ax.ldm[s];
            }
        }
        if (done == n)
            break;
        h = nr = 0;
        /* a cycle: every pending destination is read by another pending move */
        for (uint32_t i = 0; i < n; i++) {
            uint32_t d = 0, c = 0, held = 0, t = vir::VirRegisterNone;

            if (pm[i].kind == 0xff)
                continue;
            d = vir::alloc_location_index(pm[i].dst);
            held = pm[i].value;
            for (const auto &move : common::vspan(pm, n))
                if (move.kind != 0xff &&
                    move.kind != vir::VirEditRematerialize &&
                    vir::alloc_location_index(move.src) == d) {
                    held = move.value; /* what d holds */
                    break;
                }
            c = vir::alloc_value_class(a->function, held);
            {
                uint64_t m = a->registers->alloc[c] & ~nmask[c] &
                             ~vir::alloc_registers_barred(a, held, c);

                while (m) {
                    uint32_t r =
                        VIR_REGISTER_MAKE(c, vir::alloc_mask_lowest_bit(m));

                    m &= m - 1;
                    if (!alloc_readers_left(a, r) && ax.lds[r] != g) {
                        t = r;
                        break;
                    }
                }
            }
            if (t == vir::VirRegisterNone && !(pm[i].dst & VIR_LOCATION_SLOT) &&
                !(pm[i].src & VIR_LOCATION_SLOT) &&
                pm[i].kind == vir::VirEditMove &&
                !(scratch_holds && alloc_cycle_is_long(a, i)) &&
                /* (an exchange puts d's value where s is) */
                vir::alloc_register_may_hold(a, pm[i].src, held)) {
                uint32_t s = vir::alloc_location_index(pm[i].src);

                /* exchange: d gets s's value (this move is done), s gets d's: d's readers read s */
                vir::alloc_move_add(a, vir::VirEditExchange, pm[i].dst,
                                    pm[i].src, pm[i].value);
                ax.lcnt[s]--;
                for (uint32_t j = 0; j < n; j++)
                    if (pm[j].kind != 0xff &&
                        pm[j].kind != vir::VirEditRematerialize && j != i &&
                        vir::alloc_location_index(pm[j].src) == d) {
                        pm[j].src = pm[i].src;
                        if (pm[j].src ==
                            pm[j].dst) { /* the exchange already put it there */
                            pm[j].kind = 0xff;
                            ax.lds[s] = 0;
                            done++;
                        } else {
                            ax.lcnt[s]++;
                        }
                    }
                ax.lcnt[d] = 0;
                ax.lds[d] = 0;
                pm[i].kind = 0xff;
                done++;
                break;
            }
            if (t == vir::VirRegisterNone)
                t = VIR_REGISTER_SCRATCH(c);
            /* save d's content in t (the value its readers read); d's readers read t */
            vir::alloc_move_add(a, vir::VirEditMove, t, pm[i].dst, pm[i].value);
            for (uint32_t j = 0, lab = 0; j < n; j++)
                if (pm[j].kind != 0xff &&
                    pm[j].kind != vir::VirEditRematerialize &&
                    vir::alloc_location_index(pm[j].src) == d) {
                    if (!lab++)
                        ax.move[a->move_count - 1].value = pm[j].value;
                    pm[j].src = t;
                }
            if (ax.lcs[t] != g)
                ax.lcs[t] = g;
            ax.lcnt[t] = ax.lcnt[d];
            ax.lcnt[d] = 0;
            break;
        }
        for (uint32_t i = 0; i < n; i++) /* what the break freed */
            if (pm[i].kind != 0xff &&
                !alloc_readers_left(a, vir::alloc_location_index(pm[i].dst)))
                rq[nr++] = i;
    }
}

/* the edge from p (its successor number k) to b: moves that turn p's end state into b's entry state */
VPRIV void alloc_edge_conform(vir::Allocator *a, uint32_t p, uint32_t k,
                              uint32_t b)
{
    vir::Function *f = a->function;
    const vir::Block *t = &f->blocks[b];
    uint32_t g = vir::alloc_stamp_next(a), n = 0,
             term = vir::alloc_block_last(f, p), first = a->move_count;
    std::array<uint64_t, 2> nmask = {0, 0};
    const vir::Insn *ti = &f->insns[term];

    for (uint32_t j = 0; j < ax.end_n[p]; j++) {
        uint32_t v = ax.pv[ax.end_off[p] + j];

        ax.estamp[v] = g;
        ax.eloc[v] = ax.pr[ax.end_off[p] + j];
        ax.epst[v] = ax.ps[ax.end_off[p] + j];
    }
    for (uint32_t j = 0; j < ax.ent_n[b]; j++) {
        uint32_t r = ax.pr[ax.ent_off[b] + j];

        nmask[VIR_REGISTER_CLASS(r)] |= 1ull << VIR_REGISTER_NUMBER(r);
        ax.tmk[ax.pv[ax.ent_off[b] + j]] = g;
    }
    /* stores: b's entry has the value in its slot (out of a register, or stored on the
	 * earlier paths), p has it only in a register */
    for (uint32_t j = 0; j < ax.end_n[p]; j++) {
        uint32_t v = ax.pv[ax.end_off[p] + j];

        if (ax.ps[ax.end_off[p] + j] || vir::alloc_value_is_constant(f, v) ||
            ax.slot[v] == VIR_BLOCK_NONE ||
            ax.eloc[v] != ax.pr[ax.end_off[p] + j])
            continue;
        if (v >= t->first && v < t->first + t->parameter_count)
            continue;
        if (ax.tmk[v] == g) {
            uint32_t x = 0;

            for (x = 0; x < ax.ent_n[b] && ax.pv[ax.ent_off[b] + x] != v; x++)
                ;
            if (x == ax.ent_n[b] || !ax.ps[ax.ent_off[b] + x])
                continue; /* in a register at b, not taken as stored */
        } else if (!alloc_value_is_live_in(a, v, b)) {
            continue;
        }
        if (t->flags & vir::VirBlockFlagLpad) {
            ax.sdef[v] = 1; /* no place for a store on an unwind edge */
            continue;
        }
        ax.pm[n++] =
            VCC_LITERAL(vir::AllocParallelMove, VIR_LOCATION_SLOT | ax.slot[v],
                        ax.eloc[v], v, vir::VirEditMove);
    }
    for (uint32_t j = 0; j < ax.ent_n[b]; j++) {
        uint32_t v = ax.pv[ax.ent_off[b] + j], r = ax.pr[ax.ent_off[b] + j];
        vir::AllocParallelMove *m = &ax.pm[n];

        if (v >= t->first && v < t->first + t->parameter_count)
            continue; /* block parameters below */
        if (ax.estamp[v] == g) {
            if (ax.eloc[v] == r)
                continue;
            *m = VCC_LITERAL(vir::AllocParallelMove, r, ax.eloc[v], v,
                             vir::VirEditMove);
        } else if (vir::alloc_value_is_constant(f, v)) {
            *m = VCC_LITERAL(vir::AllocParallelMove, r, 0, v,
                             vir::VirEditRematerialize);
        } else if (ax.slot[v] != VIR_BLOCK_NONE) {
            *m = VCC_LITERAL(vir::AllocParallelMove, r,
                             VIR_LOCATION_SLOT | ax.slot[v], v,
                             vir::VirEditMove);
        } else {
            continue; /* not defined on this path (15.5, irreducible) */
        }
        n++;
    }
    if (ti->op == vir::Op::Br && ti->a == b)
        for (uint32_t j = 0; j < t->parameter_count; j++) {
            uint32_t q = t->first + j, x = f->extra[ti->c + j], dst = 0,
                     src = 0;
            uint8_t r = ax.opr[ax.boff[b] + j];
            vir::AllocParallelMove *m = &ax.pm[n];

            if (r != vir::VirRegisterNone)
                dst = r;
            else if (ax.slot[q] != VIR_BLOCK_NONE)
                dst = VIR_LOCATION_SLOT | ax.slot[q];
            else
                continue; /* unused parameter */
            if (vir::alloc_value_is_constant(f, x)) {
                *m = VCC_LITERAL(vir::AllocParallelMove, dst, 0, x,
                                 vir::VirEditRematerialize);
                n++;
                continue;
            }
            if (ax.estamp[x] == g && ax.epst[x] && (dst & VIR_LOCATION_SLOT) &&
                ax.slot[x] == (dst & ~VIR_LOCATION_SLOT))
                continue; /* stored there already (a web's slot) */
            if (ax.estamp[x] == g)
                src = ax.eloc[x];
            else if (ax.slot[x] != VIR_BLOCK_NONE)
                src = VIR_LOCATION_SLOT | ax.slot[x];
            else
                continue;
            if (src == dst)
                continue;
            *m = VCC_LITERAL(vir::AllocParallelMove, dst, src, x,
                             vir::VirEditMove);
            n++;
        }
    /* an unwind edge (into a landing pad, 8.8) has no place for moves:
	   alloc_landing_pad_enter leaves none */
    if (n && (t->flags & vir::VirBlockFlagLpad)) {
        vir::alloc_failure_set(a,
                               "a value live into the landing pad b%u needs "
                               "a move on its unwind edge",
                               b);
        return;
    }
    if (n) {
        vir::alloc_moves_sequence(a, n, nmask.data());
        ax.eidx[ax.soff[p] + k] = a->edge_count;
        ax.edge[a->edge_count++] =
            VCC_LITERAL(vir::AllocEdge, p, b, k, first, a->move_count - first);
        a->out->statistics.edges++;
    }
}

} // namespace vir
