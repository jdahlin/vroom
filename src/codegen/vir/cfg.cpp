/* The pre-IR's control flow graph: successors, block order, predecessors, dominators, edge splitting. */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "common/span.h"

/* ---------------- sealing and emission ---------------- */

/* the successors of pre-block b, in operand order, through its terminator (n words at *out) */
VPRIV uint32_t virbuild_block_successor_count(virbuild_context *V, uint32_t b)
{
    uint32_t t = V->blocks[b].terminator;

    if (!t)
        return 0;
    switch (V->insns[t].insn.op) {
    case vir::VIR_OP_BR:
        return 1;
    case vir::VIR_OP_BRIF:
        return 2;
    case vir::VIR_OP_IBR:
        return V->extra[V->insns[t].insn.c];
    case vir::VIR_OP_SWITCH:
        return 1 + V->extra[V->insns[t].insn.c];
    case vir::VIR_OP_INVOKE:
        return 2;
    case vir::VIR_OP_ASMGOTO: { /* (preir.h: after the values) */
        uint32_t c = V->insns[t].insn.c;

        return V->extra[c + 1 + V->extra[c]];
    }
    default:
        return 0;
    }
}

VPRIV uint32_t *virbuild_block_successor_pointer(virbuild_context *V,
                                                 uint32_t b, uint32_t k)
{
    vir::Insn *in = &V->insns[V->blocks[b].terminator].insn;

    switch (in->op) {
    case vir::VIR_OP_IBR:
        return &V->extra[in->c + 1 + k];
    case vir::VIR_OP_ASMGOTO:
        return &V->extra[in->c + 2 + V->extra[in->c] + k];
    case vir::VIR_OP_BR:
        return &in->a;
    case vir::VIR_OP_BRIF: {
        if (k) {
            return &in->c;
        } else {
            return &in->b;
        }
    }
    case vir::
        VIR_OP_INVOKE: /* the normal block, the unwind block: after the values */
        return &V->extra[in->c + 1 + V->extra[in->c] + k];
    default: {
        uint32_t st = vir::switch_stride(V->insns[in->a].insn.type);

        if (k) {
            return &V->extra[in->c + 1 + (k - 1) * st + st - 1];
        } else {
            return &in->b;
        }
    }
    }
}

/* a block with nothing in it that only jumps on: its predecessors jump on directly */
VPRIV void virbuild_empty_blocks_thread(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;

    for (uint32_t b = 0; b < V->block_count; b++) {
        uint32_t n = virbuild_block_successor_count(V, b);

        if (b == V->indirect_dispatch)
            continue;
        /* (an invoke's normal block has it as its only predecessor; its unwind block is a pad) */
        if (V->blocks[b].terminator &&
            (V->insns[V->blocks[b].terminator].insn.op == vir::VIR_OP_INVOKE ||
             V->insns[V->blocks[b].terminator].insn.op == vir::VIR_OP_ASMGOTO))
            continue;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t *t = virbuild_block_successor_pointer(V, b, k);

            for (int hop = 0; hop < 64; hop++) {
                virbuild_preir_block *q = &V->blocks[*t];

                if (*t == 0 || q->first_insn || q->first_parameter ||
                    q->has_definition || !q->terminator ||
                    V->insns[q->terminator].insn.op != vir::VIR_OP_BR ||
                    V->insns[q->terminator].insn.a == *t)
                    break;
                *t = V->insns[q->terminator].insn.a;
            }
        }
    }
}

/* reachable blocks in reverse postorder (V->order) */
VPRIV void virbuild_block_order_compute(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    uint32_t n = 0, sp = 0;
    uint32_t *stk, *it;

    VIRBUILD_ARRAY_GROW(V->block_map, 0, V->block_map_capacity,
                        2 * V->block_count + 2);
    stk = V->block_map, it = V->block_map + V->block_count + 1;
    VIRBUILD_ARRAY_GROW(V->block_order, 0, V->block_order_capacity,
                        V->block_count + 1);
    for (auto &block : V->blocks_range())
        block.is_reachable = 0;
    V->blocks[0].is_reachable = 1;
    stk[sp] = 0, it[sp++] = 0;
    while (sp) {
        uint32_t b = stk[sp - 1], k = it[sp - 1];

        uint32_t count = virbuild_block_successor_count(V, b);
        if (k < count) {
            /* an invoke's unwind block first: the normal block, visited
               last, comes right after the invoke in reverse postorder, so
               the `proj`s of its result follow it (SPEC-vir.md 8.8; the
               allocator's 15.1 precondition) and the call falls through */
            uint32_t j = k;
            if (V->insns[V->blocks[b].terminator].insn.op == vir::VIR_OP_INVOKE)
                j = count - 1 - k;
            uint32_t t = *virbuild_block_successor_pointer(V, b, j);

            it[sp - 1]++;
            if (!V->blocks[t].is_reachable) {
                V->blocks[t].is_reachable = 1;
                stk[sp] = t, it[sp++] = 0;
            }
            continue;
        }
        V->block_order[n++] = b; /* postorder */
        sp--;
    }
    for (uint32_t i = 0; i < n / 2; i++) {
        uint32_t t = V->block_order[i];

        V->block_order[i] = V->block_order[n - 1 - i],
        V->block_order[n - 1 - i] = t;
    }
    V->block_order_count = n;
}

