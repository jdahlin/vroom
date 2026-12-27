/*
 * dead-branches (from -O1): a branch whose two ways do nothing and meet again with the same values
 * is a jump to where they meet.
 *
 *     b1: brif c, b2, b4                   b1: br b4
 *     b2: d = icmp.sgt x, 90
 *         brif d, b4, b3             =>
 *     b3: br b4
 *     b4:
 *
 * What a computed `&&`, `||` or `?:` leaves when nothing reads its result, as in a call that was
 * inlined (Misc/lowercase): the parameter of b4 that nothing reads goes first (dead-params), the
 * branch then, and with it the loop around it (delete-loops).  LLVM's aggressive dead code
 * elimination.
 *
 * A way is a chain of blocks that end in br, WAY_MOST at most, whose instructions may all be left
 * out (value_removable).  A value made on it has no reader behind the meeting point: that is
 * reached past it too.  Branches are taken from the last block up, so that the inner of two is a
 * jump when the outer is looked at.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t WAY_MOST = 8, ROUNDS_MOST = 8;

/* the blocks that a way out of a branch comes to, and the br that enters each (0: the branch) */
struct Way {
    std::array<uint32_t, WAY_MOST> blocks = {};
    std::array<uint32_t, WAY_MOST> entered_by = {};
    uint32_t count = 0;
};

/* b's instructions may all be left out, and b ends in br: that br, or 0 */
uint32_t passed_through(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const uint32_t end = vir::block_terminator(f, b);

    if (!end || f->insns[end].op != vir::Op::Br ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return 0;
    for (uint32_t v = k.first + k.parameter_count; v < end; v++)
        if (!vir::value_removable(f, v))
            return 0;
    return end;
}

Way way_from(const vir::Function *f, uint32_t b)
{
    Way way;
    uint32_t by = 0;

    while (way.count < WAY_MOST) {
        way.blocks[way.count] = b;
        way.entered_by[way.count++] = by;
        by = passed_through(f, b);
        if (!by)
            break;
        b = f->insns[by].a;
    }
    return way;
}

/* the branches x and y, to block b (0: the branch both start from, which passes nothing), pass
   the same values */
bool pass_the_same(const vir::Function *f, uint32_t x, uint32_t y, uint32_t b)
{
    const uint32_t count = f->blocks[b].parameter_count;

    if (!count)
        return true;
    if (!x || !y)
        return false;
    for (uint32_t i = 0; i < count; i++)
        if (f->extra[f->insns[x].c + i] != f->extra[f->insns[y].c + i])
            return false;
    return true;
}

/* the branch that ends in `end` is a br where its ways meet with the same values */
bool branch_drop(vir::Function *f, uint32_t end)
{
    const vir::Insn in = f->insns[end];
    const Way one = way_from(f, in.b), other = way_from(f, in.c);

    for (uint32_t i = 0; i < one.count; i++)
        for (uint32_t j = 0; j < other.count; j++) {
            const uint32_t x = one.entered_by[i], y = other.entered_by[j];

            if (one.blocks[i] != other.blocks[j])
                continue;
            if (!pass_the_same(f, x, y, one.blocks[i]))
                return false;
            vir::Insn jump = {
                .op = vir::Op::Br, .type = vir::Type::Void, .a = one.blocks[i]};
            /* (x stays where another way goes through it: a list of its own) */
            if (const uint32_t count = f->blocks[jump.a].parameter_count; count)
                jump.c = vir::extra_add(f, &f->extra[f->insns[x].c], count);
            if (x && y) /* (both go back in a loop that ends) */
                jump.flags = f->insns[x].flags & f->insns[y].flags;
            f->insns[end] = jump;
            return true;
        }
    return false;
}

} // namespace

bool dead_branches_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t round = 0; round < ROUNDS_MOST; round++) {
        uint32_t dropped = 0;

        if (vir::dead_values_remove(f))
            changed = true;
        if (vir::dead_params_run(f, ctx))
            changed = true;
        for (uint32_t b = f->block_count; b-- > 0;) {
            const uint32_t end = vir::block_terminator(f, b);

            if (end && f->insns[end].op == vir::Op::Brif && branch_drop(f, end))
                dropped++;
        }
        if (!dropped)
            break;
        ctx->changes += dropped;
        changed = true;
        if (!vir::canon(f))
            return true;
    }
    return changed;
}

} // namespace vir
