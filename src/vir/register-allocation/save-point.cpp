/*
 * save-point.cpp: shrink-wrapping.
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

/*
 * Shrink-wrapping (15.12).  The save point S: the block that dominates every block that
 * needs the frame (a call that is not a sibling call, memcpy/memset, inline asm, va_start,
 * a slot's address, a block entered through its address), is in no loop, and dominates
 * every block that can be reached from it.  Each way through the function then passes S
 * once or never, and a return that S does not dominate is reached without the frame.
 * 0 when that is the entry, or the dominator tree is not in block order; VIR_BLOCK_NONE
 * when no block needs the frame.
 */
static uint32_t alloc_dominator_common(const vir::Function *f, uint32_t x,
                                       uint32_t y)
{
    while (x != y) {
        uint32_t *hi = x > y ? &x : &y, d = f->blocks[*hi].immediate_dominator;

        if (d == VIR_BLOCK_NONE || d >= *hi)
            return 0;
        *hi = d;
    }
    return x;
}

/* block t only returns (through lone `br`s at most): the lowering gives each side of the
 * save point its own copy */
static bool alloc_block_is_return_only(const vir::Function *f, uint32_t t)
{
    for (int hop = 0; hop < 8; hop++) {
        const vir::Block *k = &f->blocks[t];
        const vir::Insn *x = &f->insns[k->first + k->insn_count - 1];

        if (k->flags & vir::VirBlockFlagAddr)
            return false;
        if (k->insn_count - k->parameter_count == 1 && x->op == vir::Op::Ret)
            return true;
        if (k->parameter_count || k->insn_count != 1 || x->op != vir::Op::Br)
            return false;
        t = x->a;
    }
    return false;
}

/* s, or the block above it that is in no loop and that nothing leaves but to return: 0, the
   entry, when there is no other */
static uint32_t alloc_save_point_settle(vir::Allocator *a, uint32_t s)
{
    const vir::Function *f = a->function;
    const uint32_t nb = f->block_count;
    bool ch = true;

    while (ch) {
        ch = false;
        while (s && a->loops->inner[s] != VIR_BLOCK_NONE) {
            if (f->blocks[s].immediate_dominator < s) {
                s = f->blocks[s].immediate_dominator;
            } else {
                s = 0;
            }
        }
        if (!s)
            return 0;
        for (uint32_t b = s; b < nb && !ch; b++) {
            if (!vir::block_dominates(f, s, b))
                continue;
            for (uint32_t x = ax.soff[b]; x < ax.soff[b + 1]; x++)
                if (!vir::block_dominates(f, s, ax.succ[x]) &&
                    !vir::alloc_block_is_return_only(f, ax.succ[x])) {
                    s = vir::alloc_dominator_common(f, s, ax.succ[x]);
                    ch = true;
                    break;
                }
        }
        if (!s)
            return 0;
    }
    return s;
}

VPRIV uint32_t alloc_save_point_find(vir::Allocator *a,
                                     const vir::AllocOptions *opt)
{
    vir::Function *f = a->function;
    uint32_t nb = f->block_count, s = VIR_BLOCK_NONE;

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        bool need = b && (k->flags & vir::VirBlockFlagAddr);

        if (k->immediate_dominator == VIR_BLOCK_NONE)
            return 0; /* (an unreachable block: not worth the care) */
        for (uint32_t i = k->first + k->parameter_count;
             i < k->first + k->insn_count && !need; i++) {
            uint32_t n = 0;

            switch (f->insns[i].op) {
            case vir::Op::Call:
                need = !(opt->no_frame && opt->no_frame[i]);
                break;
            case vir::Op::Invoke:
            case vir::Op::Landingpad:
            case vir::Op::Resume:
                need = true;
                break;
            case vir::Op::Asm:
            case vir::Op::Asmgoto:
            case vir::Op::Memcpy:
            case vir::Op::Memset:
            case vir::Op::VaStart:
            case vir::Op::Frameaddr:
            case vir::Op::Retaddr:
            case vir::Op::Setjmp:
            case vir::Op::Longjmp:
            case vir::Op::Alloca:
            case vir::Op::Stacksave:
            case vir::Op::Stackrestore:
            case vir::Op::Tlsaddr:
                need = true;
                break;
            default:
                break;
            }
            n = vir::alloc_insn_operands(a, i);
            if (a->failed)
                return 0;
            for (auto operand : common::vspan(a->operands.data(), n))
                need |= f->insns[operand].op == vir::Op::Slotaddr;
        }
        if (need) {
            if (s == VIR_BLOCK_NONE) {
                s = b;
            } else {
                s = vir::alloc_dominator_common(f, s, b);
            }
        }
        if (!s)
            return 0;
    }
    if (s == VIR_BLOCK_NONE)
        return VIR_BLOCK_NONE;
    return alloc_save_point_settle(a, s);
}