/* the distinct reachable predecessors of every block */
VPRIV void virbuild_block_predecessors_compute(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;

    for (auto &block : V->blocks_range())
        block.predecessor_count = 0;
    V->predecessor_count = 0;
    /* count (with repeats), then fill and drop repeats */
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i],
                 n = virbuild_block_successor_count(V, b);

        for (uint32_t k = 0; k < n; k++)
            V->blocks[*virbuild_block_successor_pointer(V, b, k)]
                .predecessor_count++;
    }
    for (auto &block : V->blocks_range()) {
        block.predecessor_first = V->predecessor_count;
        V->predecessor_count += block.predecessor_count;
        block.predecessor_count = 0;
    }
    VIRBUILD_ARRAY_GROW(V->predecessors, 0, V->predecessor_capacity,
                        V->predecessor_count + 1);
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i],
                 n = virbuild_block_successor_count(V, b);

        for (uint32_t k = 0; k < n; k++) {
            virbuild_preir_block *t =
                &V->blocks[*virbuild_block_successor_pointer(V, b, k)];
            bool dup = false;

            for (uint32_t j = 0; j < t->predecessor_count; j++)
                dup |= V->predecessors[t->predecessor_first + j] == b;
            if (!dup)
                V->predecessors[t->predecessor_first + t->predecessor_count++] =
                    b;
        }
    }
}

/* immediate dominators (Cooper, Harvey, Kennedy) and the tree's children, in reverse postorder */
VPRIV void virbuild_block_dominators_compute(codegen_context *e,
                                             virbuild_simplify_state *S)
{
    virbuild_context *V = e->vir_builder;
    uint32_t n = V->block_order_count, *ri = S->reverse_postorder_index;
    bool changed = true;

    for (uint32_t b = 0; b < V->block_count; b++)
        ri[b] = VIRBUILD_BLOCK_NONE,
        S->immediate_dominators[b] = VIRBUILD_BLOCK_NONE,
        S->dominator_first_child[b] = VIRBUILD_BLOCK_NONE,
        S->dominator_next_sibling[b] = VIRBUILD_BLOCK_NONE;
    for (uint32_t i = 0; i < n; i++)
        ri[V->block_order[i]] = i;
    S->immediate_dominators[V->block_order[0]] = V->block_order[0];
    while (changed) {
        changed = false;
        for (uint32_t i = 1; i < n; i++) {
            uint32_t b = V->block_order[i], d = VIRBUILD_BLOCK_NONE;

            for (uint32_t j = 0; j < V->blocks[b].predecessor_count; j++) {
                uint32_t p =
                    V->predecessors[V->blocks[b].predecessor_first + j];

                if (ri[p] == VIRBUILD_BLOCK_NONE ||
                    S->immediate_dominators[p] == VIRBUILD_BLOCK_NONE)
                    continue;
                if (d == VIRBUILD_BLOCK_NONE) {
                    d = p;
                    continue;
                }
                while (p != d) {
                    while (ri[p] > ri[d])
                        p = S->immediate_dominators[p];
                    while (ri[d] > ri[p])
                        d = S->immediate_dominators[d];
                }
            }
            if (d != S->immediate_dominators[b]) {
                S->immediate_dominators[b] = d;
                changed = true;
            }
        }
    }
    for (uint32_t i = n; i-- > 1;) { /* (pushed in reverse: kept in order) */
        uint32_t b = V->block_order[i], d = S->immediate_dominators[b];

        S->dominator_next_sibling[b] = S->dominator_first_child[d];
        S->dominator_first_child[d] = b;
    }
}

VPRIV uint32_t virbuild_block_predecessor_index(const virbuild_context *V,
                                                uint32_t j, uint32_t b)
{
    for (uint32_t i = 0; i < V->blocks[j].predecessor_count; i++)
        if (V->predecessors[V->blocks[j].predecessor_first + i] == b)
            return i;
    return VIRBUILD_BLOCK_NONE;
}

