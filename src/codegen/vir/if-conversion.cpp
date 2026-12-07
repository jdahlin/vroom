/* The arm test of the pre-IR's if-conversion, for condition-merge. */
#include <array>
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "common/span.h"

/*
 * The arm test condition-merge shares with if-conversion, which is on VIR now
 * (vir/pass/if-conversion.cpp); this file goes when condition-merge does.
 */
VPRIV bool virbuild_arm_is_hoistable(VirbuildContext *V, uint32_t a, uint32_t b,
                                     uint32_t cond, uint32_t *n)
{
    const VirbuildPreirBlock *k = &V->blocks[a];

    if (a == b || !k->terminator ||
        V->insns[k->terminator].insn.op != vir::Op::Br ||
        k->predecessor_count != 1 || V->predecessors[k->predecessor_first] != b)
        return false;
    for (uint32_t p = k->first_parameter; p; p = V->insns[p].next)
        if (V->forward[p] == p)
            return false;
    for (uint32_t q = k->first_insn; q; q = V->insns[q].next) {
        vir::Op op = V->insns[q].insn.op;

        if (virbuild_value_resolve(V, q) != q ||
            virbuild_promote_store_is_dead(V, q) ||
            (op == vir::Op::Memset &&
             (V->insns[q].insn.flags & VIRBUILD_MEMSET_LIFETIME_FLAG)))
            continue;
        /* cheap and without effects: computed whichever way the branch went (at most 2) */
        if ((op != vir::Op::Add && op != vir::Op::Sub && op != vir::Op::And &&
             op != vir::Op::Or && op != vir::Op::Xor && op != vir::Op::Shl &&
             op != vir::Op::Lshr && op != vir::Op::Ashr && op != vir::Op::Ext &&
             op != vir::Op::Trunc && op != vir::Op::I2p && op != vir::Op::P2i &&
             op != vir::Op::Ptradd) ||
            virbuild_value_resolve(V, V->insns[q].insn.a) == cond ||
            virbuild_value_resolve(V, V->insns[q].insn.b) == cond || ++*n > 2)
            return false; /* (resolved: virbuild_arm_values_reuse may have made an operand cond, and the hoist puts the arm before cond) */
    }
    return true;
}
