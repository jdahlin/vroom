/* If-conversion of diamonds and triangles into selects. */
#include <array>
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "common/span.h"

/*
 * If-conversion, as LLVM's SimplifyCFG folds a two-entry phi: b ends in brif c, T, F
 * where the arms hold nothing (or at most two cheap instructions without effects
 * each, which move up into b) and meet in J (a diamond: both arms empty blocks of b's
 * alone; a triangle: one arm, the other edge goes to J itself) and J's parameters
 * differ between the two entries in at most eight values. Each becomes select c, t, f
 * at the end of b (its operands are defined in b or above it now), b jumps to
 * J and the arms go. The selects share the original condition.
 */
/* A branch arm often reloads the value its condition just read. Reuse only exact
 * expressions and loads with no intervening write/call; no speculative memory access. */
static bool virbuild_expression_is_same(virbuild_context *V, uint32_t a,
                                        uint32_t b, uint32_t *budget)
{
    a = virbuild_value_resolve(V, a), b = virbuild_value_resolve(V, b);
    if (a == b)
        return true;
    if (!*budget)
        return false;
    --*budget;
    vir::Insn x = V->insns[a].insn, y = V->insns[b].insn;
    if (x.op != y.op || x.type != y.type || x.flags != y.flags ||
        !(vir::opcode_info(x.op).effects & vir::VIR_EFFECT_P) ||
        x.op == vir::Op::Bparam || x.op == vir::Op::Param)
        return false;
    uint32_t u[3] = {x.a, x.b, x.c}, v[3] = {y.a, y.b, y.c};
    for (int k = 0; k < 3; k++) {
        if (virbuild_operand_kind_is_value(
                vir::opcode_info(x.op).operand_kinds[k])) {
            if (!virbuild_expression_is_same(V, u[static_cast<size_t>(k)], v[k],
                                             budget))
                return false;
        } else if (u[static_cast<size_t>(k)] != v[k])
            return false;
    }
    return true;
}
static void virbuild_arm_values_reuse(virbuild_context *V, uint32_t a,
                                      uint32_t b)
{
    if (a == b || V->blocks[a].predecessor_count != 1 ||
        V->predecessors[V->blocks[a].predecessor_first] != b)
        return;
    uint32_t nb = 0, na = 0;
    for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next)
        if (++nb > 64)
            return;
    for (uint32_t q = V->blocks[a].first_insn; q; q = V->insns[q].next)
        if (++na > 16)
            return;
    bool changed = false;
    for (uint32_t q = V->blocks[a].first_insn; q; q = V->insns[q].next) {
        if (virbuild_value_resolve(V, q) != q)
            continue;
        vir::Insn in = V->insns[q].insn;
        bool load =
            in.op == vir::Op::Load && !(in.flags & vir::VIR_INSN_FLAG_VOL);
        if ((vir::opcode_info(in.op).effects &
             (vir::VIR_EFFECT_W | vir::VIR_EFFECT_C | vir::VIR_EFFECT_A)) ||
            (in.op == vir::Op::Load && (in.flags & vir::VIR_INSN_FLAG_VOL)))
            changed = true;
        if (!(vir::opcode_info(in.op).effects & vir::VIR_EFFECT_P) &&
            (!load || changed))
            continue;
        uint32_t found = 0;
        for (uint32_t p = V->blocks[b].first_insn; p; p = V->insns[p].next) {
            if (virbuild_value_resolve(V, p) != p)
                continue;
            vir::Insn x = V->insns[p].insn;
            if (load &&
                ((vir::opcode_info(x.op).effects &
                  (vir::VIR_EFFECT_W | vir::VIR_EFFECT_C |
                   vir::VIR_EFFECT_A)) ||
                 (x.op == vir::Op::Load && (x.flags & vir::VIR_INSN_FLAG_VOL))))
                found = 0;
            uint32_t budget = 128;
            if (load ? x.op == vir::Op::Load && x.type == in.type &&
                           x.flags == in.flags && x.b == in.b &&
                           virbuild_expression_is_same(V, in.a, x.a, &budget)
                     : virbuild_expression_is_same(V, q, p, &budget))
                found = p;
        }
        if (found)
            V->forward[q] = found;
    }
}

