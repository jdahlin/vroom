/*
 * assumptions (from -O1): a branch to a block that the program does not come to is a jump to its other
 * way.
 *
 *     b1:  v2 = and v1, 7                         b1:  br b3
 *          v3 = icmp.eq v2, 0
 *          brif v3, b3, b2                    =>
 *     b2:  trap unreachable
 *     b3:
 *
 * What __builtin_assume, [[assume]] and __builtin_unreachable leave.  The simplifier reads the branch as
 * it reads any: behind it the condition holds.  Then the branch goes, and with it what only the
 * condition needed.  What it says of the low bits of a value just loaded stays with the load (`zeros`,
 * SPEC-vir.md 7.2), for a caller that this is inlined into.
 *
 * The block may do no more than a program could leave out: a call in front of the trap may not
 * return, so that the trap is not reached though the block is.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/pass.h"

#include <algorithm>
#include <bit>

namespace vir
{

namespace
{

/* nothing in block b can be told from its not having run, and its end is not reached */
bool block_is_unreachable(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const uint32_t end = vir::block_terminator(f, b);

    if (!end || f->insns[end].op != vir::Op::Trap ||
        !(f->insns[end].flags & vir::VirInsnFlagUnreachable) ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    for (uint32_t v = k.first + k.parameter_count; v < end; v++)
        if (!vir::value_removable(f, v))
            return false;
    return true;
}

/* What block b's branch at t, which goes to `to`, says of a load in b for good: that its low bits are zero
   (V8_ASSUME((base & mask) == base) of a cage's base).  Whoever loads it comes to the branch */
void zero_bits_keep(vir::Function *f, uint32_t b, uint32_t t, uint32_t to)
{
    const vir::Insn &out = f->insns[t];
    const vir::Insn &compare = f->insns[out.a];
    int64_t zero = 0, mask = 0;

    if (compare.op != vir::Op::Icmp || (compare.flags & 15) > 1 ||
        ((compare.flags & 15) == 0) != (to == out.b) ||
        !vir::alias::integer_constant(f, compare.b, &zero) || zero)
        return;
    const vir::Insn &low = f->insns[compare.a];
    uint32_t bits = 0;
    if (low.op == vir::Op::Ext && !(low.flags & vir::VirInsnFlagMs)) {
        bits = 8U << vir::insn_width_log2(low.flags);
    } else if (low.op == vir::Op::And &&
               vir::alias::integer_constant(f, low.b, &mask) && mask > 0) {
        bits =
            static_cast<uint32_t>(std::countr_one(static_cast<uint64_t>(mask)));
    }
    const uint32_t v = low.a;
    if (!bits || v < f->blocks[b].first || v >= t)
        return;
    vir::Insn &load = f->insns[v];
    if (load.op != vir::Op::Load || (load.flags & vir::VirInsnFlagVol) ||
        (load.type != vir::Type::I64 && load.type != vir::Type::I32) ||
        bits >= 8 * vir::type_size(load.type))
        return;
    for (uint32_t i = v + 1; i < t; i++)
        if (!vir::value_removable(f, i) && f->insns[i].op != vir::Op::Store)
            return; /* (it may not return) */
    vir::LoadFacts facts = vir::load_facts(load.c);
    if (facts.bits && bits >= facts.bits)
        return; /* (the value is 0: no number says so) */
    facts.zeros = std::max(facts.zeros, bits);
    load.c = vir::load_operand(facts);
}

} // namespace

bool assumptions_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t dropped = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Brif)
            continue;
        vir::Insn &out = f->insns[t];
        uint32_t to = vir::BLOCK_NONE;

        if (block_is_unreachable(f, out.c))
            to = out.b;
        else if (block_is_unreachable(f, out.b))
            to = out.c;
        if (to == vir::BLOCK_NONE)
            continue;
        zero_bits_keep(f, b, t, to);
        out = vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = to};
        dropped++;
    }
    if (!dropped)
        return false;
    ctx->changes += dropped;
    vir::analyses_invalidate(f);
    return vir::canon(f, false); /* the blocks have no way in now */
}

} // namespace vir
