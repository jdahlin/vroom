/*
 * assignment.cpp: sweep 6 for one instruction: its operands into registers, what it clobbers out of them, its result.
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

/* The registers of the projections that follow instruction i of the same multi-result
 * instruction: their values sit there, in fixed registers, until their own instruction,
 * so nothing may be moved or computed into them before. */
static std::array<uint64_t, 2> alloc_pending_projections(vir::Allocator *a,
                                                         uint32_t i)
{
    const vir::Function *f = a->function;
    std::array<uint64_t, 2> mask = {0, 0};

    if (f->insns[i].op != vir::Op::Proj)
        return mask;
    for (uint32_t k = i + 1;
         k < f->insn_count && f->insns[k].op == vir::Op::Proj &&
         f->insns[k].a == f->insns[i].a;
         k++) {

        vir::RegisterConstraint sibling = vir::alloc_fixed_registers(a, k);
        if (sibling.result != vir::VirRegisterNone)
            mask[vir::register_class_of(sibling.result)] |=
                1ull << vir::register_number(sibling.result);
    }
    return mask;
}

/* a register for v, an instruction that is made over its second or third operand: the one of these
   that dies here, before all the one v is hinted to.  -1: neither, or it would have to leave the
   register at a call */
static int alloc_choice_reuse(vir::Allocator *a, uint32_t v, uint32_t c,
                              uint32_t n)
{
    const uint64_t free = ax.fr[c] & a->registers->alloc[c] &
                          ~a->parallel_avoid[c] &
                          ~vir::alloc_registers_barred(a, v, c);
    const uint32_t hint =
        ax.hint[v] ? alloc_hint_register(a, ax.hint[v]) : uint32_t{128};
    int found = -1;

    for (uint32_t j = 1; j < n; j++) {
        const uint32_t r = a->register_bytes[j];
        if (r == vir::VirRegisterNone || vir::register_class_of(r) != c ||
            !(free >> vir::register_number(r) & 1) ||
            vir::alloc_hint_prefers_callee_saved(a, v, c, free, r))
            continue;
        if (found < 0 || r == hint)
            found = static_cast<int>(r);
    }
    return found;
}

/* call i saves the registers itself: those that hold a value behind it, but for its result's */
static void alloc_kept_note(vir::Allocator *a, uint32_t i, uint8_t result)
{
    AllocKept kept{.call = i, .live = {}};

    for (uint32_t c = 0; c < 2; c++) {
        kept.live[c] =
            a->registers->alloc[c] & ~ax.fr[c] & ~a->registers->callee[c];
        if (result != vir::VirRegisterNone &&
            vir::register_class_of(result) == c)
            kept.live[c] &= ~(1ull << vir::register_number(result));
    }
    ax.kept[a->out->kept_count++] = kept;
}

