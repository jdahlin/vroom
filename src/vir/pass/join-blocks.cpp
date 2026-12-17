/*
 * join-blocks (doc/PLAN-vir-passes.md P3, the port of codegen/vir/cfg.cpp's
 * virbuild_straight_blocks_join): a block ending in br takes in its successor when no other
 * block reaches that one, as inlining leaves behind; the lowerings fuse a compare with its
 * branch or select only within a block.  As on the pre-IR, the successor is never the entry,
 * a landing pad or a block with parameters, and a function that takes a label's address is
 * left alone.  The first pass on the editing layer (vir/edit.h): each block that takes in a
 * chain of successors is rebuilt once, its own instructions but the br, then each successor's.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* whether t, the target of b's br, can become b's tail */
bool join_blocks_can_join(const vir::Function *f, uint32_t b, uint32_t t,
                          const uint32_t *taken)
{
    const vir::Block *k = &f->blocks[t];
    const uint32_t *edges = taken + 2 * f->block_count; /* (join_blocks_run) */

    return t != b && t != 0 && t < f->block_count && !taken[t] &&
           edges[t] == 1 && !k->parameter_count &&
           !(k->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr));
}

/* the br that ends b and goes to a block that can join it, or 0 */
uint32_t join_blocks_next(const vir::Function *f, uint32_t b,
                          const uint32_t *taken)
{
    uint32_t t = vir::block_terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Br ||
        !join_blocks_can_join(f, b, f->insns[t].a, taken))
        return 0;
    return t;
}

/* how many of the sorted indices gone[0, n) are below v */
uint32_t join_blocks_below(const uint32_t *gone, uint32_t n, uint32_t v)
{
    uint32_t lo = 0, hi = n;

    while (lo < hi) {
        uint32_t m = (lo + hi) / 2;

        if (gone[m] < v) {
            lo = m + 1;
        } else {
            hi = m;
        }
    }
    return lo;
}

/* every join is of a block with the next one in the array (as canonical order makes them: the
   only successor of a block is visited right after it), so the ranges are already contiguous:
   the joining br go, the heads' ranges grow over their tails and the blocks are renumbered.  A
   joining br has no arguments (a tail has no parameters) and no value, so the constants stay
   and every later value moves down by the number of br before it: one sweep, no canon or
   compact */
bool join_blocks_in_place(vir::Function *f, const uint32_t *taken)
{
    uint32_t *renumber = vir::context_get()->auxiliary,
             *moved = renumber + f->block_count, /* value -> its new index */
                 *gone = f->scratch + f->block_count, n = 0, ngone = 0;

    /* the joining br (each the last instruction of the block before a tail) and the new block
       ids; the block array keeps its layout until the sweep is done (the operand iterator reads
       a br's target's parameter count from it) */
    for (uint32_t b = 0; b < f->block_count; b++) {
        if (taken[b]) {
            gone[ngone++] = f->blocks[b].first - 1;
            renumber[b] = n - 1;
        } else {
            renumber[b] = n++;
        }
    }
    /* before the first br nothing moves: only the terminators' block ids change */
    for (uint32_t b = 0; b < f->block_count && f->blocks[b].first < gone[0];
         b++) {
        uint32_t t = vir::block_terminator(f, b);
        vir::OperandIterator it;
        uint32_t *p = nullptr;

        if (t >= gone[0])
            break;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        while ((p = vir::operand_iterator_next(&it)))
            *p = renumber[*p];
    }
    /* from there the instructions down over the br, operands and block ids renamed */
    uint32_t to = gone[0], g = 0;

    for (uint32_t i = gone[0]; i < f->insn_count; i++) {
        if (g < ngone && gone[g] == i) {
            g++;
            continue;
        }
        vir::Insn y = f->insns[i];
        vir::OperandIterator it;
        uint32_t *p = nullptr;

        /* (values first, while the blocks are as they were: a br's list is as long as its
           target's parameters; then block ids, when a switch's stride is read from its
           scrutinee, already moved to its new index) */
        if (g) {
            vir::operand_iterator_init(&it, f, &y, false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p > gone[0])
                    *p = moved[*p];
        }
        moved[i] = to;
        vir::operand_iterator_init(&it, f, &y, true);
        while ((p = vir::operand_iterator_next(&it)))
            *p = renumber[*p];
        f->insns[to++] = y;
    }
    f->insn_count = to;
    /* the blocks: each head's range up to its last tail's end, moved down */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];
        uint32_t end = kb->first + kb->insn_count;

        end -= join_blocks_below(gone, ngone, end);
        if (taken[b]) {
            vir::Block *head = &f->blocks[renumber[b]];

            head->insn_count = end - head->first;
            continue;
        }
        vir::Block k = *kb;

        k.first -= join_blocks_below(gone, ngone, k.first);
        k.insn_count = end - k.first;
        f->blocks[renumber[b]] = k;
    }
    f->block_count = n;
    /* source locations: each run's start moves down; a run of a br alone goes */
    uint32_t nl = 0;

    for (uint32_t r = 0; r < f->location_count; r++) {
        vir::Location l = f->locations[r];

        l.first -= join_blocks_below(gone, ngone, l.first);
        if (nl && f->locations[nl - 1].first == l.first)
            nl--;
        if (nl && f->locations[nl - 1].source_location == l.source_location)
            continue;
        if (l.first < to)
            f->locations[nl++] = l;
    }
    f->location_count = nl;
    /* debug values (D5a): before the instruction after a removed br, the tail's first; values
       move down as operands do */
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count)) {
        d.before -= join_blocks_below(gone, ngone, d.before);
        if (d.value > gone[0])
            d.value -= join_blocks_below(gone, ngone, d.value);
    }
    vir::analyses_invalidate(f);
    return true;
}

