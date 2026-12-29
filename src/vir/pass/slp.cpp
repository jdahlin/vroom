/*
 * slp (from -O2; x86-64): what straight code computes several times alike is computed once, in the
 * lanes of vectors.
 *
 *     v2 = load.8 p                       v2:f64x2 = load.8 p
 *     v3 = fmul v2, v0                    v3 = fmul v2, (v0, v0)
 *     store.8 q, v3                =>     store.8 q, v3
 *     v4 = load.8 p+8
 *     v5 = fmul v4, v0
 *     store.8 q+8, v5
 *
 * Two doubles or longs, four floats or ints, or two floats: the lower half of a vector, an x and a
 * y, which is loaded and stored as 8 bytes and whose upper lanes nothing reads (so no division,
 * which would be slow in them).  It starts from
 *   - stores side by side in memory,
 *   - two floats joined to one number of 8 bytes, a class of two that is copied or returned,
 *   - two compares of floats of which both have to hold, or one (`a.x < b.x && a.y < b.y`: whether
 *     two rectangles overlap), also when the second is behind a branch on the first: one compare
 *     and one branch, where the processor guessed each,
 *   - two numbers that a loop carries round, the bounds of points or a sum of each coordinate
 *     (below), and
 *   - the terms of a sum of doubles (`s + f(x) + f(y)`: the sum itself keeps its order), and
 *   - the terms of a sum of integers, which has none (`v[0] + v[1] + ... + v[7]`, a round of an
 *     unrolled loop): the vectors are added, their lanes and what is left at the end,
 * and goes from their values back to the operands.  Each set of values, one a lane, is a group:
 *   - one operation, or additions in some lanes and subtractions in the others (a - b is a + -b,
 *     and the signs are one xor),
 *   - loads side by side,
 *   - lanes of other groups in another order, one shuffle,
 *   - lanes of a vector that was there before, or the halves of 8 bytes,
 *   - selects between two such, by compares that are alike, or
 *   - gathered: put together of scalars or constants.
 * A value is in one group at most, and a group serves every reader, so all that starts in a block
 * makes one graph: the butterfly of a Fourier transform stores eight numbers made of the same
 * eight.  A value that something else still reads is taken out of its lane.
 *
 * What hangs together is made when it is fewer instructions than the scalars are (costs below;
 * a division counts for several).  If it is not, the starts that gain least alone are given up
 * and the rest looked at again.
 *
 * Then the block is written again with each group as one instruction.  A group is made where its
 * last member was, or earlier when something reads it before, behind everything that it depends on:
 * its operands and the accesses of the same memory.  When two groups wait for each other there is
 * no such order, and a start is given up likewise.
 *
 * Within a block, between calls and other effects.  A load of what the block stored in smaller
 * pieces is no group: the processor cannot forward those to it.
 *
 * What a loop carries comes first, for one loop at a time:
 *
 *   b1(v1:f32 l, v2:f32 t):                   b1(v1:f32x4 lt):
 *     ...                                       ...
 *     v3 = load.4 p                             v3:f64 = load.8 p
 *     v4 = fmin v1, v3                =>        v4:f32x4 = fmin v1, v3 (two lanes)
 *     v5 = load.4 p+4                           br b1(v4)
 *     v6 = fmin v2, v5                        b2:
 *     br b1(v4, v6)                             l = vextract v4, 0; t = vextract v4, 1
 *
 * The graph starts from what the latch passes for two parameters of the header, and those are lanes
 * in it.  Every use of the two in the loop has to be in the graph, so that nothing is taken out of
 * a vector in it; behind the loop the lanes are taken out once, in the one block that it leaves to.
 *
 * As LLVM's SLP vectorizer, whose graph this is.
 *
 * This file goes through the function's regions; the parts are in slp/.
 */
#include "common/scoped-cleanup.h"
#include "slp/slp-internal.h"

