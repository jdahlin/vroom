/*
 * negative-arms (from -O1): of two short ways that meet again, the one for a negative number is marked
 * `cold`, so the other needs no jump over it.
 *
 *     b1:  v2:i32 = icmp.slt v1, 0           b1:  v2:i32 = icmp.slt v1, 0
 *          brif v2, b2, b3                        brif v2, b2, b3
 *     b2:  v3 = or v0, 1            =>       b2 cold:  v3 = or v0, 1
 *          br b4(v3)                              br b4(v3)
 *     b3:  ...                               b3:  ...
 *          br b4(v0)                              br b4(v0)
 *
 * One of the two has to jump, whichever stands first; a number is negative less often than not (the
 * guess of LLVM's BranchProbabilityInfo and of GCC's predict.cc).  CPython counts a reference this way,
 * several times in a bytecode: a negative count is an object that is never freed.
 *
 * Only a way that does next to nothing (ARM_MAX, no call): a mark says more than the guess does, and the
 * allocator would spill in it.  Not where the source says which way is expected.
 *
 * At the end of the pass table, in front of cold-blocks.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t ARM_MAX = 4;

/* the block that branch `out` leads to for a negative number; BLOCK_NONE: it tests something else */
uint32_t negative_way(const vir::Function *f, const vir::Insn &out)
{
    const vir::Insn &test = f->insns[out.a];
    int64_t bound = 0;

    if (test.op != vir::Op::Icmp ||
        !vir::alias::signed_constant(f, test.b, &bound))
        return vir::BLOCK_NONE;
    switch (static_cast<vir::IntCondition>(test.flags & 15)) {
    case vir::IntCondition::Slt:
        return bound == 0 ? out.b : vir::BLOCK_NONE;
    case vir::IntCondition::Sge:
        return bound == 0 ? out.c : vir::BLOCK_NONE;
    case vir::IntCondition::Sle:
        return bound == -1 ? out.b : vir::BLOCK_NONE;
    case vir::IntCondition::Sgt:
        return bound == -1 ? out.c : vir::BLOCK_NONE;
    default:
        return vir::BLOCK_NONE;
    }
}

/* where block b, entered by one edge, jumps to; BLOCK_NONE: it does something else at its end */
uint32_t meets_at(const vir::Function *f, uint32_t b)
{
    const vir::Insn &last = f->insns[vir::block_terminator(f, b)];

    return f->blocks[b].predecessor_count == 1 && last.op == vir::Op::Br
               ? last.a
               : vir::BLOCK_NONE;
}

bool is_short(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];

    if (k.insn_count > ARM_MAX)
        return false;
    for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
        if (vir::opcode_info(f->insns[v].op).effects & vir::VirEffectC)
            return false;
    return true;
}

} // namespace

bool negative_arms_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t marked = 0;

    if (f->block_count < 4 || !vir::cfg_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t jump = vir::block_terminator(f, b);
        const vir::Insn &out = f->insns[jump];

        if (!jump || out.op != vir::Op::Brif || out.b == out.c ||
            (out.flags & (vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely)))
            continue;
        const uint32_t way = negative_way(f, out);
        if (way == vir::BLOCK_NONE)
            continue;
        const uint32_t other = way == out.b ? out.c : out.b,
                       meet = meets_at(f, way);
        if (meet == vir::BLOCK_NONE || meet != meets_at(f, other) ||
            !is_short(f, way) ||
            ((f->blocks[way].flags | f->blocks[other].flags) &
             (vir::VirBlockFlagCold | vir::VirBlockFlagLpad |
              vir::VirBlockFlagAddr)))
            continue;
        f->blocks[way].flags |= vir::VirBlockFlagCold;
        marked++;
    }
    ctx->changes += marked;
    return marked;
}

} // namespace vir
