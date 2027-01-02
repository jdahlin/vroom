/*
 * registers.cpp: which register a value takes, which one is given up for it, and the spill slot that value goes to
 * (SPEC-vir.md 15.6).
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

/* a new stamp for ax.estamp (never 0; the arrays are cleared on wrap-around) */
uint32_t alloc_stamp_next(vir::Allocator *a)
{
    if (!++ax.sgen) {
        memset(ax.estamp, 0, static_cast<size_t>(a->function->insn_count) * 4);
        ax.sgen = 1;
    }
    return ax.sgen;
}

void alloc_edit_add(vir::Allocator *a, uint32_t pos, uint32_t kind,
                    uint32_t dst, uint32_t src, uint32_t v)
{
    if (a->edit_count == edits_most)
        common::job_fail("function too large");
    vir::Edit *e = &ax.edit[a->edit_count++];

    e->pos = pos;
    e->kind = static_cast<uint8_t>(kind);
    e->dst = static_cast<uint8_t>(dst);
    e->src = static_cast<uint8_t>(src);
    e->dies = false;
    e->value = v;
    if (kind != vir::VirEditSwap && kind != vir::VirEditStore && dst < 128 &&
        (a->registers->callee[vir::register_class_of(dst)] >>
             vir::register_number(dst) &
         1))
        a->used_callee[vir::register_class_of(dst)] |=
            1ull << vir::register_number(
                dst); /* a register written only by an edit */
    switch (kind) {
    case vir::VirEditReload:
        a->out->statistics.reloads++;
        break;
    case vir::VirEditRematerialize:
        a->out->statistics.remats++;
        break;
    case vir::VirEditMove:
        a->out->statistics.moves++;
        break;
    case vir::VirEditSwap:
        a->out->statistics.swaps++;
        break;
    case vir::VirEditStore:
        a->out->statistics.stores++;
        break;
    }
}

static uint32_t alloc_definition_position(const vir::Function *f, uint32_t v)
{
    return v;
}

/* a spill slot for v: shared with an earlier occupant whose range ended before v's definition */
void alloc_spill_slot_assign(vir::Allocator *a, uint32_t v)
{
    vir::Function *f = a->function;
    uint32_t c = 0, s = vir::BLOCK_NONE;

    if (ax.slot[v] != vir::BLOCK_NONE || vir::alloc_value_is_constant(f, v))
        return;
    if (vir::type_size(f->insns[v].type) == 4) {
        c = 0;
    } else if (vir::type_size(f->insns[v].type) == 16) {
        c = 2;
    } else if (vir::type_size(f->insns[v].type) == 32) {
        c = 3;
    } else if (vir::type_size(f->insns[v].type) == 64) {
        c = 4;
    } else {
        c = 1;
    }
    if (a->options && a->options->private_spills) {
        s = a->spill_count++;
        ax.ssz[s] = static_cast<uint8_t>(4u << c);
        ax.slot[v] = s;
        a->out->statistics.spills++;
        return;
    }
    {
        uint32_t w = vir::alloc_web_is_valid(a, v);

        if (w !=
            VIR_ALLOC_NO_WEB) { /* one slot for the web, its own (outside the ring) */
            if (ax.wslot[w] == vir::BLOCK_NONE) {
                ax.wslot[w] = a->spill_count++;
                ax.ssz[ax.wslot[w]] = static_cast<uint8_t>(4u << c);
            }
            ax.slot[v] = ax.wslot[w];
            a->out->statistics.spills++;
            return;
        }
    }
    for (uint32_t j = 0; j < ax.nring[c]; j++) {
        uint32_t t = ax.ring[c][j];

        if (ax.send[t] < vir::alloc_definition_position(f, v)) {
            s = t;
            break;
        }
    }
    if (s == vir::BLOCK_NONE) {
        s = a->spill_count++;
        ax.ssz[s] = static_cast<uint8_t>(4u << c);
        ax.send[s] = 0;
        if (ax.nring[c] < 8) {
            ax.ring[c][ax.nring[c]++] = s;
        } else {
            ax.ring[c][ax.cring[c]] = s;
            ax.cring[c] = (ax.cring[c] + 1) & 7;
        }
    }
    common::keep_max(ax.send[s], ax.endp[v]);
    common::keep_max(ax.send[s], vir::alloc_definition_position(f, v));
    ax.slot[v] = s;
    a->out->statistics.spills++;
}

