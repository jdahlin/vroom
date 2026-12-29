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
 * condition needed.
 *
 * The block may do no more than a program could leave out: a call in front of the trap may not
 * return, so that the trap is not reached though the block is.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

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