/* the edge b -> t needs a block of its own: t has parameters and b does not end in br */
VPRIV void virbuild_critical_edges_split(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    uint32_t
        n0 = V->block_order_count,
        nb0 =
            V->block_count; /* blocks from nb0 on are this pass's edge blocks */

    /* a landing pad takes no parameters (8.8).  The SSA construction places
       some where a variable is read after a pad (the result variable of a
       function whose handler falls through to its return): -O2's passes
       find them trivial or dead, and here, at -O1, so do the same two */
    bool pad_parameters = false;
    for (uint32_t i = 0; V->eh_used && i < n0; i++) {
        const virbuild_preir_block &k = V->blocks[V->block_order[i]];
        for (uint32_t p = k.first_parameter; k.is_landing_pad && p;
             p = V->insns[p].next)
            pad_parameters = pad_parameters || V->forward[p] == p;
    }
    if (pad_parameters) {
        while (virbuild_parameters_trivial_remove(e))
            ;
        virbuild_parameters_dead_remove(e);
    }

    for (uint32_t i = 0; i < n0; i++) {
        uint32_t b = V->block_order[i],
                 ns = virbuild_block_successor_count(V, b);

        if (V->insns[V->blocks[b].terminator].insn.op == vir::VIR_OP_BR)
            continue;
        for (uint32_t k = 0; k < ns; k++) {
            uint32_t t = *virbuild_block_successor_pointer(V, b, k), live = 0,
                     eb = VIRBUILD_BLOCK_NONE;

            for (uint32_t p = V->blocks[t].first_parameter; p;
                 p = V->insns[p].next)
                live += V->forward[p] == p;
            if (!live)
                continue;
            /* an invoke's normal block has the invoke's block as its only
               predecessor (8.8): its parameters are the values the edge
               passes, and the `proj`s of the invoke's result stay right
               after it (no edge block between them; the allocator's 15.1
               precondition) */
            if (V->insns[V->blocks[b].terminator].insn.op ==
                    vir::VIR_OP_INVOKE &&
                !V->blocks[t].is_landing_pad &&
                V->blocks[t].predecessor_count == 1) {
                for (uint32_t p = V->blocks[t].first_parameter; p;
                     p = V->insns[p].next)
                    if (V->forward[p] == p)
                        V->forward[p] = virbuild_value_resolve(
                            V, V->extra[V->insns[p].insn.b]);
                continue;
            }
            /* (an invoke's targets take no parameters, 8.8: a landing pad
               cannot take them, and values reach it through slots) */
            if (V->insns[V->blocks[b].terminator].insn.op ==
                    vir::VIR_OP_INVOKE &&
                V->blocks[t].is_landing_pad) {
                snprintf(V->failure_detail, sizeof V->failure_detail,
                         "a landing pad takes parameters");
                virbuild_fail(e, VIRBUILD_FAILURE(exceptions));
            }
            /* one edge block per (b, t): t's predecessor b becomes it */
            for (uint32_t j = 0; j < V->blocks[t].predecessor_count; j++)
                if (V->predecessors[V->blocks[t].predecessor_first + j] == b) {
                    eb = virbuild_block_new(e);
                    V->blocks[eb].terminator = virbuild_preir_insn_add(
                        e, vir::VIR_OP_BR, vir::VIR_TYPE_VOID, 0, t, 0, 0, eb);
                    V->blocks[eb].is_reachable = 1;
                    VIRBUILD_ARRAY_GROW(V->predecessors, V->predecessor_count,
                                        V->predecessor_capacity, 1);
                    V->blocks[eb].predecessor_first = V->predecessor_count;
                    V->predecessors[V->predecessor_count++] = b;
                    V->blocks[eb].predecessor_count = 1;
                    V->predecessors[V->blocks[t].predecessor_first + j] = eb;
                    VIRBUILD_ARRAY_GROW(V->block_order, V->block_order_count,
                                        V->block_order_capacity, 1);
                    V->block_order[V->block_order_count++] = eb;
                    break;
                }
            if (eb ==
                VIRBUILD_BLOCK_NONE) { /* already split: the edge block whose br goes to t
						 * (not a block of the function that only branches there:
						 * switch cases 8, 9 -> t and 12 -> { op = 10; br t }) */
                for (uint32_t j = 0; j < V->blocks[t].predecessor_count; j++) {
                    uint32_t q =
                        V->predecessors[V->blocks[t].predecessor_first + j];

                    if (q >= nb0 && V->blocks[q].predecessor_count == 1 &&
                        V->predecessors[V->blocks[q].predecessor_first] == b &&
                        !V->blocks[q].first_insn &&
                        V->insns[V->blocks[q].terminator].insn.op ==
                            vir::VIR_OP_BR &&
                        V->insns[V->blocks[q].terminator].insn.a == t)
                        eb = q;
                }
            }
            *virbuild_block_successor_pointer(V, b, k) = eb;
        }
    }
    if (V->block_order_count == n0)
        return;
    /* the edge blocks right after the block they leave (layout: a fall-through, not a jump back) */
    {
        /* each block's edge blocks as a list in their order: one pass, not one per block */
        uint32_t nb = V->block_count, ne = V->block_order_count - n0;
        uint32_t *o = static_cast<uint32_t *>(virbuild_pass_scratch_get(
                     e, (static_cast<uint64_t>(V->block_order_count) +
                         2 * static_cast<uint64_t>(nb) + ne) *
                            sizeof *o)),
                 *head = o + V->block_order_count, *tail = head + nb,
                 *next = tail + nb, m = 0;

        for (uint32_t b = 0; b < nb; b++)
            head[b] = VIRBUILD_BLOCK_NONE;
        for (uint32_t j = 0; j < ne; j++) {
            uint32_t q = V->block_order[n0 + j],
                     b = V->predecessors[V->blocks[q].predecessor_first];

            next[j] = VIRBUILD_BLOCK_NONE;
            if (head[b] == VIRBUILD_BLOCK_NONE)
                head[b] = j;
            else
                next[tail[b]] = j;
            tail[b] = j;
        }
        for (auto entry : common::vspan(V->block_order, n0)) {
            uint32_t b = entry;

            o[m++] = b;
            for (uint32_t j = head[b]; j != VIRBUILD_BLOCK_NONE; j = next[j])
                o[m++] = V->block_order[n0 + j];
        }
        memcpy(V->block_order, o, static_cast<size_t>(m) * sizeof *o);
    }
}