/* v leaves register r before instruction pos: into its slot, stored there now unless it is
 * already (VIR_ALLOC_NO_POSITION: at a block's entry, where the edges into it store it) */
void alloc_register_evict(vir::Allocator *a, uint32_t r, uint32_t pos)
{
    uint32_t v = ax.regval[r];

    if (v && ax.reg[v] == r && !vir::alloc_value_is_constant(a->function, v)) {
        vir::alloc_spill_slot_assign(a, v);
        if (pos != VIR_ALLOC_NO_POSITION && !vir::alloc_value_is_stored(a, v)) {
            vir::alloc_edit_add(a, pos, vir::VirEditStore, vir::VirRegisterNone,
                                r, v);
            vir::alloc_value_stored_mark(a, v);
        }
    }
    vir::alloc_register_clear(a, r);
}

/* the distance to v's next use from position p (15.6) */
static uint64_t alloc_next_use_distance(vir::Allocator *a, uint32_t v,
                                        uint32_t p)
{
    const vir::Loops *lp = a->loops;
    uint32_t n = ax.nu[v], l = a->current_loop;
    uint64_t d = 0;

    if (l != vir::BLOCK_NONE) {
        uint32_t le = ax.lendpos[l];

        if ((n == 0 || n > le) && ax.lastpos[v] != VIR_ALLOC_NO_POSITION &&
            ax.lastpos[v] >= ax.lhead[l] && ax.lend[v] >= le)
            return le - p;
    }
    if (!n)
        return VIR_ALLOC_FAR;
    if (n > p) {
        d = n - p;
    } else {
        d = 0;
    }
    for (; l != vir::BLOCK_NONE && ax.lendpos[l] < n; l = lp->loops[l].parent)
        d += 100000;
    return d;
}

/* v's uses at loop depth dep and deeper, a deeper level counting eight times; `every`: only
   those in blocks that run on each round of their loop.  One in a block that only leaves the
   loop (an error exit placed inside its range) is at the depth outside it. */
uint64_t alloc_loop_uses(const vir::Allocator *a, uint32_t v, uint32_t dep,
                         bool every)
{
    uint64_t u = 0, w = ax.uw[v];

    if (every)
        w >>= 32;

    for (uint32_t k = std::min<uint32_t>(dep, 3); k < 4; k++)
        u += ((w >> (k * 8)) & 0xff) << (3 * (k - std::min<uint32_t>(dep, 3)));
    return u;
}

/* the victim's rank at p: the distance to its next use (15.6), except that a value with no
   use in the loop being allocated (past it or in its exits: they run once, not on each round)
   goes before any that is used in it, however far that one's next use is; the larger, the
   better a victim */
static uint64_t alloc_victim_key(vir::Allocator *a, uint32_t v, uint32_t p)
{
    uint64_t d = vir::alloc_next_use_distance(a, v, p);

    if (a->current_depth && !vir::alloc_value_is_constant(a->function, v) &&
        !vir::alloc_loop_uses(a, v, a->current_depth, false))
        return (1ull << 40) + d;
    return d;
}

int alloc_mask_lowest_bit(uint64_t m)
{
    if (m) {
        return std::countr_zero(m);
    }
    return -1;
}

/* the register of mask m a value of class c takes: one that only wide values may have before the
   others, which arguments and narrower values need (x86-64's zmm16-zmm31) */
int alloc_mask_pick(const vir::Allocator *a, uint32_t c, uint64_t m)
{
    const uint64_t wide = m & a->registers->wide[c];

    if (wide)
        return vir::alloc_mask_lowest_bit(wide);
    return vir::alloc_mask_lowest_bit(m);
}

/* the registers of class c that the instructions after v's definition, up to its last use
   or from the instruction being assigned when that is later (a reload), up to its last use
   (at most a few, in its block, none past a call), need for operands that are not v or for results.
   Where the last use makes its result in v's place, as `x += y` does on x86-64, also those behind
   it: rax for a product's operand while the sum lives on */
