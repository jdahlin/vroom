/*
 * unlikely-arms (from -O1): a way that is hardly ever taken, by the guesses of vir/branch-prediction.h, is marked
 * `cold`: the usual way needs no jump over it, and the allocator spills there what lives across its calls.
 *
 *     b1:  v1:i32 = load.4u v0               the same, and
 *          v2:i32 = sub v1, 1                b2 cold:
 *          store.4 v0, v2           =>
 *          brif v2, b3, b2
 *     b2:  call @dealloc(v0)
 *          br b3
 *
 * Here the last reference to something is released.  Most guesses are too weak for that (70 % for a pointer that is
 * not null): a block the allocator takes for cold is slow when it is not.  Only where the two ways meet again: what is
 * behind a loop runs as often as the loop does.
 *
 * At the end of the pass table, in front of cold-blocks, which marks the blocks that only a cold one leads to.
 */
#include "../vir-internal.h"
#include "vir/branch-prediction.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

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

} // namespace

bool unlikely_arms_run(vir::Function *f, vir::PassContext *ctx)
{
    constexpr uint32_t seldom = CHANCE_ONE / 10;
    uint32_t marked = 0;

    if (f->block_count < 3 || !vir::dominators_build(f))
        return false;
    const bool vary = vir::returns_vary(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t jump = vir::block_terminator(f, b);
        const vir::Insn &out = f->insns[jump];

        if (!jump || out.op != vir::Op::Brif || out.b == out.c)
            continue;
        const uint32_t chance = vir::branch_chance(f, b, vary);
        if (chance > seldom && chance < CHANCE_ONE - seldom)
            continue;
        const uint32_t way = chance <= seldom ? out.b : out.c,
                       other = chance <= seldom ? out.c : out.b;
        if ((f->blocks[way].flags | f->blocks[other].flags) &
                (vir::VirBlockFlagCold | vir::VirBlockFlagLpad |
                 vir::VirBlockFlagAddr) ||
            !comes_back(f, b, way, other))
            continue;
        f->blocks[way].flags |= vir::VirBlockFlagCold;
        marked++;
    }
    ctx->changes += marked;
    return marked;
}

} // namespace vir