/* ---------------- straight-line blocks ---------------- */

/* whether block t, the only successor of a block ending in br, can become its tail */
static bool virbuild_block_can_join(virbuild_context *V, uint32_t b, uint32_t t)
{
    const virbuild_preir_block *k = &V->blocks[t];

    if (t == b || t == V->block_order[0] || k->predecessor_count != 1 ||
        k->is_landing_pad || !k->terminator)
        return false;
    for (uint32_t p = k->first_parameter; p; p = V->insns[p].next)
        if (V->forward[p] == p)
            return false;
    /* an address-taken label's block: the dispatch's target list names it */
    for (const auto &target :
         common::vspan(V->indirect_targets, V->indirect_count))
        if (target.block == t)
            return false;
    return true;
}

/*
 * A block ending in br takes in its successor when no other block reaches that one: what
 * inlining leaves behind.  The lowerings fuse a compare with its branch or select only within
 * a block.
 */
VPRIV bool virbuild_straight_blocks_join(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    uint32_t n = 0;
    bool changed = false;

    /* a label's address names a block */
    for (const auto &insn : common::vspan(V->insns, V->insn_count))
        if (insn.insn.op == vir::VIR_OP_LABELADDR)
            return false;
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];
        virbuild_preir_block *k = &V->blocks[b];

        while (k->is_reachable && k->terminator &&
               V->insns[k->terminator].insn.op == vir::VIR_OP_BR) {
            uint32_t t = V->insns[k->terminator].insn.a;

            if (!virbuild_block_can_join(V, b, t))
                break;
            virbuild_preir_block *q = &V->blocks[t];

            for (uint32_t x = q->first_insn; x; x = V->insns[x].next)
                V->insns[x].block = b;
            if (q->first_insn) {
                if (k->last_insn)
                    V->insns[k->last_insn].next = q->first_insn;
                else
                    k->first_insn = q->first_insn;
                k->last_insn = q->last_insn;
            }
            k->terminator = q->terminator;
            V->insns[k->terminator].block = b;
            uint32_t successors = virbuild_block_successor_count(V, b);

            for (uint32_t s = 0; s < successors; s++) {
                virbuild_preir_block *next =
                    &V->blocks[*virbuild_block_successor_pointer(V, b, s)];

                for (uint32_t j = 0; j < next->predecessor_count; j++)
                    if (V->predecessors[next->predecessor_first + j] == t)
                        V->predecessors[next->predecessor_first + j] = b;
            }
            q->first_insn = q->last_insn = q->terminator = 0;
            q->is_reachable = 0;
            /* (the computed gotos' dispatch taken in: its ibr is b's now) */
            if (t == V->indirect_dispatch)
                V->indirect_dispatch = b;
            changed = true;
        }
    }
    if (!changed)
        return false;
    for (auto entry : V->block_order_range())
        if (V->blocks[entry].is_reachable)
            V->block_order[n++] = entry;
    V->block_order_count = n;
    return true;
}