/* debug values (D5a): a record before a br that goes is before the tail's first, on through
   tails that are only a br; one sweep, each chain walked once */
void join_records_move(const vir::Editor *ed, uint32_t *moved)
{
    for (auto &d :
         common::vspan(ed->f->debug_values, ed->old_debug_value_count)) {
        uint32_t to = d.before;

        while (moved[to])
            to = moved[to];
        for (uint32_t at = d.before, next = 0; at != to; at = next) {
            next = moved[at];
            moved[at] = to;
        }
        d.before = to;
    }
}

} // namespace

bool join_blocks_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *taken = f->scratch; /* per block: taken in by another */
    bool any = false;

    for (uint32_t v = 1; v < f->constant_count; v++)
        if (f->insns[v].op == vir::Op::Labeladdr)
            return false;
    /* f->scratch: taken[b], then (join_blocks_in_place) the br that go, then edges[b], the
       number of edges into b (what the CFG's predecessor lists would say, without them) */
    uint32_t *edges = taken + 2 * f->block_count;

    for (uint32_t b = 0; b < f->block_count; b++)
        taken[b] = edges[b] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t t = vir::block_terminator(f, b);
        vir::OperandIterator it;
        uint32_t *p = nullptr;

        if (!t)
            return false;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        while ((p = vir::operand_iterator_next(&it)))
            if (*p < f->block_count)
                edges[*p]++;
    }
    for (uint32_t b = 0; b < f->block_count && !any; b++)
        any = join_blocks_next(f, b, taken) != 0;
    if (!any)
        return false;
    /* the chains: taken[t] = 1 for every block that joins the one before it in its chain */
    bool adjacent = true;

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (taken[b])
            continue;
        for (uint32_t from = b, br = 0;
             (br = join_blocks_next(f, from, taken));) {
            uint32_t t = f->insns[br].a;

            if (t != from + 1)
                adjacent = false;
            taken[t] = 1;
            from = t;
            ctx->changes++;
        }
    }
    if (adjacent)
        return join_blocks_in_place(f, taken);
    /* otherwise on the editing layer: each head rebuilt with its chain's instructions */
    vir::Editor ed(f);
    /* (-g: per br that goes, its tail's first instruction) */
    uint32_t *moved = nullptr;

    if (ed.old_debug_value_count) {
        moved = vir::context_get()->debug_joined;
        memset(moved, 0, static_cast<size_t>(f->insn_count) * 4);
    }

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (taken[b])
            continue;
        uint32_t from = b, first = f->blocks[b].first,
                 count = f->blocks[b].insn_count,
                 last = vir::block_terminator(f, b);

        if (f->insns[last].op != vir::Op::Br || !taken[f->insns[last].a] ||
            f->insns[last].a == b)
            continue;
        ed.block_restart(b);
        for (;;) {
            uint32_t br = 0;

            if (f->insns[last].op == vir::Op::Br && f->insns[last].a != from &&
                taken[f->insns[last].a] && edges[f->insns[last].a] == 1)
                br = last;
            for (uint32_t i = first; i < first + count; i++)
                if (i != br && f->insns[i].op != vir::Op::Nop)
                    ed.copy(i);
            if (!br)
                break;
            if (moved)
                moved[br] = f->blocks[f->insns[br].a].first;
            from = f->insns[br].a;
            first = f->blocks[from].first;
            count = f->blocks[from].insn_count;
            last = vir::block_terminator(f, from);
        }
    }
    if (moved)
        join_records_move(&ed, moved);
    return ed.finish();
}

} // namespace vir
