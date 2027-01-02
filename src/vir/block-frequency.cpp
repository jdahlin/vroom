/*
 * block-frequency.cpp: how often each block runs, from the control flow (include/vir/block-frequency.h).
 *
 * A walk over the blocks in their order, which is a reverse postorder: a block has what the edges from the
 * blocks before it bring and shares it among the edges out of it, one part in 32 to each that leaves its loop,
 * the rest by the guesses of vir/branch-prediction.h.
 * The head of a loop has as many times what comes in as makes what leaves the loop the same: 32 for a loop with
 * one exit that each round comes to, 8 with four (LLVM's BlockFrequencyInfo: the loop's scale).  That number is
 * found by a walk over each loop alone, the innermost first.  Edges back bring nothing: the number stands for
 * them.  The numbers are integers, the same on every host.
 */
#include "vir-internal.h"
#include "vir/block-frequency.h"
#include "vir/branch-prediction.h"
#include "vir/loops.h"

#include <algorithm>

namespace vir
{

namespace
{

/* one round in so many goes on where a branch leaves the loop: as LLVM's 124 of 128 for the edge back */
constexpr uint64_t LOOP_ROUNDS = 32;
/* an edge the source or a trap behind it says is seldom taken: as LLVM's 1 of 2000 */
constexpr uint64_t SELDOM = 2048;
constexpr uint64_t FREQUENCY_MAX = uint64_t{1} << 56;
/* a loop's rounds are counted in parts of SCALE_ONE, and are 4096 at most (LLVM's infinite loops) */
constexpr uint64_t SCALE_ONE = 256;
constexpr uint64_t SCALE_MAX = 4096 * SCALE_ONE;

/* edge number `at` out of a block that ends in `last` is seldom taken */
bool is_seldom(const vir::Function *f, const vir::Insn &last, uint32_t at,
               uint32_t to)
{
    if (last.op == vir::Op::Brif &&
        (last.flags & (at ? vir::VirInsnFlagLikely : vir::VirInsnFlagUnlikely)))
        return true;
    return f->blocks[to].flags & vir::VirBlockFlagCold;
}

class Walk
{
  public:
    Walk(const vir::Function *f, const vir::Loops &loops,
         const uint32_t *offsets, const uint32_t *successors,
         uint64_t *frequency, uint64_t *edges)
        : f(f), loops(loops), offsets(offsets), successors(successors),
          frequency(frequency), edges(edges)
    {
        scale.resize(loops.count);
    }

    void run()
    {
        /* (a loop is behind the ones around it) */
        for (uint32_t k = loops.count; k-- > 0;) {
            const vir::Loop &loop = loops.loops[k];
            const uint64_t out = blocks(loop.head, loop.end, k);
            scale[k] = SCALE_MAX;
            if (out)
                scale[k] =
                    std::clamp(vir::BLOCK_FREQUENCY_ENTRY * SCALE_ONE / out,
                               SCALE_ONE, SCALE_MAX);
        }
        if (f->block_count)
            blocks(0, f->block_count - 1, vir::BLOCK_NONE);
    }

  private:
    /* the frequencies of blocks first to last, which are loop `around` or the function, when the first runs once
       as often as the entry: how much leaves them */
    uint64_t blocks(uint32_t first, uint32_t last, uint32_t around)
    {
        uint64_t out = 0;
        std::fill_n(frequency + first, last - first + 1, uint64_t{0});
        frequency[first] = vir::BLOCK_FREQUENCY_ENTRY;
        for (uint32_t b = first; b <= last; b++) {
            /* (loops may share a head) */
            for (uint32_t k = loops.inner[b];
                 k != around && k != vir::BLOCK_NONE &&
                 loops.loops[k].head == b;
                 k = loops.loops[k].parent)
                frequency[b] =
                    std::min(std::min(frequency[b], FREQUENCY_MAX / SCALE_MAX) *
                                 scale[k] / SCALE_ONE,
                             FREQUENCY_MAX);
            out += share(b, last);
        }
        return out;
    }

    /* b's frequency to the edges out of it: how much went past block `last` */
    uint64_t share(uint32_t b, uint32_t last)
    {
        const uint32_t begin = offsets[b], end = offsets[b + 1];
        if (begin == end)
            return 0;
        if (begin + 1 == end) { /* all of it goes one way, wherever that is */
            const uint32_t to = successors[begin];
            if (edges)
                edges[begin] = frequency[b];
            if (to > last)
                return frequency[b];
            if (to > b)
                frequency[to] =
                    std::min(frequency[to] + frequency[b], FREQUENCY_MAX);
            return 0;
        }
        const vir::Insn &jump = f->insns[vir::block_terminator(f, b)];
        const uint32_t inner = loops.inner[b];
        uint32_t staying = 0;
        for (uint32_t i = begin; i < end; i++)
            staying += !leaves(inner, successors[i]) &&
                       !is_seldom(f, jump, i - begin, successors[i]);
        /* the seldom edges first; the others share what is left */
        uint64_t left = frequency[b], out = 0;
        for (int round = 0; round < 2; round++)
            for (uint32_t i = begin; i < end; i++) {
                const uint32_t to = successors[i];
                const bool seldom = is_seldom(f, jump, i - begin, to);
                const bool stays = !seldom && !leaves(inner, to);
                uint64_t part = 0;
                if (stays != (round == 1))
                    continue;
                if (stays && staying == 2 && jump.op == vir::Op::Brif)
                    part = guessed(b, i - begin);
                else if (stays)
                    part = left / staying;
                else if (!staying) /* (a block that only leaves) */
                    part = frequency[b] / (end - begin);
                else if (seldom)
                    part = frequency[b] / SELDOM;
                else
                    part = frequency[b] / LOOP_ROUNDS;
                if (!stays) {
                    part = std::min(part, left);
                    left -= part;
                }
                if (edges)
                    edges[i] = part;
                if (to > last)
                    out += part;
                else if (to > b)
                    frequency[to] =
                        std::min(frequency[to] + part, FREQUENCY_MAX);
            }
        return out;
    }

    /* what of b's frequency goes to its first or second way, both as good for all that the loops say */
    uint64_t guessed(uint32_t b, uint32_t way) const
    {
        const uint32_t first = vir::branch_chance(f, b);

        const uint32_t chance = way ? vir::CHANCE_ONE - first : first;

        return frequency[b] / vir::CHANCE_ONE * chance +
               frequency[b] % vir::CHANCE_ONE * chance / vir::CHANCE_ONE;
    }

    bool leaves(uint32_t inner, uint32_t to) const
    {
        return inner != vir::BLOCK_NONE &&
               (to < loops.loops[inner].head || to > loops.loops[inner].end);
    }

    const vir::Function *f;
    const vir::Loops &loops;
    const uint32_t *offsets, *successors;
    uint64_t *frequency, *edges; /* edges: null when nobody asks */
    common::Owned<common::vector<uint64_t>> scale;
};

} // namespace

bool block_frequencies(vir::Function *f, uint64_t *frequency, uint64_t *edges)
{
    vir::Context *x = vir::context_get();
    vir::Loops loops{};

    if (!vir::loops_build(f, &loops) ||
        !vir::successors_build(f, x->bs[0], x->sc))
        return false;
    Walk(f, loops, x->bs[0], x->sc, frequency, edges).run();
    return true;
}

} // namespace vir
