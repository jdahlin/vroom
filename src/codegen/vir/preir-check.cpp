/*
 * The pre-IR's invariants, checked between passes (-fvir-passes=verify, pass-table.c).
 *
 * Only the invariants written down today (preir.h; quality-vir-build.md section 2, as
 * doc/quality/WORK-vir.md step 2b lists them), each as far as the facts the driver
 * knows to be valid allow:
 *   value 0 is none: no live instruction's operand (a list ends at 0, so it is in none);
 *   a constant has blk == VIRBUILD_BLOCK_NONE and is in no list (a list member has its block's
 *   number; the terminator is one);
 *   VIRBUILD_FACT_ORDER: V->order holds blocks reachable from block 0 only, each once, and each
 *   has a terminator; every operand is a constant or a value of a block in V->order;
 *   VIRBUILD_FACT_PREDS: a block's predecessors are distinct, in V->order, and are exactly the
 *   blocks of V->order that name it as a successor; every use is dominated by its definition,
 *   on dominators the check computes itself.
 * What it does not check because nothing writes it down: types, that every reachable block
 * is in V->order.
 */
#include "common/attributes.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "pass-table.h"
namespace codegen
{

struct VirbuildPreirChecker {
    VirbuildContext *context;
    uint8_t *
        is_live; /* per value: a live instruction or parameter of a block in V->order */
    uint8_t *in_order; /* per block: in V->order */
    char *buf;
    size_t count;
    const char *bad;
};

static void virbuild_preir_check_fail(VirbuildPreirChecker *k, const char *fmt,
                                      ...) VFORMAT(2, 3);
static void virbuild_preir_check_fail(VirbuildPreirChecker *k, const char *fmt,
                                      ...)
{
    va_list ap;

    if (k->bad)
        return;
    va_start(ap, fmt);
    vsnprintf(k->buf, k->count, fmt, ap);
    va_end(ap);
    k->bad = k->buf;
}

static void virbuild_preir_check_operand(VirbuildPreirChecker *k, uint32_t q,
                                         uint32_t o)
{
    VirbuildContext *V = k->context;
    if (o == 0 || o >= V->insn_count) {
        const char *selected = nullptr;
        if (o) {
            selected = "past the last value";
        } else {
            selected = "which is none";
        }
        virbuild_preir_check_fail(k, "v%u (%s) has the operand v%u, %s", q,
                                  vir::opcode_info(V->insns[q].insn.op).name, o,
                                  selected);
        return;
    }
    if (V->insns[o].block != VIRBUILD_BLOCK_NONE && !k->is_live[o])
        virbuild_preir_check_fail(
            k, "v%u (%s) reads v%u (%s in b%u), which is not live", q,
            vir::opcode_info(V->insns[q].insn.op).name, o,
            vir::opcode_info(V->insns[o].insn.op).name, V->insns[o].block);
}

/* the operands of live instruction q */
static void virbuild_preir_check_operands(VirbuildPreirChecker *k, uint32_t q)
{
    VirbuildContext *V = k->context;

    VIRBUILD_FOR_EACH_OPERAND(V, q, o, virbuild_preir_check_operand(k, q, *o));
}

/* one block's lists: members in range, of this block, not constants, each once */
static void virbuild_preir_check_lists(VirbuildPreirChecker *k, uint32_t b,
                                       uint8_t *seen)
{
    VirbuildContext *V = k->context;
    const VirbuildPreirBlock *B = &V->blocks[b];
    uint32_t steps = 0;

    for (uint32_t q = B->first_insn; q && !k->bad; q = V->insns[q].next) {
        if (q >= V->insn_count) {
            virbuild_preir_check_fail(
                k, "b%u: its list holds v%u, past the last value", b, q);
            return;
        }
        if (seen[q]++ || ++steps > V->insn_count) {
            virbuild_preir_check_fail(k, "b%u: v%u is in a block list twice", b,
                                      q);
            return;
        }
        if (V->insns[q].block != b)
            virbuild_preir_check_fail(
                k, "b%u: its list holds v%u (%s), which says it is elsewhere",
                b, q, vir::opcode_info(V->insns[q].insn.op).name);
    }
    if (B->terminator && !k->bad) {
        if (B->terminator >= V->insn_count)
            virbuild_preir_check_fail(
                k, "b%u: its terminator v%u is past the last value", b,
                B->terminator);
        else if (V->insns[B->terminator].block != b ||
                 !vir::opcode_is_terminator(V->insns[B->terminator].insn.op))
            virbuild_preir_check_fail(
                k, "b%u: its terminator v%u is %s in b%u", b, B->terminator,
                vir::opcode_info(V->insns[B->terminator].insn.op).name,
                V->insns[B->terminator].block);
    }
}

static bool virbuild_preir_check_successors_are_ok(VirbuildPreirChecker *k,
                                                   uint32_t b)
{
    VirbuildContext *V = k->context;
    uint32_t n = virbuild_block_successor_count(V, b);

    for (uint32_t j = 0; j < n; j++)
        if (*virbuild_block_successor_pointer(V, b, j) >= V->block_count) {
            virbuild_preir_check_fail(
                k, "b%u: successor %u is b%u, past the last block", b, j,
                *virbuild_block_successor_pointer(V, b, j));
            return false;
        }
    return true;
}

static void virbuild_preir_check_order(VirbuildPreirChecker *k)
{
    VirbuildContext *V = k->context;
    auto *reach = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(V->block_count) + 1, 1));
    uint32_t *stk = static_cast<uint32_t *>(malloc(
                 (static_cast<size_t>(V->block_count) + 1) * sizeof *stk)),
             sp = 0;

    if (!reach || !stk) {
        virbuild_preir_check_fail(k, "out of memory in the check");
        goto out;
    }
    for (uint32_t i = 0; i < V->block_order_count && !k->bad; i++) {
        uint32_t b = V->block_order[i];

        if (b >= V->block_count)
            virbuild_preir_check_fail(
                k, "V->order[%u] is b%u, past the last block", i, b);
        else if (k->in_order[b]++)
            virbuild_preir_check_fail(k, "b%u is in V->order twice", b);
        else if (!V->blocks[b].terminator)
            virbuild_preir_check_fail(
                k, "b%u is in V->order and has no terminator", b);
    }
    if (k->bad || !V->block_count)
        goto out;
    reach[0] = 1, stk[sp++] = 0;
    while (sp && !k->bad) {
        uint32_t b = stk[--sp], n = 0;

        if (!virbuild_preir_check_successors_are_ok(k, b))
            break;
        n = virbuild_block_successor_count(V, b);
        for (uint32_t j = 0; j < n; j++) {
            uint32_t t = *virbuild_block_successor_pointer(V, b, j);

            if (!reach[t])
                reach[t] = 1, stk[sp++] = t;
        }
    }
    for (uint32_t i = 0; i < V->block_order_count && !k->bad; i++)
        if (!reach[V->block_order[i]])
            virbuild_preir_check_fail(
                k, "b%u is in V->order but not reachable from b0",
                V->block_order[i]);