bool alloc_insn_assign(vir::Allocator *a, uint32_t b, uint32_t i, bool term)
{
    vir::Function *f = a->function;
    const vir::Insn *in = &f->insns[i];
    uint32_t n = ax.nop[i], *ops = &ax.ostk[a->operand_stack_count -= n];
    std::array<uint64_t, 2> lock{}, fixm{}, av{};

    a->position = i;
    a->position_end = f->blocks[b].first + f->blocks[b].insn_count;
    uint8_t *byte = a->register_bytes.data();

    vir::RegisterConstraint fx = vir::alloc_fixed_registers(a, i);
    for (uint32_t j = 0; j < n; j++) { /* pop in operand order */
        uint32_t w = ax.stk[--a->stack_count], v = ops[j];

        a->operand_next_use[j] = w;
        ax.nu[v] = w & ~VIR_ALLOC_KILL;
        ax.lastpos[v] = i;
        /* dies here: the kill bit is on its last occurrence, which is assigned last */
        ax.dmark[v] =
            (vir::alloc_value_is_constant(f, v)
                 ? !ax.nu[v]
                 : (w & VIR_ALLOC_KILL) &&
                       (a->linear ? ax.lend[v] <= i
                                  : !vir::alloc_value_is_live_in_loop(a, v, i)))
                ? i
                : 0;
    }
    if (in->op == vir::Op::Br) {
        for (auto entry : common::vspan(ops, n))
            ax.opr[a->operand_register_count++] =
                vir::alloc_value_is_in_register(a, entry)
                    ? ax.reg[entry]
                    : static_cast<uint8_t>(vir::VirRegisterNone);
        vir::alloc_state_save(a, ax.end_off, ax.end_n, b);
        return true;
    }
    fixm[0] = fx.edge_clobbered[0];
    fixm[1] = fx.edge_clobbered[1];
    if (fx.result != vir::VirRegisterNone)
        fixm[vir::register_class_of(fx.result)] |=
            1ull << vir::register_number(fx.result);
    for (uint32_t j = 0; j < n && j < fx.operand_count; j++)
        if (fx.operands[j] != vir::VirRegisterNone)
            fixm[vir::register_class_of(fx.operands[j])] |=
                1ull << vir::register_number(fx.operands[j]);
    std::array<uint64_t, 2> pending = alloc_pending_projections(a, i);

    lock[0] |= pending[0];
    lock[1] |= pending[1];
    fixm[0] |= pending[0];
    fixm[1] |= pending[1];
    a->register_mask[0] |= fixm[0];
    a->register_mask[1] |= fixm[1];
    /* 1: fixed operands, as a parallel move: first those whose register does not hold a
	 * fixed operand that is still to be placed (an argument that moves from one argument
	 * register to the next is copied before its register is written, not moved aside);
	 * in a cycle the lowest one, whose register's value is moved aside */
    for (uint32_t j = 0; j < n; j++) {
        byte[j] = vir::VirRegisterNone;
        if (j < fx.operand_count && fx.operands[j] != vir::VirRegisterNone) {
            a->operand_state[j] = 0;
        } else {
            a->operand_state[j] = 2;
        }
    }
    for (;;) {
        uint32_t j = n, first = n, v = 0, r_value = 0;

        for (uint32_t k = 0; k < n && k < fx.operand_count && j == n; k++) {
            uint32_t w = 0;
            bool ok = true;

            if (a->operand_state[k])
                continue;
            if (first == n)
                first = k;
            w = ax.regval[fx.operands[k]];
            if (w && w != ops[k])
                for (uint32_t y = 0; y < n && y < fx.operand_count && ok; y++)
                    ok = a->operand_state[y] || y == k || ops[y] != w;
            if (ok)
                j = k;
        }
        if (j == n)
            j = first;
        if (j == n)
            break;
        a->operand_state[j] = 1;
        v = ops[j];
        r_value = fx.operands[j];
        if (ax.regval[r_value] != v) {
            uint32_t w = ax.regval[r_value];
            bool dies =
                w && ax.dmark[w] ==
                         i; /* (an operand here, read before the clobbers) */

            /* a value that dies here, with its every operand already placed (copied to its
			   fixed register): nothing reads it in R any more */
            for (uint32_t k = 0; dies && k < n; k++)
                if (k != j && ops[k] == w && a->operand_state[k] != 1)
                    dies = false;
            if (dies && ax.reg[w] == r_value) {
                bool placed = false;

                for (uint32_t k = 0; k < n; k++)
                    placed |= k != j && a->operand_state[k] == 1 && ops[k] == w;
                if (placed) {
                    vir::alloc_register_clear(a, r_value);
                    goto free;
                }
            }
            dies = w && ax.dmark[w] == i;
            av[0] = lock[0] | fixm[0] | (dies ? 0 : fx.clobbered[0]);
            av[1] = lock[1] | fixm[1] | (dies ? 0 : fx.clobbered[1]);
            vir::alloc_register_displace(a, r_value, av.data(), i);
        free:
            if (vir::alloc_value_is_in_register(a, v)) {
                vir::alloc_edit_add(a, i, vir::VirEditMove, r_value, ax.reg[v],
                                    v);
                ax.regval[r_value] =
                    v; /* a copy: v's register stays where it is */
                ax.fr[vir::register_class_of(r_value)] &=
                    ~(1ull << vir::register_number(r_value));
            } else {
                if (!vir::alloc_value_fetch(a, v, r_value, i))
                    return false;
                vir::alloc_register_set(a, v, r_value);
            }
        }
        lock[vir::register_class_of(r_value)] |=
            1ull << vir::register_number(r_value);
        byte[j] = static_cast<uint8_t>(r_value);
    }
    /* 2: the other operands.  First the registers that some of them are in already: the reload
       of one does not take another's, which would only be reloaded for this instruction too */
    std::array<uint64_t, 2> held = {0, 0};
    for (uint32_t j = 0; j < n; j++)
        if (byte[j] == vir::VirRegisterNone &&
            vir::alloc_value_is_in_register(a, ops[j]))
            held[vir::register_class_of(ax.reg[ops[j]])] |=
                1ull << vir::register_number(ax.reg[ops[j]]);
    for (uint32_t j = 0; j < n; j++) {
        uint32_t v = ops[j], c = vir::alloc_value_class(f, v);
        bool rest = j >= fx.operand_count &&
                    (fx.flags & vir::VirConstraintFlagRestMemory);
        bool mem = rest || (j < 32 && (fx.mem >> j & 1));

        if (j < fx.operand_count && fx.operands[j] != vir::VirRegisterNone)
            continue;
        if (rest && vir::alloc_value_is_constant(f, v))
            continue;
        /* (its place may be a register, which the target loads last: not from
           one that it loads before) */
        if (rest && vir::alloc_value_is_in_register(a, v))
            alloc_register_evict(a, ax.reg[v], i);
        if (vir::alloc_value_is_in_register(a, v)) {
            uint32_t r = ax.reg[v];

            if (fx.edge_clobbered[c] >> vir::register_number(r) & 1) {
                int r2 = vir::alloc_register_get(a, v, c, lock[c] | fixm[c], i);

                if (r2 < 0)
                    return vir::alloc_failure_set(
                        a, "no register for an operand at instruction %u", i);
                vir::alloc_edit_add(a, i, vir::VirEditMove,
                                    static_cast<uint32_t>(r2), r, v);
                vir::alloc_register_clear(a, r);
                vir::alloc_register_set(a, v, static_cast<uint32_t>(r2));
                r = static_cast<uint32_t>(r2);
            }
            lock[c] |= 1ull << vir::register_number(r);
            byte[j] = static_cast<uint8_t>(r);
            continue;
        }
        if (mem && (vir::alloc_value_is_constant(f, v) ||
                    ax.slot[v] != vir::BLOCK_NONE))
            continue; /* an immediate, or memory */
        {
            /* (a constant that the instruction writes its result over is made where the
               result is best, and made again for a later use: a copy to keep it costs as much) */
            uint32_t wanted = v;
            if (!j && (fx.flags & vir::VirConstraintFlagTied) &&
                fx.result == vir::VirRegisterNone &&
                vir::alloc_value_is_constant(f, v) &&
                in->type != vir::Type::Void && in->type != vir::Type::Multi &&
                vir::alloc_value_class(f, i) == c) {
                bool is_read_again = false;
                for (uint32_t other = 1; other < n; other++)
                    is_read_again |= ops[other] == v;
                if (!is_read_again) {
                    wanted = i;
                    ax.dmark[v] = i;
                }
            }
            int r = vir::alloc_register_get(a, wanted, c,
                                            lock[c] | fixm[c] | held[c], i);

            if (r < 0)
                r = vir::alloc_register_get(a, v, c, lock[c] | fixm[c], i);
            if (r < 0)
                return vir::alloc_failure_set(
                    a, "no register for an operand at instruction %u", i);
            if (!vir::alloc_value_fetch(a, v, static_cast<uint32_t>(r), i))
                return false;
            vir::alloc_register_set(a, v, static_cast<uint32_t>(r));
            lock[c] |= 1ull << vir::register_number(r);
            byte[j] = static_cast<uint8_t>(r);
        }
    }
    for (auto entry : common::vspan(byte, n))
        ax.opr[a->operand_register_count++] = entry;
    if (term) {
        /* A dead operand or fixed-register copy in a clobbered register needs
		 * no preservation. The physical input remains readable until dispatch. */
        for (uint32_t j = 0; j < n; j++) {
            uint32_t r = byte[j], v = ops[j];
            if (r != vir::VirRegisterNone &&
                ((fx.clobbered[vir::register_class_of(r)] |
                  fx.edge_clobbered[vir::register_class_of(r)]) >>
                     vir::register_number(r) &
                 1) &&
                ax.regval[r] == v && (ax.reg[v] != r || ax.dmark[v] == i))
                vir::alloc_register_clear(a, r);
        }
        vir::alloc_clobbers_apply(a, &fx, lock.data(), fixm.data(), i);
        /* (an invoke's result: defined at the end of its block, on the normal edge; 5 below) */
        if (in->op != vir::Op::Invoke || in->type == vir::Type::Void ||
            in->type == vir::Type::Multi) {
            vir::alloc_state_save(a, ax.end_off, ax.end_n, b);
            return true;
        }
    } else {
        /* 3: the registers of operands that die here, and copies in fixed registers */
        for (uint32_t j = 0; j < n; j++) {
            uint32_t v = ops[j];

            if (byte[j] != vir::VirRegisterNone && ax.regval[byte[j]] == v &&
                ax.reg[v] != byte[j])
                vir::alloc_register_clear(a, byte[j]);
            if (vir::alloc_value_is_in_register(a, v) &&
                (ax.dmark[v] == i || alloc_value_goes_back(a, v)))
                vir::alloc_register_clear(a, ax.reg[v]);
        }
        /* (around a call that saves the registers itself: a constant is made again instead) */
        if (a->options && a->options->saves_registers &&
            a->options->saves_registers[i])
            for (uint32_t c = 0; c < 2; c++)
                for (uint64_t m = a->registers->alloc[c] & ~ax.fr[c] &
                                  ~a->registers->callee[c];
                     m; m &= m - 1) {
                    const uint32_t r =
                        vir::register_make(c, vir::alloc_mask_lowest_bit(m));
                    if (ax.regval[r] &&
                        vir::alloc_value_is_constant(f, ax.regval[r]))
                        vir::alloc_register_clear(a, r);
                }
        /* 4: clobbers: live values leave the clobbered registers */
        vir::alloc_clobbers_apply(a, &fx, lock.data(), fixm.data(), i);
    }
    /* 5: the result */
    if (in->type != vir::Type::Void && in->type != vir::Type::Multi) {
        uint32_t c = vir::alloc_value_class(f, i);
        int r = -1;

        ax.slot[i] = vir::BLOCK_NONE;
        ax.reg[i] = vir::VirRegisterNone;
        ax.lastpos[i] = i;
        ax.dmark[i] = 0;
        if (fx.result != vir::VirRegisterNone) {
            av[0] = lock[0] | fixm[0];
            av[1] = lock[1] | fixm[1];
            if (ax.regval[fx.result])
                vir::alloc_register_displace(a, fx.result, av.data(), i);
            r = fx.result;
        } else if (ax.vfl[i] & vir::VirAllocFlagDead) {
            r = vir::alloc_register_choose(a, i, c, lock[c]);
        } else if ((fx.flags & vir::VirConstraintFlagTied) && n) {
            /* (not in place in a caller-saved register when the result lives across a call
			 * and a callee-saved one is free: one move here, not one at every call) */
            uint64_t fm = ax.fr[c] & a->registers->alloc[c] & ~lock[c] &
                          ~a->parallel_avoid[c] &
                          ~vir::alloc_registers_barred(a, i, c);
            bool xc =
                byte[0] != vir::VirRegisterNone &&
                (ax.vfl[i] & (vir::VirAllocFlagCrossesCall |
                              vir::VirAllocFlagCrossesLoop)) ==
                    (vir::VirAllocFlagCrossesCall |
                     vir::VirAllocFlagCrossesLoop) &&
                !(a->registers->callee[c] >> vir::register_number(byte[0]) &
                  1) &&
                (fm & a->registers->callee[c]);

            /* an extension is an instruction in any register: in its hint's, when that is free */
            uint32_t h = ax.hint[i];
            bool hx = in->op == vir::Op::Ext && (h & VIR_ALLOC_HINT_REGISTER) &&
                      vir::register_class_of(h & 0xff) == c &&
                      (fm >> vir::register_number(h & 0xff) & 1) &&
                      (h & 0xff) != byte[0];

            /* ... or its operand's, which lives on: the operand moves to a free register
               and the extension is made in place (one move; the operand's next use in
               another register would cost two: x86-64's shift count in rcx, zlib's
               inflate_fast) */
            bool hm = in->op == vir::Op::Ext && (h & VIR_ALLOC_HINT_REGISTER) &&
                      (h & 0xff) == byte[0] && ax.dmark[ops[0]] != i &&
                      ax.regval[byte[0]] == ops[0] && fm;

            /* the second operand of a commutative instruction dies too */
            const bool swaps = !xc &&
                               (fx.flags & vir::VirConstraintFlagCommutative) &&
                               n >= 2 && byte[1] != vir::VirRegisterNone &&
                               ax.dmark[ops[1]] == i && ops[1] != ops[0] &&
                               !ax.regval[byte[1]] &&
                               vir::alloc_register_may_hold(a, byte[1], i);

            if (hx) {
                r = static_cast<int>(h & 0xff);
            } else if (hm) {
                std::array<uint64_t, 2> keep = {lock[0] | fixm[0],
                                                lock[1] | fixm[1]};

                vir::alloc_register_displace(a, byte[0], keep.data(), i);
                r = byte[0];
            } else if (!(swaps && (h & VIR_ALLOC_HINT_REGISTER) &&
                         (h & 0xff) == byte[1]) &&
                       !xc && byte[0] != vir::VirRegisterNone &&
                       ax.dmark[ops[0]] == i && !ax.regval[byte[0]] &&
                       vir::alloc_register_may_hold(a, byte[0], i))
                r = byte[0];
            else if (swaps) {
                vir::alloc_edit_add(a, i, vir::VirEditSwap,
                                    vir::VirRegisterNone, vir::VirRegisterNone,
                                    i);
                r = byte[1];
            } else {
                r = vir::alloc_register_get(a, i, c, lock[c], i);
                if (r < 0 && byte[0] != vir::VirRegisterNone &&
                    vir::alloc_register_may_hold(a, byte[0], i)) {
                    /* every register holds an operand: the first one leaves for its slot (or is
					 * dropped, a constant) and the result is computed in place */
                    alloc_register_evict(a, byte[0], i);
                    r = byte[0];
                }
            }
        } else {
            if (fx.flags & vir::VirConstraintFlagOverChoice)
                r = alloc_choice_reuse(a, i, c, n);
            if (r < 0)
                r = vir::alloc_register_choose(a, i, c, 0);
            if (r < 0)
                r = vir::alloc_register_get(a, i, c, 0, i);
        }
        if (r < 0 && !(ax.vfl[i] & vir::VirAllocFlagDead)) {
            snprintf(a->out->error_message, sizeof(a->out->error_message),
                     "no register for the result of instruction %u (%s)", i,
                     vir::opcode_info(in->op).name);
            a->failed = true;
            return false;
        }
        if (r >= 0) {
            uint32_t h = ax.hint[i];

            vir::alloc_register_set(a, i, static_cast<uint32_t>(r));
            if (h && !(h & VIR_ALLOC_HINT_REGISTER) && h < f->insn_count &&
                f->insns[h].op == vir::Op::Bparam &&
                ax.treg[h] == vir::VirRegisterNone)
                ax.treg[h] = static_cast<uint8_t>(
                    r); /* the first argument sets the parameter's tentative register */
        }
        ax.opr[a->operand_register_count++] =
            r >= 0 ? static_cast<uint8_t>(r)
                   : static_cast<uint8_t>(vir::VirRegisterNone);
        ax.sdef[i] = 0;
        if (ax.vfl[i] & vir::VirAllocFlagNeedsSlot) {
            vir::alloc_spill_slot_assign(a, i);
            ax.sdef[i] = 1; /* stored at its definition */
            vir::alloc_value_stored_mark(a, i);
        }
        if ((ax.vfl[i] & vir::VirAllocFlagDead) && r >= 0)
            vir::alloc_register_clear(a, static_cast<uint32_t>(r));
        /* a fixed result (a parameter, a call's) that lives across a later call leaves its
		 * caller-saved register now, for a callee-saved one: the register is free for the
		 * arguments computed before that call, instead of moved away at it */
        if (fx.result != vir::VirRegisterNone && r >= 0 &&
            !(ax.vfl[i] & vir::VirAllocFlagDead) &&
            (ax.vfl[i] & vir::VirAllocFlagCrossesCall) &&
            !a->before_save_point &&
            !(a->registers->callee[c] >> vir::register_number(r) & 1) &&
            i + 1 <= vir::alloc_block_last(f, b)) {
            uint64_t m = ax.fr[c] & a->registers->alloc[c] &
                         a->registers->callee[c] & ~a->parallel_avoid[c] &
                         ~alloc_pending_projections(a, i)[c];

            if (m) {
                uint64_t u = m & a->used_callee[c];
                uint32_t r2 = vir::register_make(
                    c, vir::alloc_mask_pick(a, c, u ? u : m));

                vir::alloc_edit_add(a, i + 1, vir::VirEditMove, r2,
                                    static_cast<uint32_t>(r), i);
                vir::alloc_register_clear(a, static_cast<uint32_t>(r));
                vir::alloc_register_set(a, i, r2);
            }
        }
    }
    if (a->options && a->options->saves_registers &&
        a->options->saves_registers[i])
        alloc_kept_note(a, i, fx.result);
    if (term) /* (an invoke with a result: its block's end, with the result in place) */
        vir::alloc_state_save(a, ax.end_off, ax.end_n, b);
    return true;
}

} // namespace vir
