/*
 * liveness.cpp: sweep 5, backward: what is live where, each value's next uses, the loops it is live around, whether
 * it crosses a call, and the registers that instructions want (SPEC-vir.md 15.5).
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

/* v's definition dominates block b, or either is unreachable: only then can v be live at b's
 * end (strict SSA: a path from the entry to b and on to a use would miss the definition) */
static bool alloc_definition_dominates(vir::Allocator *a, uint32_t v,
                                       uint32_t b)
{
    const vir::Function *f = a->function;
    uint32_t d = vir::alloc_value_block(a, v);

    return d == vir::BLOCK_NONE ||
           f->blocks[d].immediate_dominator == vir::BLOCK_NONE ||
           f->blocks[b].immediate_dominator == vir::BLOCK_NONE ||
           vir::block_dominates(f, d, b);
}

/* v (whose live range ends at e) lives across a call: after one, by the live sets; a value
 * live round a loop when a call is in it (alloc_liveness_sweep); in linear mode by the order of
 * instructions (a call before e) */
static uint8_t alloc_crosses_call(const vir::Allocator *a, uint32_t v,
                                  uint32_t lastcall, bool callloop, uint32_t e)
{
    if (!a->linear)
        return (ax.vfl[v] & vir::VirAllocFlagLiveAfterCall
                    ? vir::VirAllocFlagCrossesCall
                    : 0) |
               (ax.vfl[v] & vir::VirAllocFlagLiveAfterLoopCall
                    ? vir::VirAllocFlagCrossesLoop
                    : 0);
    if (lastcall && lastcall < e) {
        return static_cast<uint8_t>(
            vir::VirAllocFlagCrossesCall |
            (callloop ? vir::VirAllocFlagCrossesLoop : 0));
    }
    return 0;
}

/* a use of v in block b, counted in the byte of b's loop depth (eff, at most 3), and in the
   same byte of the upper half when b runs on every round of its loop */
static inline void alloc_use_count(vir::Allocator *a, uint32_t v, uint32_t b)
{
    uint32_t s = std::min<uint32_t>(ax.eff[b] & 0x7f, 3) * 8;

    if (((ax.uw[v] >> s) & 0xff) != 0xff)
        ax.uw[v] += 1ull << s;
    if ((ax.eff[b] & 0x80) && ((ax.uw[v] >> (s + 32)) & 0xff) != 0xff)
        ax.uw[v] += 1ull << (s + 32);
}

/* eff[b]: the depth of the innermost loop (a range of blocks) in which b reaches the head
   without leaving the range, 0 if none (a block that only leaves the loop, an error exit placed
   inside its range, runs once, not on each round), and bit 7 when b dominates every back
   edge of that loop (it runs on each round).  The loops go innermost first, each by a walk
   backwards from its head over the blocks no inner loop owns.  Reaching a block an inner loop
   owns, all that loop's blocks reach the head (its own head does), so the walk goes on from
   the inner head's predecessors alone, once per inner loop; unless an edge from outside enters
   the inner loop's range other than at its head: then its blocks are walked one by one.
   The work list and marks are lin_off and lin_n, which sweep 5 sets afterwards. */