namespace vir
{

namespace slp
{

namespace
{

/* counts the uses of f's values for slp */
uint32_t *slp_begin(Slp *slp, vir::Function *f)
{
    auto *uses =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    if (!uses)
        return nullptr;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            uses[*o]++;
    }
    slp->uses = uses;
    slp->escaped = vir::alias::slots_escaping(f);
    return uses;
}

/* sets slp to the region from its first to its end; false: too many accesses */
bool region_begin(Slp *slp)
{
    const uint32_t count = slp->end - slp->first;
    slp->group_count = slp->carried_count = 0;
    std::fill(slp->group_of, slp->group_of + count, NONE);
    std::fill(slp->in_lanes, slp->in_lanes + count, 0);
    return slp->accesses_find();
}

/* pairs what one loop carries */
bool loop_run(Slp *slp, vir::PassContext *ctx)
{
    vir::Function *f = slp->f;
    if (!f->has_loops || !vir::dominators_build(f))
        return false;
    common::AutoFree in_loop = static_cast<uint32_t *>(
        calloc(size_t{f->block_count} * 2, sizeof(uint32_t)));
    common::AutoFree uses = slp_begin(slp, f);
    if (!uses || !in_loop)
        return false;
    LoopFinder finder = {
        .f = f, .in_loop = in_loop, .queue = in_loop + f->block_count};
    for (uint32_t h = f->block_count; h-- > 1;)
        if (slp->loop_find(finder, h) && region_begin(slp) &&
            slp->carried_find())
            return slp->carried_make(ctx);
    return false;
}

/* the regions of every block */
bool blocks_run(Slp *slp, vir::PassContext *ctx)
{
    vir::Function *f = slp->f;
    const uint32_t block_count = f->block_count;
    common::AutoFree uses = slp_begin(slp, f);
    common::AutoFree loop_first =
        static_cast<uint32_t *>(calloc(block_count, sizeof(uint32_t)));
    if (!uses || !loop_first)
        return false;
    loops_note(f, loop_first);
    vir::Editor ed(f);
    bool changed = false, chained = false;
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        uint32_t copied = old.first;
        bool rebuilt = false;

        for (uint32_t v = old.first + old.parameter_count; v < end;) {
            uint32_t to = v;
            while (to < end && !is_boundary(f->insns[to]) &&
                   to - v < REGION_MAX)
                to++;
            slp->first = v, slp->end = to, slp->loop_first = loop_first[b];
            v = to + (to == v);
            if (slp->end - slp->first < 4)
                continue;
            if (!region_begin(slp))
                continue;
            slp->block = b, slp->chain = {};
            slp->starts_find();
            if (!slp->start_count || !slp->choose())
                continue;
            if (!rebuilt)
                ed.block_restart(b);
            rebuilt = changed = true;
            for (; copied < slp->first; copied++)
                ed.copy(copied);
            slp->place(&ed);
            copied = to;
            ctx->changes += slp->group_count;
            if (slp->chain_is_made()) {
                slp->chain_end(&ed);
                copied = end;
                chained = true;
            }
        }
        for (; rebuilt && copied < end; copied++)
            ed.copy(copied);
    }
    if (!changed || !ed.finish())
        return false;
    if (chained)
        vir::join_blocks_run(f, ctx);
    vir::dead_values_remove(f);
    return true;
}

} // namespace

static bool run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::target_traits(f).slp || ctx->no_vectors ||
        (f->flags & vir::VirFunctionFlagFenv) || !vir::cfg_build(f))
        return false;
    common::AutoFree words = static_cast<uint32_t *>(
        malloc(size_t{3} * REGION_MAX * sizeof(uint32_t)));
    common::AutoFree state = static_cast<uint8_t *>(malloc(REGION_MAX));
    common::AutoFree groups =
        static_cast<Group *>(malloc(GROUPS_MAX * sizeof(Group)));
    common::AutoFree slp = static_cast<Slp *>(malloc(sizeof(Slp)));
    if (!words || !state || !groups || !slp)
        return false;
    *slp = Slp{.f = f,
               .groups = groups,
               .group_of = words,
               .in_lanes = words + REGION_MAX,
               .access_of = words + size_t{2} * REGION_MAX,
               .state = state,
               .aligned_accesses = ctx->aligned_accesses};
    bool changed = false;
    for (uint32_t i = 0; i < LOOPS_MAX && loop_run(slp, ctx); i++) {
        changed = true;
        if (!vir::cfg_build(f))
            return true;
    }
    return blocks_run(slp, ctx) || changed;
}

} // namespace slp

bool slp_run(vir::Function *f, vir::PassContext *ctx)
{
    return slp::run(f, ctx);
}

} // namespace vir