out:
    free(reach), free(stk);
}

static void virbuild_preir_check_predecessors(VirbuildPreirChecker *k)
{
    VirbuildContext *V = k->context;

    for (uint32_t i = 0; i < V->block_order_count && !k->bad; i++) {
        uint32_t b = V->block_order[i];
        const VirbuildPreirBlock *B = &V->blocks[b];

        if (static_cast<uint64_t>(B->predecessor_first) + B->predecessor_count >
            V->predecessor_capacity) {
            virbuild_preir_check_fail(
                k, "b%u: its predecessor list lies outside V->pr", b);
            return;
        }
        for (uint32_t j = 0; j < B->predecessor_count && !k->bad; j++) {
            uint32_t p = V->predecessors[B->predecessor_first + j], n = 0,
                     found = 0;

            for (uint32_t l = 0; l < j; l++)
                if (V->predecessors[B->predecessor_first + l] == p)
                    virbuild_preir_check_fail(
                        k, "b%u: predecessor b%u is listed twice", b, p);
            if (p >= V->block_count || !k->in_order[p]) {
                virbuild_preir_check_fail(
                    k, "b%u: predecessor b%u is not in V->order", b, p);
                break;
            }
            n = virbuild_block_successor_count(V, p);
            for (uint32_t s = 0; s < n; s++)
                found |= *virbuild_block_successor_pointer(V, p, s) == b;
            if (!found)
                virbuild_preir_check_fail(
                    k, "b%u: predecessor b%u does not branch to it", b, p);
        }
    }
    /* every edge from a block of V->order is in its target's list */
    for (uint32_t i = 0; i < V->block_order_count && !k->bad; i++) {
        uint32_t b = V->block_order[i], n = 0;

        if (!virbuild_preir_check_successors_are_ok(k, b))
            return;
        n = virbuild_block_successor_count(V, b);
        for (uint32_t s = 0; s < n && !k->bad; s++) {
            uint32_t t = *virbuild_block_successor_pointer(V, b, s);
            bool found = false;

            for (uint32_t j = 0; j < V->blocks[t].predecessor_count; j++)
                found |=
                    V->predecessors[V->blocks[t].predecessor_first + j] == b;
            if (!found)
                virbuild_preir_check_fail(k,
                                          "b%u branches to b%u, which does not "
                                          "list it as a predecessor",
                                          b, t);
        }
    }
}