/* a register byte (or an edge move's location) is a register the function saves, or a slot */
static bool alloc_location_needs_frame(const vir::Allocator *a, uint32_t at)
{
    if (at & VIR_LOCATION_SLOT)
        return true;
    return at < vir::VirRegisterScratch0 &&
           (a->used_callee[VIR_REGISTER_CLASS(at)] >> VIR_REGISTER_NUMBER(at) &
            1);
}

/* block b, its values placed, touches a spill slot or writes a callee-saved register, or an edge
   from it does (whose moves run in front of the block it goes to) */
static bool alloc_block_needs_frame(vir::Allocator *a, uint32_t b)
{
    const vir::Function *f = a->function;
    const vir::Block &k = f->blocks[b];
    uint32_t position = ax.boff[b];

    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn &in = f->insns[i];

        if (i >= k.first + k.parameter_count) {
            const uint32_t n = vir::alloc_insn_operands(a, i);
            for (uint32_t j = 0; j < n; j++)
                if (ax.opr[position++] == vir::VirRegisterNone &&
                    ax.slot[a->operands[j]] != VIR_BLOCK_NONE)
                    return true;
        }
        if (in.type == vir::Type::Void || in.type == vir::Type::Multi)
            continue;
        if (alloc_location_needs_frame(a, ax.opr[position++]) ||
            (ax.slot[i] != VIR_BLOCK_NONE && ax.sdef[i]))
            return true;
    }
    const uint32_t last = ax.boff[f->block_count + 2 + b];
    for (uint32_t j = ax.boff[f->block_count + 1 + b]; j < last; j++) {
        const vir::Edit &edit = ax.edit[j];
        if (edit.kind == vir::VirEditReload || edit.kind == vir::VirEditStore ||
            alloc_location_needs_frame(a, edit.dst))
            return true;
    }
    for (uint32_t j = ax.soff[b]; j < ax.soff[b + 1]; j++) {
        if (ax.eidx[j] == VIR_BLOCK_NONE)
            continue;
        const vir::AllocEdge &edge = ax.edge[ax.eidx[j]];
        for (uint32_t m = edge.first; m < edge.first + edge.count; m++)
            if (alloc_location_needs_frame(a, ax.move[m].dst) ||
                (ax.move[m].kind != vir::VirEditRematerialize &&
                 (ax.move[m].src & VIR_LOCATION_SLOT)))
                return true;
    }
    return false;
}

/* the save point s of the blocks that ask for a frame themselves (VIR_BLOCK_NONE: none does),
   widened to those that spill or write a saved register, which only the placing decided */
VPRIV uint32_t alloc_save_point_spills(vir::Allocator *a, uint32_t s)
{
    const vir::Function *f = a->function;

    for (uint32_t b = 0; b < f->block_count && s; b++) {
        if ((s != VIR_BLOCK_NONE && vir::block_dominates(f, s, b)) ||
            !alloc_block_needs_frame(a, b))
            continue;
        if (s == VIR_BLOCK_NONE)
            s = b;
        else
            s = vir::alloc_dominator_common(f, s, b);
    }
    if (!s || s == VIR_BLOCK_NONE)
        return s;
    return alloc_save_point_settle(a, s);
}

} // namespace vir
