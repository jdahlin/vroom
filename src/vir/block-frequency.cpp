/*
 * block-frequency.cpp: how often each block runs, from the control flow (include/vir/block-frequency.h).
 *
 * One walk over the blocks in their order, which is a reverse postorder: a block has what the edges from
 * the blocks before it bring, 32 times that where it is the head of a loop, and shares it among the edges
 * out of it.  Edges back bring nothing: the 32 stands for them.  The numbers are integers, the same on
 * every host.
 */
#include "vir-internal.h"
#include "vir/block-frequency.h"
#include "vir/loops.h"

#include <algorithm>

namespace vir
{

namespace
{

/* as LLVM's 124 of 128 for the edge back */
constexpr uint64_t LOOP_ROUNDS = 32;
/* an edge the source or a trap behind it says is seldom taken: as LLVM's 1 of 2000 */
constexpr uint64_t SELDOM = 2048;
constexpr uint64_t FREQUENCY_MAX = uint64_t{1} << 56;

/* how much seldomer than its block an edge out of loop `inner` to block `to` is taken: 1 for one that
   stays in it */
uint64_t rounds_left(const vir::Loops &loops, uint32_t inner, uint32_t to)
{
    uint64_t rounds = 1;
    while (inner != vir::BLOCK_NONE &&
           (to < loops.loops[inner].head || to > loops.loops[inner].end)) {
        rounds = std::min(rounds * LOOP_ROUNDS, FREQUENCY_MAX);
        inner = loops.loops[inner].parent;
    }
    return rounds;
}

/* edge number `at` out of a block that ends in `last` is seldom taken */
bool is_seldom(const vir::Function *f, const vir::Insn &last, uint32_t at,
               uint32_t to)
{
    if (last.op == vir::Op::Brif &&
        (last.flags & (at ? vir::VirInsnFlagLikely : vir::VirInsnFlagUnlikely)))
        return true;
    return f->blocks[to].flags & vir::VirBlockFlagCold;
}

} // namespace

bool block_frequencies(vir::Function *f, uint64_t *frequency)
{
    vir::Context *x = vir::context_get();
    uint32_t *offsets = x->bs[0], *successors = x->sc;
    vir::Loops loops{};

    if (!vir::loops_build(f, &loops) ||
        !vir::successors_build(f, offsets, successors))
        return false;
    std::fill_n(frequency, f->block_count, uint64_t{0});
    frequency[0] = BLOCK_FREQUENCY_ENTRY;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t inner = loops.inner[b];
        if (inner != vir::BLOCK_NONE && loops.loops[inner].head == b)
            frequency[b] = std::min(frequency[b] * LOOP_ROUNDS, FREQUENCY_MAX);
        const uint32_t first = offsets[b], end = offsets[b + 1];
        if (first == end)
            continue;
        const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
        /* the seldom edges first; the others share what is left */
        uint64_t left = frequency[b];
        uint32_t shares = 0;
        for (uint32_t i = first; i < end; i++) {
            const uint32_t to = successors[i];
            const uint64_t rounds = rounds_left(loops, inner, to);
            if (rounds == 1 && !is_seldom(f, last, i - first, to)) {
                shares++;
                continue;
            }
            uint64_t part = frequency[b] / rounds;
            if (rounds == 1)
                part = frequency[b] / SELDOM;
            part = std::min(part, left);
            /* (a block that only leaves is no part of the loop's rounds) */
            if (end - first == 1)
                part = left;
            left -= part;
            if (to > b)
                frequency[to] = std::min(frequency[to] + part, FREQUENCY_MAX);
        }
        for (uint32_t i = first; i < end && shares; i++) {
            const uint32_t to = successors[i];
            if (to > b && rounds_left(loops, inner, to) == 1 &&
                !is_seldom(f, last, i - first, to))
                frequency[to] =
                    std::min(frequency[to] + left / shares, FREQUENCY_MAX);
        }
    }
    return true;
}

} // namespace vir