/* the live values of the blocks in V->order, then the operands of each */
static void virbuild_preir_check_values(VirbuildPreirChecker *k)
{
    VirbuildContext *V = k->context;

    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];

        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next)
            k->is_live[q] = 1;
        if (V->blocks[b].terminator)
            k->is_live[V->blocks[b].terminator] = 1;
    }
    for (uint32_t i = 0; i < V->block_order_count && !k->bad; i++) {
        uint32_t b = V->block_order[i];

        for (uint32_t q = V->blocks[b].first_insn; q && !k->bad;
             q = V->insns[q].next)
            virbuild_preir_check_operands(k, q);
        if (V->blocks[b].terminator && !k->bad)
            virbuild_preir_check_operands(k, V->blocks[b].terminator);
    }
}

/* the dominators of V->order (Cooper, Harvey and Kennedy), the place of each value in its block,
   and every live use against them */
struct VirbuildPreirDominance {
    uint32_t
        *rpo; /* per block: its index in V->order, or VIRBUILD_BLOCK_NONE */
    uint32_t *idom; /* per block: the immediate dominator (the entry its own) */
    uint32_t *
        place; /* per value: parameters 0, then 1, 2, ... in the block's list */
};

static uint32_t virbuild_preir_dominator_meet(const VirbuildPreirDominance *d,
                                              uint32_t a, uint32_t b)
{
    while (a != b) {
        while (d->rpo[a] > d->rpo[b])
            a = d->idom[a];
        while (d->rpo[b] > d->rpo[a])
            b = d->idom[b];
    }
    return a;
}

static bool virbuild_preir_dominates(const VirbuildPreirDominance *d,
                                     uint32_t a, uint32_t b)
{
    for (;;) {
        if (a == b)
            return true;
        if (d->idom[b] == b)
            return false;
        b = d->idom[b];
    }
}

static void virbuild_preir_dominance_compute(const VirbuildContext *V,
                                             VirbuildPreirDominance *d)
{
    bool changed = true;

    for (uint32_t b = 0; b < V->block_count; b++)
        d->rpo[b] = d->idom[b] = VIRBUILD_BLOCK_NONE;
    for (uint32_t i = 0; i < V->block_order_count; i++)
        d->rpo[V->block_order[i]] = i;
    d->idom[V->block_order[0]] = V->block_order[0];
    while (changed) {
        changed = false;
        for (uint32_t i = 1; i < V->block_order_count; i++) {
            uint32_t b = V->block_order[i], best = VIRBUILD_BLOCK_NONE;
            const VirbuildPreirBlock *B = &V->blocks[b];

            for (uint32_t j = 0; j < B->predecessor_count; j++) {
                uint32_t p = V->predecessors[B->predecessor_first + j];

                if (d->idom[p] == VIRBUILD_BLOCK_NONE)
                    continue;
                if (best == VIRBUILD_BLOCK_NONE)
                    best = p;
                else
                    best = virbuild_preir_dominator_meet(d, p, best);
            }
            if (best != d->idom[b]) {
                d->idom[b] = best;
                changed = true;
            }
        }
    }
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i], n = 1;

        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next)
            d->place[q] = n++;
        if (V->blocks[b].terminator)
            d->place[V->blocks[b].terminator] = n;
    }
}