void alloc_loop_depths(vir::Allocator *a)
{
    const vir::Function *f = a->function;
    const vir::Loops *lp = a->loops;
    constexpr uint32_t irregular = UINT32_MAX;

    memset(ax.eff, 0, f->block_count);
    memset(ax.lin_n, 0, static_cast<size_t>(f->block_count) * 4);
    memset(ax.loop_walk, 0, static_cast<size_t>(lp->count) * 4);
    for (uint32_t s = 0; s < f->block_count; s++) {
        const vir::Block *k = &f->blocks[s];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            for (uint32_t x = lp->inner[s]; x != vir::BLOCK_NONE;
                 x = lp->loops[x].parent) {
                if (p >= lp->loops[x].head && p <= lp->loops[x].end)
                    break;
                if (s != lp->loops[x].head)
                    ax.loop_walk[x] = irregular;
            }
        }
    }
    for (uint32_t l = lp->count; l-- > 0;) {
        uint32_t h = lp->loops[l].head, e = lp->loops[l].end, n = 0, dep = 0,
                 nl = 0;
        std::array<uint32_t, 8> latch;
        bool few = true;

        dep = lp->loops[l].depth;
        for (uint32_t j = 0; j < f->blocks[h].predecessor_count; j++) {
            uint32_t q = f->extra[f->blocks[h].predecessor_first + j];

            if (q >= h && q <= e) {
                if (nl < 8)
                    latch[nl++] = q;
                else
                    few = false;
            }
        }
        ax.lin_off[n++] = h;
        ax.lin_n[h] = l + 1;
        while (n) {
            uint32_t b = ax.lin_off[--n];
            uint32_t from = b;

            if (!ax.eff[b]) {
                bool every = few;

                for (uint32_t j = 0; j < nl; j++)
                    every = every && vir::block_dominates(f, b, latch[j]);
                ax.eff[b] = static_cast<uint8_t>(std::min<uint32_t>(dep, 127) |
                                                 0x80 * every);
                ax.loop_of[b] = l;
            } else if (uint32_t owner = ax.loop_of[b];
                       ax.loop_walk[owner] != irregular) {
                /* an inner loop's block: its loop goes on from its head, once */
                if (ax.loop_walk[owner] == l + 1)
                    continue;
                ax.loop_walk[owner] = l + 1;
                from = lp->loops[owner].head;
            }
            const vir::Block *k = &f->blocks[from];

            for (uint32_t j = 0; j < k->predecessor_count; j++) {
                uint32_t q = f->extra[k->predecessor_first + j];

                if (q >= h && q <= e && ax.lin_n[q] != l + 1) {
                    ax.lin_n[q] = l + 1;
                    ax.lin_off[n++] = q;
                }
            }
        }
    }
}

/* operand j of an instruction with constraint x is the integer constant v, and may be an immediate */
static bool alloc_operand_is_immediate(const vir::Function *f,
                                       const vir::RegisterConstraint &x,
                                       uint32_t v, uint32_t j)
{
    if (!vir::alloc_value_is_constant(f, v) ||
        f->insns[v].op != vir::Op::Iconst ||
        (j < x.operand_count && x.operands[j] != vir::VirRegisterNone))
        return false;
    return (j < 32 && (x.mem >> j & 1)) ||
           (j >= x.operand_count &&
            (x.flags & vir::VirConstraintFlagRestMemory));
}

/* the registers of class c that an instruction with constraint x writes or wants an operand in */
static uint64_t alloc_constraint_registers(const vir::RegisterConstraint &x,
                                           uint32_t c)
{
    uint64_t o = x.clobbered[c] | x.edge_clobbered[c];

    for (uint32_t k = 0; k < x.operand_count; k++)
        if (x.operands[k] != vir::VirRegisterNone &&
            vir::register_class_of(x.operands[k]) == c)
            o |= 1ull << vir::register_number(x.operands[k]);
    if (x.result != vir::VirRegisterNone &&
        vir::register_class_of(x.result) == c)
        o |= 1ull << vir::register_number(x.result);
    return o;
}

/* v alone needs register r in the rounds of loop l, which make no call: it may stay there */
bool alloc_loop_leaves_register(const vir::Allocator *a, uint32_t l, uint32_t v,
                                uint32_t r)
{
    const LoopSoleOperand &sole = ax.loop_sole[l];

    return v && sole.value == v && sole.reg == r && !sole.shared &&
           !ax.lcall[l];
}

/* an instruction of loop l with the constraint x and the operands a->operands; `before`: what
   the loop's instructions met so far need */