static uint64_t alloc_registers_fixed_ahead(vir::Allocator *a, uint32_t v,
                                            uint32_t c)
{
    constexpr uint32_t window = 48;
    const vir::Function *f = a->function;
    uint64_t o = 0;

    if (v >= f->insn_count || f->insns[v].op == vir::Op::Bparam)
        return 0;
    /* (from a reload on, v's last use can be anywhere: the window alone bounds it) */
    uint32_t start = std::max(v, a->position),
             end = std::min(start + window, a->position_end);
    const uint32_t most = end;
    if (start == v)
        end = std::min(ax.endp[v], end);
    uint32_t held = v;
    /* (a constant that the instruction at start makes its result in place of: what lives on is the result) */
    if (start != v && vir::alloc_value_is_constant(f, v) &&
        alloc_tied_operand(f, f->insns[start]) == v &&
        vir::alloc_value_class(f, start) == c) {
        const vir::RegisterConstraint x = vir::alloc_fixed_registers(a, start);
        if ((x.flags & vir::VirConstraintFlagTied) &&
            x.result == vir::VirRegisterNone) {
            held = start;
            end = std::min(ax.endp[start], end);
        }
    }
    for (uint32_t j = start + 1; j < most && j < f->insn_count; j++) {
        const vir::Insn *in = &f->insns[j];

        if (vir::op_is_call(in->op) || in->op == vir::Op::Bparam)
            break;
        vir::RegisterConstraint x = vir::alloc_fixed_registers(a, j);
        if (j >= end) {
            if (start != v || j != ax.endp[held] ||
                alloc_tied_operand(f, *in) != held ||
                !(x.flags & vir::VirConstraintFlagTied) ||
                x.result != vir::VirRegisterNone ||
                vir::alloc_value_class(f, j) != c)
                break;
            held = j;
            end = std::min(ax.endp[j], most);
            continue;
        }
        const std::array<uint32_t, 3> operand = {in->a, in->b, in->c};
        for (uint32_t k = 0; k < x.operand_count; k++)
            if (x.operands[k] != vir::VirRegisterNone &&
                vir::register_class_of(x.operands[k]) == c &&
                (k >= 3 || operand[k] != held))
                o |= 1ull << vir::register_number(x.operands[k]);
        if (x.result != vir::VirRegisterNone &&
            vir::register_class_of(x.result) == c && j != v)
            o |= 1ull << vir::register_number(x.result);
    }
    return o;
}

/* the registers of class c that the loops v is live around need for something else each round:
   a value in one of them would be moved away and back */
static uint64_t alloc_registers_fixed_around(const vir::Allocator *a,
                                             uint32_t v, uint32_t c)
{
    constexpr int most = 8;
    uint64_t o = 0;
    int seen = 0;

    if (v >= a->function->insn_count)
        return 0;
    for (uint32_t k = ax.rhead[v]; k != VIR_ALLOC_NO_WEB && seen < most;
         k = ax.rnext[k], seen++)
        if (const uint32_t l = ax.rloop[k]; l != vir::BLOCK_NONE) {
            uint64_t needed = ax.loop_fixed[2 * static_cast<size_t>(l) + c];
            const uint32_t own = ax.loop_sole[l].reg;

            if (vir::register_class_of(own) == c &&
                alloc_loop_leaves_register(a, l, v, own))
                needed &= ~(1ull << vir::register_number(own));
            o |= needed;
        }
    return o;
}

/* the register that hint h asks for: named, that of the value it names, or, for a block parameter that has none yet,
   what that one's hint asks for (a value that both ways to a call's argument make is made in its
   register).  Not of a parameter that lives across a call: it goes elsewhere */
uint32_t alloc_hint_register(const vir::Allocator *a, uint32_t h)
{
    constexpr uint32_t steps = 4;
    const vir::Function *f = a->function;

    for (uint32_t k = 0; k < steps && h; k++) {
        if (h & VIR_ALLOC_HINT_REGISTER)
            return h & 0xff;
        if (h >= f->insn_count)
            break;
        if (vir::alloc_value_is_in_register(a, h))
            return ax.reg[h];
        if (f->insns[h].op != vir::Op::Bparam)
            break;
        if (ax.treg[h] != vir::VirRegisterNone)
            return ax.treg[h];
        if (ax.vfl[h] & vir::VirAllocFlagCrossesCall)
            break;
        h = ax.hint[h];
    }
    return vir::VirRegisterNone;
}

