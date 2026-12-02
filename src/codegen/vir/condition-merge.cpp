/* Two branches to a common destination become one. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "common/span.h"

/*
 * Two branches to a common destination become one, as LLVM's SimplifyCFG
 * (FoldBranchToCommonDest): b ends in brif c1, S, O (or O, S) where S is b's alone,
 * holds one integer compare c2 and ends in brif c2 with O as one target.  Then b
 * computes c2 too and branches once on c1 and c2 (S on c1's true side) or c1 or c2
 * (false side), c2 inverted when O is S's true target; S goes.  O's parameters must
 * take the same values from b and from S.  The lowering turns the joined condition
 * into cmp + ccmp, so a compare that is a cbz or tbz on its own (against 0 or -1)
 * is left as its own branch.  Repeated: a && b && c is one chain.
 */
static bool virbuild_condition_is_zero_test(virbuild_context *V, uint32_t c)
{
    const vir::Insn *in = &V->insns[c].insn;
    int cc = in->flags & 15;
    int64_t k;

    if (!virbuild_value_integer_constant(V, virbuild_value_resolve(V, in->b),
                                         &k))
        return false;
    if (!k) {
        return cc == 0 || cc == 1 || cc == 2 || cc == 5 || cc == 7 || cc == 8;
    } else {
        return k == -1 && (cc == 3 || cc == 4);
    }
}

/* v is a condition the lowering reads from the flags: a compare, or and/or of such a
 * condition and a compare; all in block b, each read once */
static bool
virbuild_condition_is_chainable(virbuild_context *V, uint32_t v,
                                common::vspan_range<const uint32_t> cnt)
{
    for (;;) {
        const virbuild_preir_insn *x = &V->insns[v];
        uint32_t r;

        if (x->block != cnt.size() || cnt[v] != 1)
            return false;
        if (x->insn.op == vir::VIR_OP_ICMP)
            return !virbuild_condition_is_zero_test(V, v);
        if ((x->insn.op != vir::VIR_OP_AND && x->insn.op != vir::VIR_OP_OR) ||
            x->insn.type != vir::VIR_TYPE_I32)
            return false;
        r = virbuild_value_resolve(V, x->insn.b);
        if (V->insns[r].insn.op != vir::VIR_OP_ICMP ||
            V->insns[r].block != cnt.size() || cnt[r] != 1 ||
            virbuild_condition_is_zero_test(V, r))
            return false;
        v = virbuild_value_resolve(V, x->insn.a);
    }
}

namespace
{
/* an edge from -> to that threading made in place of from -> via -> to: its
 * arguments for to are via's, with via's parameter replaced by what from passed */
struct ThreadedEdge {
    uint32_t from, via, to, parameter;
};

/* the argument of old edge from -> b for parameter bp, or 0 */
static uint32_t virbuild_old_argument(const virbuild_context *V, uint32_t bp,
                                      uint32_t b, uint32_t from,
                                      const uint32_t *old_preds,
                                      const uint32_t *old_first,
                                      const uint32_t *old_count)
{
    for (uint32_t k = 0; k < old_count[b]; k++)
        if (old_preds[old_first[b] + k] == from)
            return V->extra[V->insns[bp].insn.b + k];
    return 0;
}

static void virbuild_predecessors_rebuild_preserving_bparams(
    codegen_context *e, const ThreadedEdge *edges, uint32_t nedges)
{
    virbuild_context *V = e->vir_builder;
    uint32_t nb = V->block_count, old_pc = V->predecessor_count;
    uint32_t *old_preds = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(old_pc) + 1) * sizeof *old_preds));
    uint32_t *old_first = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(nb) + 1) * sizeof *old_first));
    uint32_t *old_count = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(nb) + 1) * sizeof *old_count));
    if (!old_preds || !old_first || !old_count) {
        free(old_preds);
        free(old_first);
        free(old_count);
        virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    }
    memcpy(old_preds, V->predecessors, old_pc * sizeof *old_preds);
    for (uint32_t b = 0; b < nb; b++) {
        old_first[b] = V->blocks[b].predecessor_first;
        old_count[b] = V->blocks[b].predecessor_count;
    }
    virbuild_block_order_compute(e);
    virbuild_block_predecessors_compute(e);
    uint32_t tmp_cap = 0;
    uint32_t *tmp = nullptr;
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];
        virbuild_preir_block *kb = &V->blocks[b];
        if (!kb->first_parameter || !kb->predecessor_count)
            continue;
        if (kb->predecessor_count > tmp_cap) {
            tmp_cap = kb->predecessor_count;
            tmp = static_cast<uint32_t *>(
                realloc(tmp, static_cast<size_t>(tmp_cap) * sizeof *tmp));
            if (!tmp)
                virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        }
        for (uint32_t bp = kb->first_parameter; bp; bp = V->insns[bp].next) {
            if (V->forward[bp] != bp)
                continue;
            for (uint32_t j = 0; j < kb->predecessor_count; j++) {
                uint32_t P = V->predecessors[kb->predecessor_first + j];
                uint32_t v = virbuild_old_argument(V, bp, b, P, old_preds,
                                                   old_first, old_count);
                for (uint32_t t = 0; !v && t < nedges; t++) {
                    if (edges[t].from != P || edges[t].to != b)
                        continue;
                    v = virbuild_old_argument(V, bp, b, edges[t].via, old_preds,
                                              old_first, old_count);
                    if (virbuild_value_resolve(V, v) == edges[t].parameter)
                        v = virbuild_old_argument(V, edges[t].parameter,
                                                  edges[t].via, P, old_preds,
                                                  old_first, old_count);
                }
                tmp[j] = v;
            }
            if (kb->predecessor_count > old_count[b])
                V->insns[bp].insn.b =
                    virbuild_extra_append(e, tmp, kb->predecessor_count);
            else
                memcpy(&V->extra[V->insns[bp].insn.b], tmp,
                       static_cast<size_t>(kb->predecessor_count) *
                           sizeof *tmp);
        }
    }
    free(tmp);
    free(old_preds);
    free(old_first);
    free(old_count);
}
} // namespace