static void alloc_loop_sole_note(vir::Allocator *a, uint32_t l,
                                 const vir::RegisterConstraint &x,
                                 const std::array<uint64_t, 2> &before)
{
    LoopSoleOperand &sole = ax.loop_sole[l];

    for (uint32_t j = 0; j < x.operand_count; j++) {
        const uint32_t r = x.operands[j];

        if (r == vir::VirRegisterNone)
            continue;
        if (!sole.value && !sole.shared) {
            sole = {.value = a->operands[j],
                    .reg = static_cast<uint8_t>(r),
                    .shared = (before[vir::register_class_of(r)] >>
                                   vir::register_number(r) &
                               1) != 0};
        } else if (sole.reg == r && sole.value != a->operands[j]) {
            sole.shared = true;
        }
    }
    const uint32_t c = vir::register_class_of(sole.reg);
    if (sole.value &&
        (x.result == sole.reg || ((x.clobbered[c] | x.edge_clobbered[c]) >>
                                      vir::register_number(sole.reg) &
                                  1)))
        sole.shared = true;
}

/* ... and what loop l, inside p, needs, before p's loop_fixed has it */
static void alloc_loop_sole_join(vir::Allocator *a, uint32_t p, uint32_t l)
{
    const LoopSoleOperand &inner = ax.loop_sole[l];
    LoopSoleOperand &outer = ax.loop_sole[p];
    auto needs = [&](uint32_t loop, uint32_t r) {
        return (ax.loop_fixed[2 * static_cast<size_t>(loop) +
                              vir::register_class_of(r)] >>
                    vir::register_number(r) &
                1) != 0;
    };

    if (outer.value) {
        if (needs(l, outer.reg) && (inner.value != outer.value ||
                                    inner.reg != outer.reg || inner.shared))
            outer.shared = true;
    } else if (inner.value) {
        outer = inner;
        outer.shared = inner.shared || needs(p, inner.reg);
    }
}

/* v is what the back edge of a loop deeper than l passes to its header: its register is that
   parameter's, whatever l wants (a loop's last value that is returned: a copy on the way out is
   made once, one on the back edge each round) */
static bool alloc_goes_round_deeper(const vir::Allocator *a, uint32_t v,
                                    uint32_t l)
{
    const vir::Function *f = a->function;
    const uint32_t q = ax.hint[v];

    if (!q || (q & VIR_ALLOC_HINT_REGISTER) ||
        f->insns[q].op != vir::Op::Bparam)
        return false;
    const uint32_t header = vir::alloc_value_block(a, q);
    if (header == vir::BLOCK_NONE || header > vir::alloc_value_block(a, v))
        return false;
    const uint32_t inner = a->loops->inner[header];
    if (inner == vir::BLOCK_NONE || a->loops->loops[inner].head != header)
        return false;
    return l == vir::BLOCK_NONE ||
           a->loops->loops[inner].depth > a->loops->loops[l].depth;
}

/* block b runs on a quarter of loop l's rounds or more: a value in its slot is worth a register for the
   loop though a rarer block needs that register for something else, and then reads the slot */
bool alloc_runs_often(const vir::Allocator *a, uint32_t b, uint32_t l)
{
    return a->frequency[b] >= a->frequency[a->loops->loops[l].head] / 4;
}