/* a free register of class c not in avoid, by v's hint and call preference; -1 if none */
int alloc_register_choose(vir::Allocator *a, uint32_t v, uint32_t c,
                          uint64_t avoid)
{
    uint64_t m = ax.fr[c] & a->registers->alloc[c] & ~avoid &
                 ~a->parallel_avoid[c] & ~vir::alloc_registers_barred(a, v, c),
             cs = a->registers->callee[c];
    uint32_t h = ax.hint[v];

    if (!m)
        return -1;
    if (a->before_save_point && (m & ~cs))
        m &=
            ~cs; /* in front of the save point: nothing that the frame has to save */
    /* not in a register a later instruction of its range needs for another value (a
       shift's count in rcx while v lives across the shift: zlib's hold), when there is a
       choice; before the hint, which may name such a register too */
    if (uint64_t o = vir::alloc_registers_fixed_ahead(a, v, c); m & ~o)
        m &= ~o;
    if (uint64_t o = alloc_registers_fixed_around(a, v, c); m & ~o)
        m &= ~o;
    if (h) {
        const uint32_t r = alloc_hint_register(a, h);

        if (r < 128 && vir::register_class_of(r) == c &&
            (m >> vir::register_number(r) & 1) &&
            !vir::alloc_hint_prefers_callee_saved(a, v, c, m, r))
            return static_cast<int>(r);
    }
    {
        uint32_t w = vir::alloc_web_is_valid(a, v), r = 0;

        if (w != VIR_ALLOC_NO_WEB && (r = ax.wreg[w]) != vir::VirRegisterNone &&
            vir::register_class_of(r) == c &&
            (m >> vir::register_number(r) & 1) &&
            !vir::alloc_hint_prefers_callee_saved(a, v, c, m, r))
            return static_cast<int>(r);
    }
    /* not where a variable of the loop lives, though it is free between the variable's last use
       and its next value: that value could not go there then.  A callee-saved one
       is saved once, the copies are made each round */
    if (const uint32_t l = a->current_loop; l != vir::BLOCK_NONE) {
        const uint64_t o = ax.loop_homes[2 * static_cast<size_t>(l) + c];

        if (m & ~o)
            m &= ~o;
    }
    /* used next by an instruction with fixed operands (a call's arguments): not in the register
	 * another of its operands goes to, when there is a choice */
    if (ax.nu[v] && ax.nu[v] < a->function->insn_count) {
        uint64_t o = 0;

        vir::RegisterConstraint x = vir::alloc_fixed_registers(a, ax.nu[v]);
        for (uint32_t j = 0; j < x.operand_count; j++)
            if (x.operands[j] != vir::VirRegisterNone &&
                vir::register_class_of(x.operands[j]) == c)
                o |= 1ull << vir::register_number(x.operands[j]);
        /* a two-address instruction's other operand: not in the register its result is
           hinted to (through block parameters), which the tied operand takes (eval_A's
           1.0 / d: d not in the returned xmm0) */
        const vir::Insn *next = &a->function->insns[ax.nu[v]];
        if ((x.flags & vir::VirConstraintFlagTied) &&
            alloc_tied_operand(a->function, *next) != v) {
            uint32_t want = ax.hint[ax.nu[v]];

            for (int k = 0;
                 k < 4 && want && !(want & VIR_ALLOC_HINT_REGISTER) &&
                 want < a->function->insn_count &&
                 a->function->insns[want].op == vir::Op::Bparam;
                 k++)
                want = ax.hint[want];
            if (want & VIR_ALLOC_HINT_REGISTER) {
                uint32_t r = want & 0xff;

                if (r < 128 && vir::register_class_of(r) == c)
                    o |= 1ull << vir::register_number(r);
            }
        }
        if (m & ~o)
            m &= ~o;
    }
    if ((ax.vfl[v] & vir::VirAllocFlagCrossesCall) &&
        (m &
         cs)) { /* (a caller-saved one is moved to a callee-saved one at the call) */
        uint64_t u = m & cs & a->used_callee[c];

        return vir::register_make(c,
                                  vir::alloc_mask_pick(a, c, u ? u : m & cs));
    }
    if (m & ~a->operation_fixed
                 [c]) /* (a shift's count register: kept for the count) */
        m &= ~a->operation_fixed[c];
    if (m & ~cs)
        return vir::register_make(c, vir::alloc_mask_pick(a, c, m & ~cs));
    return vir::register_make(c, vir::alloc_mask_pick(a, c, m));
}

