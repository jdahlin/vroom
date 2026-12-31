/*
 * loops.c: the loop forest as ranges of the block array (SPEC-vir.md 15.5), built by
 * vir_loops_build for the register allocator and the lowerings.
 *
 * The spec gives the forest to vir_canon (22.5), which does not build it yet; until it does, callers
 * (the lowerings' function.c in arch/a64/vir and arch/x64/vir, viralloc) call vir_loops_build themselves,
 * after vir_canon, and this file is the stand-in with the interface the forest will keep (vir_loops).
 *
 * A loop is a range [head, end] of blocks: for every edge s -> t with t <= s the range t..s.  An edge
 * back in the array need not be on a cycle: the editing layer puts new blocks at the end, and what they
 * jump to may be a join that runs once.  The register allocator goes through the blocks in order and
 * needs a range for such an edge too (block_ranges_build); a pass that asks how often a block runs
 * does not (loops_build).  Ranges
 * with the same head are one loop (the largest end).  Ranges that overlap partially are merged into
 * one, so the result is a properly nested forest; on irreducible control flow a merged range has
 * several entries and its head is only its first block.  Cost: two passes over the predecessor lists, a
 * sort of the loops, one pass over the blocks.  The scratch is per thread; the result is valid
 * until the next call of the same function on that thread.
 */
#include <algorithm>
#include "common/literal.h"
#include "vir-internal.h"
#include "vir/loops.h"

namespace vir
{

struct LoopArrays {
    vir::Loop *l;
    uint32_t *inner, *stk;
    uint32_t (*rng)[2];
    /* cycles_find: when a block was reached (from 1; 0: not yet), the edge to follow next, the blocks
       on the way, those without a cycle yet, and the result */
    uint32_t *reached, *edge, *way, *open, *cycle;
};
/* the results of loops_build and of block_ranges_build: the allocator holds the one while its weights
   (block_frequencies) take the other */
static thread_local LoopArrays cycle_arrays, range_arrays;

static void arrays_init(LoopArrays &t)
{
    if (t.l)
        return;
    t.l = static_cast<vir::Loop *>(port::vreserve(
        static_cast<size_t>(vir::MAX_BLK) * sizeof(vir::Loop), "vir: loops"));
    t.inner = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(vir::MAX_BLK) * 4, "vir: loops"));
    t.stk = static_cast<uint32_t *>(
        port::vreserve(static_cast<size_t>(vir::MAX_BLK) * 4, "vir: loops"));
    t.rng = static_cast<uint32_t (*)[2]>(
        port::vreserve(static_cast<size_t>(vir::MAX_BLK) * 8, "vir: loops"));
    for (uint32_t **array : {&t.reached, &t.edge, &t.way, &t.open, &t.cycle})
        *array = static_cast<uint32_t *>(port::vreserve(
            static_cast<size_t>(vir::MAX_BLK) * 4, "vir: loops"));
}

/* cycle[b]: one number for all blocks that lead to b and to which b leads (the strongly connected
   components, by Tarjan's algorithm, over the predecessor lists: the same ones either way) */
static void cycles_find(const vir::Function *f, LoopArrays &t)
{
    uint32_t *lowest = t.cycle; /* until a block's number is known */
    uint32_t clock = 0, ways = 0, opens = 0;

    std::fill(t.reached, t.reached + f->block_count, 0);
    for (uint32_t root = 0; root < f->block_count; root++) {
        if (t.reached[root])
            continue;
        t.way[ways++] = root;
        while (ways) {
            const uint32_t b = t.way[ways - 1];
            const vir::Block &k = f->blocks[b];

            if (!t.reached[b]) {
                t.reached[b] = lowest[b] = ++clock;
                t.edge[b] = 0;
                t.open[opens++] = b;
            }
            if (t.edge[b] < k.predecessor_count) {
                const uint32_t p = f->extra[k.predecessor_first + t.edge[b]];
                if (!t.reached[p]) {
                    t.way[ways++] = p; /* and this edge again behind it */
                    continue;
                }
                t.edge[b]++;
                if (t.reached[p] != vir::BLOCK_NONE)
                    lowest[b] = std::min(lowest[b], lowest[p]);
                continue;
            }
            ways--;
            if (lowest[b] != t.reached[b])
                continue;
            uint32_t member = 0;
            do {
                member = t.open[--opens];
                t.reached[member] = vir::BLOCK_NONE;
                t.cycle[member] = b;
            } while (member != b);
        }
    }
}

static bool ranges_build(vir::Function *f, vir::Loops *lp, LoopArrays &t,
                         bool only_cycles)
{
    uint32_t n = f->block_count, sp = 0, nl = 0;

    arrays_init(t);
    uint32_t (*st)[2] = t.rng;
    lp->loops = t.l;
    lp->inner = t.inner;
    lp->count = 0;
    if (!vir::cfg_build(f))
        return false;
    if (only_cycles)
        cycles_find(f, t);
    /* phase 1: per head (in block order, so ranges arrive sorted by start) the largest
	 * back-edge source; a range that ends inside the open one on top and continues past
	 * it overlaps partially and is merged, which can make the top overlap its parent */
    for (uint32_t b = 0; b < n; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t e = vir::BLOCK_NONE;

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            if (p >= b && (!only_cycles || t.cycle[p] == t.cycle[b]) &&
                (e == vir::BLOCK_NONE || p > e))
                e = p;
        }
        if (e == vir::BLOCK_NONE)
            continue;
        while (sp && st[sp - 1][1] < b) {
            sp--;
            t.l[nl++] = VCC_LITERAL(vir::Loop, st[sp][0], st[sp][1],
                                    vir::BLOCK_NONE, 0);
        }
        if (sp && st[sp - 1][1] < e) {
            st[sp - 1][1] = e;
            while (sp >= 2 && st[sp - 2][1] < st[sp - 1][1]) {
                st[sp - 2][1] = st[sp - 1][1];
                sp--;
            }
            continue;
        }
        st[sp][0] = b;
        st[sp][1] = e;
        sp++;
    }
    while (sp) {
        sp--;
        t.l[nl++] =
            VCC_LITERAL(vir::Loop, st[sp][0], st[sp][1], vir::BLOCK_NONE, 0);
    }
    std::sort(t.l, t.l + nl, [](const vir::Loop &x, const vir::Loop &y) {
        return x.head < y.head;
    });
    /* phase 2: parents, depths and each block's innermost loop */
    sp = 0;
    for (uint32_t b = 0, i = 0; b < n; b++) {
        while (sp && t.l[t.stk[sp - 1]].end < b)
            sp--;
        while (i < nl && t.l[i].head == b) {
            t.l[i].parent = sp ? t.stk[sp - 1] : vir::BLOCK_NONE;
            t.l[i].depth = sp + 1;
            t.stk[sp++] = i++;
        }
        t.inner[b] = sp ? t.stk[sp - 1] : vir::BLOCK_NONE;
    }
    lp->count = nl;
    return true;
}

bool loops_build(vir::Function *f, vir::Loops *lp)
{
    return ranges_build(f, lp, cycle_arrays, true);
}

bool block_ranges_build(vir::Function *f, vir::Loops *lp)
{
    return ranges_build(f, lp, range_arrays, false);
}

} // namespace vir