bool alloc_liveness_sweep(vir::Allocator *a)
{
    vir::Function *f = a->function;
    const vir::Loops *lp = a->loops;
    uint32_t nb = f->block_count;
    uint32_t wn = 0;
    std::array<uint32_t, 2> cnt = {0, 0};
    uint32_t lastcall = 0;
    uint32_t calls_from = vir::BLOCK_NONE; /* the last block with a call */
    bool callloop = false;

    memset(ax.nu, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.lend, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.uw, 0, static_cast<size_t>(f->insn_count) * 8);
    memset(ax.rhead, 0xff, static_cast<size_t>(f->insn_count) * 4);
    ax.nrng = 0;
    memset(ax.endp, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.hint, 0, static_cast<size_t>(f->insn_count) * 4);
    memset(ax.vfl, 0, f->insn_count);
    memset(ax.maxp, 0, static_cast<size_t>(lp->count) * 8);
    memset(ax.often_live, 0, static_cast<size_t>(lp->count) * 8);
    memset(ax.lcall, 0, lp->count);
    memset(a->loop_calls, 0, lp->count * sizeof(uint64_t));
    memset(ax.loop_fixed, 0, static_cast<size_t>(lp->count) * 16);
    memset(ax.loop_homes, 0, static_cast<size_t>(lp->count) * 16);
    memset(ax.loop_sole, 0, lp->count * sizeof(LoopSoleOperand));
    a->operation_fixed = {0, 0};
    a->stack_count = a->operand_stack_count = 0;
    a->pool_count = 0;
    ax.wgen++;
    for (uint32_t b = nb; b-- > 0;) {
        const vir::Block *k = &f->blocks[b];
        uint32_t li = lp->inner[b];
        bool cold = k->flags & vir::VirBlockFlagCold;
        const bool often = li != vir::BLOCK_NONE && alloc_runs_often(a, b, li);

        if (!a->linear) {
            wn = cnt[0] = cnt[1] = 0;
            ax.wgen++;
            for (uint32_t s = ax.soff[b]; s < ax.soff[b + 1]; s++) {
                uint32_t t = ax.succ[s];

                if (t <= b)
                    continue;
                for (uint32_t j = 0; j < ax.lin_n[t]; j++) {
                    uint32_t v = ax.pool[ax.lin_off[t] + j];

                    if (!vir::alloc_web_has_member(a, wn, v)) {
                        ax.wi[v] = wn;
                        ax.wd[wn++] = v;
                        cnt[vir::alloc_value_class(f, v)]++;
                        vir::alloc_web_member_enter(a, v);
                    }
                }
                /* an edge into a loop: the values live around the loop are live at t without
				 * being in its W when they are used only past a back edge (into the middle of
				 * a loop, or at its head when the loop is irreducible); they are the W of its
				 * back-edge targets, defined before t (and dominating b: live at b at all) */
                uint32_t lo = vir::BLOCK_NONE;

                for (uint32_t l = lp->inner[t];
                     l != vir::BLOCK_NONE && lp->loops[l].head > b;
                     l = lp->loops[l].parent)
                    lo = l;
                if (lo != vir::BLOCK_NONE)
                    for (uint32_t x = lp->loops[lo].head;
                         x <= lp->loops[lo].end; x++) {
                        if (!ax.tend[x])
                            continue;
                        for (uint32_t j = 0; j < ax.lin_n[x]; j++) {
                            uint32_t v = ax.pool[ax.lin_off[x] + j];

                            if (v < f->blocks[t].first &&
                                !vir::alloc_web_has_member(a, wn, v) &&
                                vir::alloc_definition_dominates(a, v, b)) {
                                ax.wi[v] = wn;
                                ax.wd[wn++] = v;
                                cnt[vir::alloc_value_class(f, v)]++;
                                vir::alloc_web_member_enter(a, v);
                            }
                        }
                    }
            }
        }
        for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
            const vir::Insn *in = &f->insns[i];
            uint32_t n = 0;

            if (in->op == vir::Op::Bparam)
                break;
            vir::RegisterConstraint fx = vir::alloc_fixed_registers(a, i);
            if (in->type != vir::Type::Void &&
                in->type != vir::Type::Multi) { /* the definition */
                uint32_t e = ax.endp[i] > ax.lend[i] ? ax.endp[i] : ax.lend[i];

                if (vir::alloc_web_has_member(a, wn, i)) {
                    uint32_t x = ax.wd[--wn];

                    ax.wd[ax.wi[i]] = x;
                    ax.wi[x] = ax.wi[i];
                    cnt[vir::alloc_value_class(f, i)]--;
                    vir::alloc_web_member_leave(a, i, wn);
                }
                ax.endp[i] = e;
                ax.vfl[i] |= alloc_crosses_call(a, i, lastcall, callloop, e);
                if (!ax.nu[i] && !ax.lend[i])
                    ax.vfl[i] |= vir::VirAllocFlagDead;
                if ((fx.flags & vir::VirConstraintFlagTied) && ax.hint[i] &&
                    in->a && !vir::alloc_value_is_constant(f, in->a) &&
                    !ax.hint[in->a])
                    ax.hint[in->a] = ax.hint[i];
                if ((fx.flags & vir::VirConstraintFlagOverChoice) && ax.hint[i])
                    for (const uint32_t choice : {in->b, in->c})
                        if (!vir::alloc_value_is_constant(f, choice) &&
                            !ax.hint[choice])
                            ax.hint[choice] = ax.hint[i];
                if (fx.result != vir::VirRegisterNone && !ax.hint[i])
                    ax.hint[i] = VIR_ALLOC_HINT_REGISTER | fx.result;
            }
            if (vir::op_is_call(in->op) && !cold) {
                lastcall = i;
                callloop = li != vir::BLOCK_NONE;
                if (callloop && calls_from != b) {
                    /* on five of eight rounds, in this block or in one of several.  A rarer call (a
                       refill of a buffer, an error path) leaves the loop's values in registers,
                       caller-saved ones too, spilled around that call only (lcall) */
                    calls_from = b;
                    a->loop_calls[li] += a->frequency[b];
                    if (a->loop_calls[li] / 5 >=
                        a->frequency[lp->loops[li].head] / 8)
                        ax.lcall[li] = 1;
                }
                if (!a->linear) /* the values live after it (W, before its operands join) */
                    for (uint32_t j = 0; j < wn; j++)
                        ax.vfl[ax.wd[j]] |=
                            vir::VirAllocFlagLiveAfterCall |
                            (callloop ? vir::VirAllocFlagLiveAfterLoopCall : 0);
            }
            const bool fixed_in_loop =
                li != vir::BLOCK_NONE && !cold && !vir::op_is_call(in->op) &&
                in->op != vir::Op::Ret && !fix_is_clear(&fx);
            std::array<uint64_t, 2> fixed_before = {0, 0};
            if (fixed_in_loop) {
                uint64_t *fixed = &ax.loop_fixed[2 * static_cast<size_t>(li)];

                fixed_before = {fixed[0], fixed[1]};
                for (uint32_t c = 0; c < 2; c++)
                    fixed[c] |= alloc_constraint_registers(fx, c);
            }
            /* (a return between a loop's blocks is not a part of its rounds) */
            uint32_t round = li;
            if (in->op == vir::Op::Ret)
                round = vir::BLOCK_NONE;
            n = vir::alloc_insn_operands(a, i);
            if (a->failed)
                return false;
            if (fixed_in_loop)
                alloc_loop_sole_note(a, li, fx, fixed_before);
            /* sweep 6 takes them from here, in the opposite order of instructions */
            memcpy(&ax.ostk[a->operand_stack_count], a->operands.data(),
                   static_cast<size_t>(n) * 4);
            a->operand_stack_count += n;
            ax.nop[i] = static_cast<uint16_t>(n);
            for (uint32_t j = n; j-- > 0;) {
                uint32_t v = a->operands[j];

                /* (an immediate: nothing to keep a register for, `(1 << n) - 1`) */
                if (alloc_operand_is_immediate(f, fx, v, j)) {
                    ax.stk[a->stack_count++] = ax.nu[v];
                    continue;
                }
                if (!cold)
                    vir::alloc_use_count(a, v, b);
                if (vir::alloc_value_is_constant(f, v)) {
                    ax.stk[a->stack_count++] = ax.nu[v];
                    ax.nu[v] = i;
                    continue;
                }
                bool live = vir::alloc_web_has_member(a, wn, v);

                ax.stk[a->stack_count++] =
                    ax.nu[v] | (live ? 0 : VIR_ALLOC_KILL);
                if (!ax.nu[v])
                    ax.endp[v] = i;
                ax.nu[v] = i;
                if (!live) {
                    ax.wi[v] = wn;
                    ax.wd[wn++] = v;
                    cnt[vir::alloc_value_class(f, v)]++;
                    vir::alloc_web_member_enter(a, v);
                }
                if (j < fx.operand_count &&
                    fx.operands[j] != vir::VirRegisterNone &&
                    !vir::op_is_call(in->op) && in->op != vir::Op::Ret &&
                    in->op != vir::Op::Br)
                    a->operation_fixed[vir::register_class_of(
                        fx.operands[j])] |=
                        1ull << vir::register_number(fx.operands[j]);
                /* (a value that lives on is copied to a fixed register and stays where it is:
                   it keeps what a later instruction wants, as the loop parameter its result
                   goes to, Shootout/random.  A loop parameter whose next value is made of it has
                   itself for a hint: it wants nothing else) */
                if (j < fx.operand_count &&
                    fx.operands[j] != vir::VirRegisterNone &&
                    (!live || (!vir::op_is_call(in->op) &&
                               (!ax.hint[v] || ax.hint[v] == v))) &&
                    !alloc_goes_round_deeper(a, v, round))
                    ax.hint[v] = VIR_ALLOC_HINT_REGISTER | fx.operands[j];
                else if (in->op == vir::Op::Br &&
                         j < f->blocks[in->a].parameter_count &&
                         !alloc_goes_round_deeper(a, v, round))
                    ax.hint[v] = f->blocks[in->a].first + j;
            }
            if (li != vir::BLOCK_NONE) {
                uint32_t *m = &ax.maxp[2 * li];

                common::keep_max(m[0], cnt[0]);
                common::keep_max(m[1], cnt[1]);
                if (often) {
                    uint32_t *live = &ax.often_live[2 * li];

                    common::keep_max(live[0], cnt[0]);
                    common::keep_max(live[1], cnt[1]);
                }
            }
        }
        for (uint32_t j = k->parameter_count;
             j-- > 0;) { /* block parameters: definitions at the top */
            uint32_t q = k->first + j,
                     e = ax.endp[q] > ax.lend[q] ? ax.endp[q] : ax.lend[q];

            if (vir::alloc_web_has_member(a, wn, q)) {
                uint32_t x = ax.wd[--wn];

                ax.wd[ax.wi[q]] = x;
                ax.wi[x] = ax.wi[q];
                cnt[vir::alloc_value_class(f, q)]--;
                vir::alloc_web_member_leave(a, q, wn);
            }
            ax.endp[q] = e;
            ax.vfl[q] |= alloc_crosses_call(a, q, lastcall, callloop, e);
            if (!ax.nu[q] && !ax.lend[q])
                ax.vfl[q] |= vir::VirAllocFlagDead;
            else if (lastcall && lastcall <= vir::alloc_block_last(f, b) &&
                     (!ax.nu[q] || ax.nu[q] > lastcall))
                ax.vfl[q] |= vir::VirAllocFlagCallFirst;
        }
        /* a block entered with every value in its slot: one with no earlier predecessor */
        if (b && ax.bmark[b]) {
            for (uint32_t j = 0; j < wn; j++)
                ax.vfl[ax.wd[j]] |= vir::VirAllocFlagNeedsSlot;
        }
        if (!a->linear) {
            if (a->pool_count + static_cast<uint64_t>(wn) > a->pool_maximum)
                return false; /* the caller restarts in linear mode */
            ax.lin_off[b] = a->pool_count;
            ax.lin_n[b] = wn;
            memcpy(&ax.pool[a->pool_count], ax.wd, static_cast<size_t>(wn) * 4);
            a->pool_count += wn;
        }
        if (ax.tend
                [b]) { /* the target of a back edge (a loop header, or an entry of an irreducible one) */
            uint32_t h = ax.tbeg[b];
            /* a block of the loop that is entered with everything in slots (before b too: the
			 * values are live around the whole loop) holds them without having them in its W */
            uint8_t ns = ax.apre[ax.tendb[b] + 1] > ax.apre[ax.tbeg[b]]
                             ? vir::VirAllocFlagNeedsSlot
                             : 0;
            uint8_t nsi = ax.apre[ax.tendib[b] + 1] > ax.apre[ax.tbeg[b]]
                              ? vir::VirAllocFlagNeedsSlot
                              : 0;

            for (uint32_t j = 0; j < wn; j++) {
                uint32_t v = ax.wd[j];
                /* one whose definition does not dominate the loop's head (one defined in the
				 * loop): a path from the head to b passes the definition, so it is live only to
				 * the end of the back edges that reach b without passing the head */
                uint32_t d = vir::alloc_value_block(a, v);
                bool in = d != vir::BLOCK_NONE &&
                          f->blocks[h].immediate_dominator != vir::BLOCK_NONE &&
                          f->blocks[d].immediate_dominator != vir::BLOCK_NONE &&
                          (d == h || !vir::block_dominates(f, d, h));
                uint32_t e = 0;
                if (in) {
                    e = ax.tendi[b];
                } else {
                    e = ax.tend[b];
                }

                common::keep_max(ax.lend[v], e);
                ax.vfl[v] |= in ? nsi : ns;
                /* live around the loop, so across every call in it (lastcall is the first one from
                   here on).  One defined in the loop was there before this: both kinds of flag */
                if (lastcall && lastcall <= e)
                    ax.vfl[v] |= vir::VirAllocFlagLiveAfterCall |
                                 vir::VirAllocFlagLiveAfterLoopCall |
                                 (in ? vir::VirAllocFlagCrossesCall |
                                           vir::VirAllocFlagCrossesLoop
                                     : 0);
                if (ax.nrng < (1u << 27)) {
                    ax.rlo[ax.nrng] = f->blocks[ax.tbeg[b]].first;
                    ax.rhi[ax.nrng] = e;
                    ax.rloop[ax.nrng] = lp->inner[ax.tbeg[b]];
                    ax.rnext[ax.nrng] = ax.rhead[v];
                    ax.rhead[v] = ax.nrng++;
                } else {
                    a->failed = true;
                    snprintf(a->out->error_message,
                             sizeof(a->out->error_message),
                             "too many loop ranges");
                    return false;
                }
            }
        }
    }
    /* loop pressure includes the loops inside */
    for (uint32_t l = lp->count; l-- > 0;) {
        uint32_t p = lp->loops[l].parent;

        if (p != vir::BLOCK_NONE) {
            for (int c = 0; c < 2; c++)
                ax.maxp[2 * p + static_cast<uint32_t>(c)] =
                    std::max(ax.maxp[2 * l + static_cast<uint32_t>(c)],
                             ax.maxp[2 * p + static_cast<uint32_t>(c)]);
            if (alloc_runs_often(a, lp->loops[l].head, p))
                for (uint32_t c = 0; c < 2; c++)
                    common::keep_max(ax.often_live[2 * p + c],
                                     ax.often_live[2 * l + c]);
            a->loop_calls[p] += a->loop_calls[l];
            if (a->loop_calls[p] / 5 >= a->frequency[lp->loops[p].head] / 8)
                ax.lcall[p] = 1;
            alloc_loop_sole_join(a, p, l);
            for (size_t c = 0; c < 2; c++)
                ax.loop_fixed[2 * static_cast<size_t>(p) + c] |=
                    ax.loop_fixed[2 * static_cast<size_t>(l) + c];
        }
    }
    return true;
}

} // namespace vir