/* the register to evict for value n in class c (not in avoid), or -1 */
static int alloc_register_victim_find(vir::Allocator *a, uint32_t n, uint32_t c,
                                      uint64_t avoid, uint32_t p)
{
    uint64_t m = a->registers->alloc[c] & ~avoid & ~ax.fr[c] &
                 ~vir::alloc_registers_barred(a, n, c);
    int best = -1;
    uint64_t bd = 0;

    while (m) {
        uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m)),
                 v = ax.regval[r];
        uint64_t d = 0;

        m &= m - 1;
        d = vir::alloc_victim_key(a, v, p) * 2 +
            (vir::alloc_value_is_constant(a->function, v)
                 ? 1
                 : 0); /* at equal distance a constant first */
        if (best < 0 || d > bd) {
            best = static_cast<int>(r);
            bd = d;
        }
    }
    return best;
}

/* a register for v of class c at p, evicting if needed; -1 if every register is in avoid */
int alloc_register_get(vir::Allocator *a, uint32_t v, uint32_t c,
                       uint64_t avoid, uint32_t p)
{
    int r = vir::alloc_register_choose(a, v, c, avoid);

    if (r >= 0)
        return r;
    r = vir::alloc_register_victim_find(a, v, c, avoid, p);
    if (r < 0)
        return -1;
    alloc_register_evict(a, static_cast<uint32_t>(r), p);
    return r;
}

/* bring v (not in a register) into r: rematerialize or reload */
bool alloc_value_fetch(vir::Allocator *a, uint32_t v, uint32_t r, uint32_t p)
{
    if (vir::alloc_value_is_constant(a->function, v)) {
        vir::alloc_edit_add(a, p, vir::VirEditRematerialize, r,
                            vir::VirRegisterNone, v);
    } else {
        if (ax.slot[v] == vir::BLOCK_NONE)
            return vir::alloc_failure_set(
                a, "internal: value %u is in no register and has no slot", v);
        vir::alloc_edit_add(a, p, vir::VirEditReload, r, vir::VirRegisterNone,
                            v);
        vir::alloc_value_stored_mark(
            a, v); /* (it was out of its register: in its slot) */
    }
    return true;
}

/* move w out of register r (it stays readable there until the instruction): to a free register
 * outside avoid, else evict it */
void alloc_register_displace(vir::Allocator *a, uint32_t r, uint64_t *avoid,
                             uint32_t p)
{
    uint32_t w = ax.regval[r], c = vir::register_class_of(r);

    if (!w)
        return;
    if (ax.reg[w] != r ||
        vir::alloc_value_is_constant(a->function,
                                     w)) { /* a copy, or a constant: drop */
        vir::alloc_register_clear(a, r);
        return;
    }
    int r2 = vir::alloc_register_choose(a, w, c, avoid[c]);

    if (r2 >= 0) {
        vir::alloc_edit_add(a, p, vir::VirEditMove, static_cast<uint32_t>(r2),
                            r, w);
        vir::alloc_register_clear(a, r);
        vir::alloc_register_set(a, w, static_cast<uint32_t>(r2));
    } else {
        alloc_register_evict(a, r, p);
    }
}

/* Applied after operand placement, including terminators whose outgoing
 * state must describe the registers after the machine instruction. */
void alloc_clobbers_apply(vir::Allocator *a, const vir::RegisterConstraint *fx,
                          const uint64_t *lock, const uint64_t *fixm,
                          uint32_t pos)
{
    std::array<uint64_t, 2> avoid = {
        lock[0] | fixm[0] | fx->clobbered[0] | fx->edge_clobbered[0],
        lock[1] | fixm[1] | fx->clobbered[1] | fx->edge_clobbered[1]};

    for (int c = 0; c < 2; c++) {
        uint64_t m =
            (fx->clobbered[c] | fx->edge_clobbered[c]) & a->registers->alloc[c];

        /* An explicit clobber also overwrites the caller's incoming value
		 * when this function has never allocated the register itself. */
        a->used_callee[static_cast<size_t>(c)] |= m & a->registers->callee[c];
        while (m) {
            uint32_t r = vir::register_make(c, vir::alloc_mask_lowest_bit(m));

            m &= m - 1;
            if (ax.regval[r])
                vir::alloc_register_displace(a, r, avoid.data(), pos);
        }
    }
}

} // namespace vir