VPRIV bool virbuild_conditions_merge(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    uint64_t ncnt =
        static_cast<uint64_t>(V->insn_count) + V->block_order_count + 1;
    /* the use counts, then the threaded edges (at most one per predecessor edge) */
    uint64_t nedge_max = static_cast<uint64_t>(V->predecessor_count) + 1;
    ncnt += ncnt & 1; /* the edges 8-aligned */
    uint32_t *cnt = static_cast<uint32_t *>(virbuild_pass_scratch_get(
        e, ncnt * sizeof *cnt + nedge_max * sizeof(ThreadedEdge)));
    ThreadedEdge *edges =
        static_cast<ThreadedEdge *>(static_cast<void *>(cnt + ncnt));
    uint32_t nedges = 0;
    bool any = false, again = true;

    memset(cnt, 0, static_cast<size_t>(ncnt) * sizeof *cnt);
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];

        for (uint32_t p = V->blocks[b].first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p)
                VIRBUILD_FOR_EACH_OPERAND(V, p, o,
                                          cnt[virbuild_value_resolve(V, *o)]++);
        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next)
            if (virbuild_value_resolve(V, q) == q &&
                !virbuild_promote_store_is_dead(V, q))
                VIRBUILD_FOR_EACH_OPERAND(V, q, o,
                                          cnt[virbuild_value_resolve(V, *o)]++);
        if (V->blocks[b].terminator)
            VIRBUILD_FOR_EACH_OPERAND(V, V->blocks[b].terminator, o,
                                      cnt[virbuild_value_resolve(V, *o)]++);
    }
    /* Jump threading on constant block parameters: if block M only tests a
     * single live BPARAM p (directly, icmp.eq/ne(p, K) or xor(p, K)) and branches to
     * parameter-free T/F, redirect any predecessor passing a constant for p
     * directly to T or F, then rebuild RPO and predecessors preserving BPARAMs. */
    bool threaded = false;
    /* Constant/non-null branch folding: brif(const_or_slotaddr, T, F) -> br. */
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];
        virbuild_preir_block *kb = &V->blocks[b];
        uint32_t tm = kb->terminator;
        if (!kb->is_reachable || !tm ||
            V->insns[tm].insn.op != vir::VIR_OP_BRIF)
            continue;
        uint32_t cond = virbuild_value_resolve(V, V->insns[tm].insn.a);
        int64_t cval = 0;
        bool known = false, nonzero = false;
        if (V->insns[cond].insn.op == vir::VIR_OP_SLOTADDR) {
            known = true;
            nonzero = true;
        } else if (virbuild_value_integer_constant(V, cond, &cval)) {
            known = true;
            nonzero = cval != 0;
            if (V->insns[cond].insn.type == vir::VIR_TYPE_I32)
                nonzero = static_cast<uint32_t>(cval) != 0;
        }
        if (!known)
            continue;
        uint32_t target = V->insns[tm].insn.c;
        if (nonzero)
            target = V->insns[tm].insn.b;
        V->insns[tm].insn = VCC_LITERAL(vir::Insn, vir::VIR_OP_BR,
                                        vir::VIR_TYPE_VOID, 0, target, 0, 0);
        threaded = true;
    }
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t M = V->block_order[i];
        virbuild_preir_block *km = &V->blocks[M];
        uint32_t tm = km->terminator;
        if (!km->is_reachable || !km->first_parameter ||
            !km->predecessor_count || !tm ||
            V->insns[tm].insn.op != vir::VIR_OP_BRIF)
            continue;
        uint32_t T = V->insns[tm].insn.b, F = V->insns[tm].insn.c;
        if (T == M || F == M || T == F)
            continue;
        uint32_t cond = virbuild_value_resolve(V, V->insns[tm].insn.a);
        /* the condition: p, icmp.eq/ne p, K or xor p, K (a negated flag) */
        uint32_t p = cond, cmp_insn = 0;
        int test = 0; /* 0 p, 1 p == K, 2 p != K, 3 p ^ K */
        int64_t key = 0;
        if (V->insns[p].block == M &&
            (V->insns[p].insn.op == vir::VIR_OP_ICMP ||
             V->insns[p].insn.op == vir::VIR_OP_XOR)) {
            uint32_t ca = virbuild_value_resolve(V, V->insns[p].insn.a);
            uint32_t cb = virbuild_value_resolve(V, V->insns[p].insn.b);
            int kind = 3;
            if (V->insns[p].insn.op == vir::VIR_OP_ICMP) {
                int cc = V->insns[p].insn.flags & 15;
                kind = 0;
                if (cc == 0)
                    kind = 1;
                else if (cc == 1)
                    kind = 2;
            }
            if (kind && virbuild_value_integer_constant(V, cb, &key)) {
                cmp_insn = p;
                test = kind;
                p = ca;
            }
        }
        if (V->insns[p].insn.op != vir::VIR_OP_BPARAM || V->insns[p].block != M)
            continue;
        bool ok_m = true;
        for (uint32_t bp = km->first_parameter; bp; bp = V->insns[bp].next) {
            if (V->forward[bp] != bp)
                continue;
            if (bp != p || cnt[bp] != 1) {
                ok_m = false;
                break;
            }
        }
        if (!ok_m)
            continue;
        for (uint32_t q = km->first_insn; q; q = V->insns[q].next) {
            if (virbuild_value_resolve(V, q) != q ||
                virbuild_promote_store_is_dead(V, q))
                continue;
            if (q == cmp_insn && cnt[q] == 1)
                continue;
            ok_m = false;
            break;
        }
        if (!ok_m)
            continue;
        for (uint32_t j = 0; j < km->predecessor_count; j++) {
            uint32_t P = V->predecessors[km->predecessor_first + j];
            if (P == M || !V->blocks[P].is_reachable ||
                !V->blocks[P].terminator)
                continue;
            uint32_t val =
                virbuild_value_resolve(V, V->extra[V->insns[p].insn.b + j]);
            int64_t cval = 0;
            if (!virbuild_value_integer_constant(V, val, &cval))
                continue;
            if (V->insns[p].insn.type == vir::VIR_TYPE_I32) {
                cval = static_cast<uint32_t>(cval);
                key = static_cast<uint32_t>(key);
            }
            bool taken = cval != 0;
            if (test == 1)
                taken = cval == key;
            else if (test == 2)
                taken = cval != key;
            else if (test == 3)
                taken = (cval ^ key) != 0;
            uint32_t target = F;
            if (taken)
                target = T;
            vir::Insn *pt = &V->insns[V->blocks[P].terminator].insn;
            if (V->blocks[target].first_parameter) {
                /* P must not reach target already (two edges, one list of
                   arguments), and gets M's arguments for it */
                bool reaches = pt->op == vir::VIR_OP_BRIF &&
                               (pt->b == target || pt->c == target);
                for (uint32_t t = 0; t < nedges; t++)
                    reaches |= edges[t].from == P && edges[t].to == target;
                if (reaches)
                    continue;
            }
            if (pt->op == vir::VIR_OP_BR && pt->a == M) {
                pt->a = target;
            } else if (pt->op == vir::VIR_OP_BRIF &&
                       (pt->b == M) != (pt->c == M)) {
                if (pt->b == M)
                    pt->b = target;
                else
                    pt->c = target;
            } else {
                continue;
            }
            if (V->blocks[target].first_parameter)
                edges[nedges++] = VCC_LITERAL(ThreadedEdge, P, M, target, p);
            threaded = true;
        }
    }
    if (threaded) {
        virbuild_predecessors_rebuild_preserving_bparams(e, edges, nedges);
        return true;
    }
    while (again) {
        again = false;
        for (uint32_t i = 0; i < V->block_order_count; i++) {
            static const uint8_t inv[10] = {1, 0, 5, 4, 3, 2, 9, 8, 7, 6};
            uint32_t b = V->block_order[i], t = V->blocks[b].terminator, S, O,
                     X, ts, c1, c2, nlive = 0, ib, is, ix, n, prev;
            bool onfalse, flip;

            if (!V->blocks[b].is_reachable || !t ||
                V->insns[t].insn.op != vir::VIR_OP_BRIF ||
                V->insns[t].insn.b == V->insns[t].insn.c)
                continue;
            c1 = virbuild_value_resolve(V, V->insns[t].insn.a);
            for (int side = 0; side < 2; side++) {
                S = side ? V->insns[t].insn.c : V->insns[t].insn.b,
                O = side ? V->insns[t].insn.b : V->insns[t].insn.c;
                onfalse = side;
                ts = V->blocks[S].terminator;
                if (S == b || O == b || !V->blocks[S].is_reachable ||
                    V->blocks[S].predecessor_count != 1 ||
                    V->predecessors[V->blocks[S].predecessor_first] != b ||
                    !ts || V->insns[ts].insn.op != vir::VIR_OP_BRIF ||
                    V->insns[ts].insn.b == V->insns[ts].insn.c)
                    continue;
                if (V->insns[ts].insn.b == O)
                    X = V->insns[ts].insn.c,
                    flip =
                        !onfalse; /* (and: S goes on when c2 fails; or: O when c2 holds) */
                else if (V->insns[ts].insn.c == O)
                    X = V->insns[ts].insn.b, flip = onfalse;
                else
                    continue;
                if (X == S || X == b)
                    continue;
                {
                    /* -fvir-ccmp=: `all` joins every such pair, `none` none.  The default (`select`) joins only where
					 * the if-conversion can follow (X an empty arm into O, or both into one block: a
					 * value, not control flow).  Joining a plain branch pair costs the second compare
					 * whenever the first decided alone, and pays only when the branches mispredict:
					 * measured on sqlite, all: +0.4 % instructions, cycles unchanged (PLAN-vir.md). */
                    int mode = e->unit->options->vir_aid.ccmp;
                    uint32_t dn = 0;

                    if (mode == cc::CC_CCMP_NONE)
                        continue;
                    if (mode == cc::CC_CCMP_SELECT) {
                        bool ex = virbuild_arm_is_hoistable(V, X, S, 0, &dn);
                        uint32_t jx;
                        if (ex) {
                            jx = V->insns[V->blocks[X].terminator].insn.a;
                        } else {
                            jx = VIRBUILD_BLOCK_NONE;
                        }
                        const virbuild_preir_block *ko = &V->blocks[O];

                        bool eo = ko->terminator &&
                                  V->insns[ko->terminator].insn.op ==
                                      vir::VIR_OP_BR &&
                                  ko->predecessor_count == 2;

                        for (uint32_t p = ko->first_parameter; p && eo;
                             p = V->insns[p].next)
                            eo = V->forward[p] != p;
                        for (uint32_t q = ko->first_insn; q && eo;
                             q = V->insns[q].next)
                            eo = virbuild_value_resolve(V, q) != q ||
                                 virbuild_promote_store_is_dead(V, q) ||
                                 (V->insns[q].insn.op == vir::VIR_OP_MEMSET &&
                                  (V->insns[q].insn.flags &
                                   VIRBUILD_MEMSET_LIFETIME_FLAG));
                        if (!ex ||
                            (jx != O &&
                             !(eo && V->insns[ko->terminator].insn.a == jx)))
                            continue;
                    }
                }
                c2 = virbuild_value_resolve(V, V->insns[ts].insn.a);
                nlive = 0;
                for (uint32_t p = V->blocks[S].first_parameter; p;
                     p = V->insns[p].next)
                    nlive += V->forward[p] == p;
                for (uint32_t q = V->blocks[S].first_insn; q;
                     q = V->insns[q].next)
                    if (virbuild_value_resolve(V, q) == q &&
                        !virbuild_promote_store_is_dead(V, q) &&
                        !(V->insns[q].insn.op == vir::VIR_OP_MEMSET &&
                          (V->insns[q].insn.flags &
                           VIRBUILD_MEMSET_LIFETIME_FLAG))) {
                        if (q == c2) {
                            nlive += 0;
                        } else {
                            nlive += 1;
                        }
                    }
                if (nlive || V->insns[c2].insn.op != vir::VIR_OP_ICMP ||
                    V->insns[c2].block != S || cnt[c2] != 1 ||
                    virbuild_condition_is_zero_test(V, c2) ||
                    !virbuild_condition_is_chainable(V, c1,
                                                     common::vspan(cnt, b)))
                    continue;
                /* c1 is b's last instruction, or a compare that can move there */
                if (V->blocks[b].last_insn != c1 &&
                    V->insns[c1].insn.op != vir::VIR_OP_ICMP)
                    continue;
                ib = virbuild_block_predecessor_index(V, O, b),
                is = virbuild_block_predecessor_index(V, O, S),
                ix = virbuild_block_predecessor_index(V, X, S);
                if (ib == VIRBUILD_BLOCK_NONE || is == VIRBUILD_BLOCK_NONE ||
                    ix == VIRBUILD_BLOCK_NONE || ib == is)
                    continue;
                n = 0;
                for (uint32_t p = V->blocks[O].first_parameter; p;
                     p = V->insns[p].next)
                    if (V->forward[p] == p &&
                        (V->insns[p].insn.b == VIRBUILD_BLOCK_NONE ||
                         virbuild_value_resolve(
                             V, V->extra[V->insns[p].insn.b + ib]) !=
                             virbuild_value_resolve(
                                 V, V->extra[V->insns[p].insn.b + is])))
                        n++;
                if (n)
                    continue;
                /* c1 to b's end, c2 after it, then the and/or */
                if (V->blocks[b].last_insn != c1) {
                    prev = 0;
                    for (uint32_t q = V->blocks[b].first_insn; q != c1;
                         q = V->insns[q].next)
                        prev = q;
                    if (prev)
                        V->insns[prev].next = V->insns[c1].next;
                    else
                        V->blocks[b].first_insn = V->insns[c1].next;
                    V->insns[V->blocks[b].last_insn].next = c1;
                    V->insns[c1].next = 0;
                    V->blocks[b].last_insn = c1;
                }
                prev = 0;
                for (uint32_t q = V->blocks[S].first_insn; q != c2;
                     q = V->insns[q].next)
                    prev = q;
                if (prev)
                    V->insns[prev].next = V->insns[c2].next;
                else
                    V->blocks[S].first_insn = V->insns[c2].next;
                if (V->blocks[S].last_insn == c2)
                    V->blocks[S].last_insn = prev;
                V->insns[c2].block = b, V->insns[c2].next = 0;
                V->insns[V->blocks[b].last_insn].next = c2;
                V->blocks[b].last_insn = c2;
                if (flip)
                    V->insns[c2].insn.flags = static_cast<uint16_t>(
                        (V->insns[c2].insn.flags & ~15u) |
                        inv[V->insns[c2].insn.flags & 15]);
                uint32_t selected;
                if (onfalse) {
                    selected = vir::VIR_OP_OR;
                } else {
                    selected = vir::VIR_OP_AND;
                }
                n = virbuild_block_insn_append(e, b, selected,
                                               vir::VIR_TYPE_I32, 0, c1, c2, 0);
                if (n >= ncnt)
                    virbuild_fail(e, VIRBUILD_FAILURE(joined_conditions));
                V->insns[n].location = V->insns[t].location;
                cnt[n] = 1;
                V->insns[t].insn =
                    onfalse ? VCC_LITERAL(vir::Insn, vir::VIR_OP_BRIF,
                                          vir::VIR_TYPE_VOID, 0, n, O, X)
                            : VCC_LITERAL(vir::Insn, vir::VIR_OP_BRIF,
                                          vir::VIR_TYPE_VOID, 0, n, X, O);
                /* X is entered from b now; O's entry from S goes */
                V->predecessors[V->blocks[X].predecessor_first + ix] = b;
                for (uint32_t p = V->blocks[O].first_parameter; p;
                     p = V->insns[p].next)
                    if (V->insns[p].insn.b != VIRBUILD_BLOCK_NONE)
                        for (uint32_t k = is;
                             k + 1 < V->blocks[O].predecessor_count; k++)
                            V->extra[V->insns[p].insn.b + k] =
                                V->extra[V->insns[p].insn.b + k + 1];
                for (uint32_t k = is; k + 1 < V->blocks[O].predecessor_count;
                     k++)
                    V->predecessors[V->blocks[O].predecessor_first + k] =
                        V->predecessors[V->blocks[O].predecessor_first + k + 1];
                V->blocks[O].predecessor_count--;
                V->blocks[S].is_reachable = 0;
                any = again = true;
                break;
            }
        }
    }
    if (any) {
        uint32_t m = 0;

        for (auto entry : V->block_order_range())
            if (V->blocks[entry].is_reachable)
                V->block_order[m++] = entry;
        V->block_order_count = m;
    }
    return any;
}