/* operand o of value q in block `at` */
static void virbuild_preir_check_use(VirbuildPreirChecker *k,
                                     const VirbuildPreirDominance *d,
                                     uint32_t q, uint32_t o, uint32_t at)
{
    VirbuildContext *V = k->context;
    uint32_t rb = V->insns[o].block;

    if (!o || rb == VIRBUILD_BLOCK_NONE)
        return;
    if (rb == at) {
        if (d->place[o] < d->place[q])
            return;
    } else if (d->idom[at] != VIRBUILD_BLOCK_NONE &&
               d->idom[rb] != VIRBUILD_BLOCK_NONE &&
               virbuild_preir_dominates(d, rb, at))
        return;
    virbuild_preir_check_fail(
        k, "v%u (%s) in b%u uses v%u (%s in b%u), which does not dominate it",
        q, vir::opcode_info(V->insns[q].insn.op).name, V->insns[q].block, o,
        vir::opcode_info(V->insns[o].insn.op).name, rb);
}

static void virbuild_preir_check_dominance(VirbuildPreirChecker *k)
{
    VirbuildContext *V = k->context;
    VirbuildPreirDominance d = {
        .rpo = static_cast<uint32_t *>(
            calloc(static_cast<size_t>(V->block_count) + 1, 4)),
        .idom = static_cast<uint32_t *>(
            calloc(static_cast<size_t>(V->block_count) + 1, 4)),
        .place = static_cast<uint32_t *>(
            calloc(static_cast<size_t>(V->insn_count) + 1, 4))};

    if (!d.rpo || !d.idom || !d.place || !V->block_order_count) {
        free(d.rpo), free(d.idom), free(d.place);
        return;
    }
    virbuild_preir_dominance_compute(V, &d);
    for (uint32_t i = 0; i < V->block_order_count && !k->bad; i++) {
        uint32_t b = V->block_order[i];
        const VirbuildPreirBlock *B = &V->blocks[b];

        for (uint32_t q = B->first_insn; q && !k->bad; q = V->insns[q].next)
            VIRBUILD_FOR_EACH_OPERAND(
                V, q, o, virbuild_preir_check_use(k, &d, q, *o, b));
        if (B->terminator && !k->bad)
            VIRBUILD_FOR_EACH_OPERAND(
                V, B->terminator, o,
                virbuild_preir_check_use(k, &d, B->terminator, *o, b));
    }
    free(d.rpo), free(d.idom), free(d.place);
}

VPRIV const char *virbuild_preir_check(CodegenContext *e, uint32_t valid,
                                       char *buf, size_t n)
{
    VirbuildContext *V = e->vir_builder;
    VirbuildPreirChecker k = {.context = V, .buf = buf, .count = n};
    uint8_t *seen = nullptr;

    if (!V->insn_count) {
        snprintf(buf, n, "no values (value 0, none, is missing)");
        return buf;
    }
    k.is_live = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(V->insn_count) + 1, 1));
    k.in_order = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(V->block_count) + 1, 1));
    seen = static_cast<uint8_t *>(
        calloc(static_cast<size_t>(V->insn_count) + 1, 1));
    if (!k.is_live || !k.in_order || !seen) {
        virbuild_preir_check_fail(&k, "out of memory in the check");
        goto out;
    }
    for (uint32_t i = 1; i < V->insn_count && !k.bad; i++)
        if (vir::opcode_is_constant(V->insns[i].insn.op) &&
            V->insns[i].block != VIRBUILD_BLOCK_NONE)
            virbuild_preir_check_fail(
                &k, "constant v%u (%s) says it is in b%u", i,
                vir::opcode_info(V->insns[i].insn.op).name, V->insns[i].block);
    if (valid & VirbuildFactOrder) {
        virbuild_preir_check_order(&k);
        for (uint32_t i = 0; i < V->block_order_count && !k.bad; i++)
            virbuild_preir_check_lists(&k, V->block_order[i], seen);
    } else
        for (uint32_t b = 0; b < V->block_count && !k.bad; b++)
            virbuild_preir_check_lists(&k, b, seen);
    if (!k.bad && (valid & VirbuildFactOrder) && (valid & VirbuildFactPreds))
        virbuild_preir_check_predecessors(&k);
    if (!k.bad && (valid & VirbuildFactOrder))
        virbuild_preir_check_values(&k);
    if (!k.bad && (valid & VirbuildFactOrder) && (valid & VirbuildFactPreds))
        codegen::virbuild_preir_check_dominance(&k);
out:
    free(k.is_live), free(k.in_order), free(seen);
    return k.bad;
}
} // namespace codegen