VPRIV bool virbuild_arm_is_hoistable(virbuild_context *V, uint32_t a,
                                     uint32_t b, uint32_t cond, uint32_t *n)
{
    const virbuild_preir_block *k = &V->blocks[a];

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

/* arm a's instructions into b, before b's last instruction when that is the condition
 * (the select stays next to its compare) */
static void virbuild_arm_hoist(virbuild_context *V, uint32_t a, uint32_t b,
                               uint32_t cond)
{
    virbuild_preir_block *k = &V->blocks[b];
    uint32_t prev = 0, last = 0, nx;

    if (k->last_insn == cond) {
        /* a joined condition (virbuild_conditions_merge: compare, compare, and/or ...) ends b: before all of it,
		 * when it is b's last instructions and the arm reads none of them */
        std::array<uint32_t, 16> m;
        uint32_t nm = 0;
        uint32_t v = cond;
        bool ok = true;

        last = cond;
        while (
            nm + 3 <= 16 && /* room for both members and the final compare */
            (V->insns[v].insn.op == vir::Op::And ||
             V->insns[v].insn.op == vir::Op::Or) &&
            V->insns[v].insn.type == vir::Type::I32 && V->insns[v].block == b &&
            V->insns[virbuild_value_resolve(V, V->insns[v].insn.b)].insn.op ==
                vir::Op::Icmp) {
            m[nm++] = v,
            m[nm++] = virbuild_value_resolve(V, V->insns[v].insn.b);
            v = virbuild_value_resolve(V, V->insns[v].insn.a);
        }
        if (nm && V->insns[v].insn.op == vir::Op::Icmp &&
            V->insns[v].block == b) {
            uint32_t q, left = nm + 1;

            m[nm++] = v;
            for (q = v; q && left; q = V->insns[q].next,
                left--) { /* v ... cond: exactly the members, in a row */
                bool in = false;

                for (auto entry : common::vspan(m.data(), nm))
                    in |= entry == q;
                if (!in)
                    break;
            }
            ok = !q && !left;
            for (q = V->blocks[a].first_insn; q && ok; q = V->insns[q].next)
                for (auto entry : common::vspan(m.data(), nm))
                    if (virbuild_value_resolve(V, V->insns[q].insn.a) ==
                            entry ||
                        virbuild_value_resolve(V, V->insns[q].insn.b) == entry)
                        ok = false;
            if (ok)
                last = v;
        }
        for (uint32_t q = k->first_insn; q != last; q = V->insns[q].next)
            prev = q;
    } else {
        prev = k->last_insn;
    }
    for (uint32_t q = V->blocks[a].first_insn; q; q = nx) {
        nx = V->insns[q].next;
        if (virbuild_value_resolve(V, q) != q ||
            virbuild_promote_store_is_dead(V, q) ||
            V->insns[q].insn.op == vir::Op::Memset)
            continue;
        V->insns[q].block = b;
        V->insns[q].next = last;
        if (prev)
            V->insns[prev].next = q;
        else
            k->first_insn = q;
        prev = q;
    }
    if (!last)
        k->last_insn = prev;
    V->blocks[a].first_insn = V->blocks[a].last_insn = 0;
}

VPRIV bool virbuild_if_convert(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    bool any = false;

    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i], t = V->blocks[b].terminator, T, F, J,
                 it, jf, nsel = 0, cond, nt, nf;
        bool et, ef;
        std::array<uint32_t, 8> sels;
        std::array<uint32_t, 8> tv;
        std::array<uint32_t, 8> fv;
        bool badsel = false;

        if (!t || V->insns[t].insn.op != vir::Op::Brif)
            continue;
        T = V->insns[t].insn.b, F = V->insns[t].insn.c;
        if (T == F)
            continue;
        cond = virbuild_value_resolve(V, V->insns[t].insn.a);
        nt = nf = 0;
        virbuild_arm_values_reuse(V, T, b);
        virbuild_arm_values_reuse(V, F, b);
        et = virbuild_arm_is_hoistable(V, T, b, cond, &nt),
        ef = virbuild_arm_is_hoistable(V, F, b, cond, &nf);
        if (et && ef &&
            V->insns[V->blocks[T].terminator].insn.a ==
                V->insns[V->blocks[F].terminator].insn.a)
            J = V->insns[V->blocks[T].terminator].insn.a;
        else if (et && V->insns[V->blocks[T].terminator].insn.a == F)
            J = F, ef = false;
        else if (ef && V->insns[V->blocks[F].terminator].insn.a == T)
            J = T, et = false;
        else
            continue;
        if (J == b || (et && ef && (J == T || J == F)))
            continue;
        it = virbuild_block_predecessor_index(V, J, et ? T : b),
        jf = virbuild_block_predecessor_index(V, J, ef ? F : b);
        if (it == VIRBUILD_BLOCK_NONE || jf == VIRBUILD_BLOCK_NONE || it == jf)
            continue;
        for (uint32_t p = V->blocks[J].first_parameter; p;
             p = V->insns[p].next) {
            uint32_t a, c;

            if (V->forward[p] != p)
                continue;
            a = virbuild_value_resolve(V, V->extra[V->insns[p].insn.b + it]),
            c = virbuild_value_resolve(V, V->extra[V->insns[p].insn.b + jf]);
            if (a == c)
                continue;
            /* (no select of a 256- or 512-bit value: VIR has none, and a
			 * lowering would move 16 bytes of it) */
            if (nsel == 8 || V->insns[p].insn.type == vir::Type::Void ||
                V->insns[p].insn.type == vir::Type::Multi ||
                vir::type_size(V->insns[p].insn.type) > 16 || a == p ||
                c == p) {
                badsel = true;
                break;
            }
            sels[nsel] = p, tv[nsel] = a, fv[nsel++] = c;
        }
        /* Values that each either keep a block parameter or replace it (a maximum, and its
		 * index, in a search loop) stay a branch: as selects every round waits for the one
		 * before, and such a branch is mostly not taken.  TSVC s314-s316, s3110: three to
		 * nine times slower as selects; sqlite's speedtest1 is the same either way.  Measured on
		 * arm64 only: x86-64 keeps the selects, which its vectorizer takes as ordered
		 * reductions (bench/vcc-vir-x86.py requires that of maxval, maxindex, lastnegative). */
        if (!badsel && nsel && !CODEGEN_IS_X64(e->compile_context)) {
            bool all = true;

            for (uint32_t k = 0; k < nsel; k++)
                all &= V->insns[tv[k]].insn.op == vir::Op::Bparam ||
                       V->insns[fv[k]].insn.op == vir::Op::Bparam;
            badsel = all;
        }
        if (badsel)
            continue;
        if (!nsel &&
            (et ? nt : 0) +
                (ef ? nf
                    : 0)) /* (nothing to select: the arms' work is dead or shared; leave it) */
            continue;
        if (et)
            virbuild_arm_hoist(V, T, b, cond);
        if (ef)
            virbuild_arm_hoist(V, F, b, cond);
        for (uint32_t k = 0; k < nsel; k++) {
            vir::Type type = V->insns[sels[k]].insn.type;
            uint32_t s;
            int64_t yes, no;

            /* a choice of 1 and 0 is the condition compared with zero (the
			 * condition itself when it is 0 or 1), not a select */
            if (type == vir::Type::I32 &&
                V->insns[cond].insn.type == vir::Type::I32 &&
                virbuild_value_integer_constant(
                    V, virbuild_value_resolve(V, tv[k]), &yes) &&
                virbuild_value_integer_constant(
                    V, virbuild_value_resolve(V, fv[k]), &no) &&
                (yes | no) == 1 && !(yes & no)) {
                if (yes && virbuild_value_is_boolean(V, cond, 4)) {
                    V->extra[V->insns[sels[k]].insn.b + it] = cond;
                    continue;
                }
                s = virbuild_block_insn_append(
                    e, b, vir::Op::Icmp, vir::Type::I32,
                    static_cast<uint32_t>(yes != 0), cond,
                    virbuild_constant_integer(e, vir::Type::I32, 0), 0);
            } else {
                s = virbuild_block_insn_append(e, b, vir::Op::Select, type, 0,
                                               cond, tv[k], fv[k]);
            }
            V->insns[s].location = V->insns[t].location;
            V->extra[V->insns[sels[k]].insn.b + it] = s;
        }

        /* J's entry `it` is b's now; entry jf goes */
        V->predecessors[V->blocks[J].predecessor_first + it] = b;
        for (uint32_t p = V->blocks[J].first_parameter; p; p = V->insns[p].next)
            if (V->insns[p].insn.b != VIRBUILD_BLOCK_NONE)
                for (uint32_t k = jf; k + 1 < V->blocks[J].predecessor_count;
                     k++)
                    V->extra[V->insns[p].insn.b + k] =
                        V->extra[V->insns[p].insn.b + k + 1];
        for (uint32_t k = jf; k + 1 < V->blocks[J].predecessor_count; k++)
            V->predecessors[V->blocks[J].predecessor_first + k] =
                V->predecessors[V->blocks[J].predecessor_first + k + 1];
        V->blocks[J].predecessor_count--;
        V->insns[t].insn =
            VCC_LITERAL(vir::Insn, vir::Op::Br, vir::Type::Void, 0, J, 0, 0);
        if (et)
            V->blocks[T].is_reachable = 0;
        if (ef)
            V->blocks[F].is_reachable = 0;
        any = true;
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
