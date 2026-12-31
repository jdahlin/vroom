/*
 * unlikely-arms (from -O1): of two ways that meet again, the one that is seldom taken is marked `cold`, so
 * the other needs no jump over it, where the test itself says which that is.
 *
 *  - The way for a negative number (the guess of LLVM's BranchProbabilityInfo and of GCC's predict.cc).
 *    CPython counts a reference this way: a negative count is an object that is never freed.
 *
 *     b1:  v2:i32 = icmp.slt v1, 0           b1:  v2:i32 = icmp.slt v1, 0
 *          brif v2, b2, b3                        brif v2, b2, b3
 *     b2:  v3 = or v0, 1            =>       b2 cold:  v3 = or v0, 1
 *          br b4(v3)                              br b4(v3)
 *     b3:  ...                               b3:  ...
 *          br b4(v0)                              br b4(v0)
 *
 *    One of the two has to jump, whichever stands first.  Only a way that does next to nothing (ARM_MAX, no
 *    call): a mark says more than the guess does, and the allocator would spill in it.
 *
 *  - The way for a count in memory that has just reached zero: an object's last reference is released once.
 *
 *     b1:  v1:i32 = load.4u v0               the same, and
 *          v2:i32 = sub v1, 1                b2 cold:
 *          store.4 v0, v2           =>
 *          brif v2, b3, b2
 *     b2:  call @dealloc(v0)
 *          br b3
 *
 *    Here the spills are what is wanted: what lives across the call stays in its register on the way around it.
 *    Not where the zero ends a loop: what is behind a loop runs as often as the loop does.
 *
 * Not where the source says which way is expected.  At the end of the pass table, in front of cold-blocks,
 * which marks the blocks that only a cold one leads to.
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

/* v is what block b has just written over the integer it read there, less one */
bool is_counted_down(const vir::Function *f, uint32_t b, uint32_t v)
{
    const vir::Insn &less = f->insns[v];
    const vir::Block &k = f->blocks[b];
    int64_t step = 0;

    if ((less.op != vir::Op::Sub && less.op != vir::Op::Add) ||
        !vir::alias::signed_constant(f, less.b, &step) ||
        step != (less.op == vir::Op::Sub ? 1 : -1) ||
        f->insns[less.a].op != vir::Op::Load)
        return false;
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++)
        if (f->insns[i].op == vir::Op::Store && f->insns[i].b == v &&
            f->insns[i].a == f->insns[less.a].a)
            return true;
    return false;
}

/* the block that branch `out` of block b leads to when a count has reached zero, or BLOCK_NONE */
uint32_t released_way(const vir::Function *f, uint32_t b, const vir::Insn &out)
{
    const vir::Insn &test = f->insns[out.a];
    int64_t bound = 0;

    if (is_counted_down(f, b, out.a))
        return out.c;
    if (test.op != vir::Op::Icmp ||
        !vir::alias::signed_constant(f, test.b, &bound) || bound ||
        !is_counted_down(f, b, test.a))
        return vir::BLOCK_NONE;
    switch (static_cast<vir::IntCondition>(test.flags & 15)) {
    case vir::IntCondition::Eq:
        return out.b;
    case vir::IntCondition::Ne:
        return out.c;
    default:
        return vir::BLOCK_NONE;
    }
}

/* the two ways out of block b, `way` entered from it alone, meet at the head of the other one */
bool comes_back(const vir::Function *f, uint32_t b, uint32_t way,
                uint32_t other)
{
    const vir::Block &meet = f->blocks[other];

    if (f->blocks[way].predecessor_count != 1 ||
        vir::block_dominates(f, other, b))
        return false;
    for (uint32_t i = 0; i < meet.predecessor_count; i++)
        if (vir::block_dominates(f, way, f->extra[meet.predecessor_first + i]))
            return true;
    return false;
}

bool negative_arm_is_unlikely(const vir::Function *f, uint32_t way,
                              uint32_t other)
{
    const uint32_t meet = meets_at(f, way);

    return meet != vir::BLOCK_NONE && meet == meets_at(f, other) &&
           is_short(f, way);
}

} // namespace

bool unlikely_arms_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t marked = 0;

    if (f->block_count < 3 || !vir::dominators_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t jump = vir::block_terminator(f, b);
        const vir::Insn &out = f->insns[jump];

        if (!jump || out.op != vir::Op::Brif || out.b == out.c ||
            (out.flags & (vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely)))
            continue;
        uint32_t way = negative_way(f, out);
        const bool is_negative = way != vir::BLOCK_NONE;
        if (!is_negative)
            way = released_way(f, b, out);
        if (way == vir::BLOCK_NONE)
            continue;
        const uint32_t other = way == out.b ? out.c : out.b;
        if ((f->blocks[way].flags | f->blocks[other].flags) &
            (vir::VirBlockFlagCold | vir::VirBlockFlagLpad |
             vir::VirBlockFlagAddr))
            continue;
        if (is_negative ? !negative_arm_is_unlikely(f, way, other)
                        : !comes_back(f, b, way, other))
            continue;
        f->blocks[way].flags |= vir::VirBlockFlagCold;
        marked++;
    }
    ctx->changes += marked;
    return marked;
}

} // namespace vir
