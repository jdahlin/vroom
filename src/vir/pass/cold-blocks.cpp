/*
 * cold-blocks (from -O1): a block from which every path traps is marked `cold`, and so is a landing pad and
 * what only cold blocks reach.  The layout (vir/layout.cpp) puts such blocks behind the others.
 *
 *     b1:  brif v1, b3, b2                   b1:  brif v1, b3, b2
 *     b2:  trap                       =>     b2 cold:  trap
 *     b3:  ...                               b3:  ...
 *
 * What a checked index is (`if (i < size) [[likely]] return i; __builtin_trap()`), and a call of a
 * function that does not return.  With the trap in its place each check that holds is a jump over
 * it.  A taken jump costs more than one not taken, and it takes a place in the history that indirect
 * jumps are predicted from: in Skia's SkPathIter::next, a switch between such checks, four times as
 * many were mispredicted.  The allocator counts no use and no call in a cold block, either.
 *
 * A branch that the source says is unlikely (__builtin_expect, V8's CHECK) makes the block it leads to cold
 * too.  It runs first when a front end is done with a function, so that the inliner knows which calls
 * are seldom made and a copy keeps its marks, and at the end of the pass table.
 *
 * Nothing is marked in a function whose entry always traps: it has no other path to favour.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* blocks are visited last to first, so one round finds all but what an edge back leads to */
constexpr uint32_t ROUNDS_MAX = 4;

/* every way out of block b is cold; an invoke's is the return, not the unwinding */
bool leads_to_cold(vir::Function *f, uint32_t b, const uint32_t *offsets,
                   const uint32_t *successors, const uint32_t *cold)
{
    const vir::Insn &last = f->insns[vir::block_terminator(f, b)];

    if (last.op == vir::Op::Trap)
        return true;
    if (last.op == vir::Op::Invoke)
        return cold[successors[offsets[b]]];
    bool every = offsets[b] < offsets[b + 1];
    for (uint32_t i = offsets[b]; i < offsets[b + 1]; i++)
        every = every && cold[successors[i]];
    return every;
}

/* the source says that the branch from block b to block to is seldom taken */
bool is_unlikely(const vir::Function *f, uint32_t b, uint32_t to)
{
    const vir::Insn &out = f->insns[vir::block_terminator(f, b)];

    if (out.op != vir::Op::Brif || out.b == out.c)
        return false;
    if (out.b == to)
        return out.flags & vir::VirInsnFlagUnlikely;
    return out.flags & vir::VirInsnFlagLikely;
}

/* every way into block b is cold; a jump back to it from what it dominates is no way in */
bool reached_from_cold(const vir::Function *f, uint32_t b, const uint32_t *cold)
{
    const vir::Block &k = f->blocks[b];
    bool every = b && k.predecessor_count && !(k.flags & vir::VirBlockFlagAddr);

    for (uint32_t i = 0; i < k.predecessor_count && every; i++) {
        const uint32_t from = f->extra[k.predecessor_first + i];
        every = cold[from] || is_unlikely(f, from, b) ||
                vir::block_dominates(f, b, from);
    }
    return every;
}

} // namespace

bool cold_blocks_run(vir::Function *f, vir::PassContext *ctx)
{
    vir::Context *x = vir::context_get();
    uint32_t *cold = x->bs[0], *offsets = x->bs[1], *successors = x->sc;
    const uint32_t n = f->block_count;

    if (n < 2 || !vir::dominators_build(f) ||
        !vir::successors_build(f, offsets, successors))
        return false;
    for (uint32_t b = 0; b < n; b++)
        cold[b] = f->blocks[b].flags &
                  (vir::VirBlockFlagCold | vir::VirBlockFlagLpad);
    bool found = true;
    for (uint32_t round = 0; found && round < ROUNDS_MAX; round++) {
        found = false;
        for (uint32_t b = n; b-- > 0;)
            if (!cold[b] && leads_to_cold(f, b, offsets, successors, cold)) {
                cold[b] = 1;
                found = true;
            }
    }
    if (cold[0])
        return false;
    uint32_t marked = 0;
    for (uint32_t b = 1; b < n; b++) {
        if (!cold[b] && reached_from_cold(f, b, cold))
            cold[b] = 1;
        if (!cold[b] || (f->blocks[b].flags & vir::VirBlockFlagCold))
            continue;
        f->blocks[b].flags |= vir::VirBlockFlagCold;
        marked++;
    }
    ctx->changes += marked;
    return marked;
}

} // namespace vir
