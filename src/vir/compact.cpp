/*
 * vir_function_compact: what a pass that only rewrites operands and turns
 * instructions into nops calls before it returns (DESIGN-vir-optimizer.md 3).
 * Two sweeps in place instead of a second vir_canon (which costs a dominator
 * tree and a copy): mark the constants still used, then shift the block
 * region over the nops, renumbering operands through f->scratch.  The order of
 * constants (by first use) and of instructions stays, so the result is
 * canonical again, and no block, edge or terminator moves: f->valid stays
 * (predecessor lists hold block ids; idom, pre and post do not change).
 *
 * The input is canonical except that instructions in the block region may be
 * nops (block parameters are never nops).  Block ranges are contiguous and in
 * block order, as vir_canon makes them.
 */
#include <algorithm>
#include "common/keep-extremum.h"

#include "vir-internal.h"
#include "vir/pass.h"
#include "common/span.h"

constexpr auto VIR_COMPACT_NONE = 0xffffffffu;

namespace vir
{

/* the kept constants to their new indices tmp[i] (below nconst, any order): each chain of
 * displaced constants followed once; bit 31 of tmp marks a constant already picked up */
static void constant_permute(vir::Function *f, uint32_t *tmp, uint32_t nconst)
{
    constexpr uint32_t taken = 1u << 31;

    for (uint32_t i = 1; i < nconst; i++) {
        uint32_t at = i;
        vir::Insn carried = f->insns[i];

        if (tmp[i] == VIR_COMPACT_NONE || (tmp[i] & taken))
            continue;
        for (;;) {
            uint32_t to = tmp[at];

            tmp[at] |= taken;
            if (to == at) {
                f->insns[to] = carried;
                break;
            }
            vir::Insn displaced = f->insns[to];

            f->insns[to] = carried;
            if (tmp[to] == VIR_COMPACT_NONE || (tmp[to] & taken))
                break;
            carried = displaced;
            at = to;
        }
    }
    for (uint32_t i = 1; i < nconst; i++)
        if (tmp[i] != VIR_COMPACT_NONE)
            tmp[i] &= ~taken;
}

uint32_t function_compact(vir::Function *f)
{
    uint32_t *tmp = f->scratch, nins = f->insn_count,
             nconst = f->constant_count, nc = 1, k = 0;
    uint32_t q = 0;

    if (!nconst || nconst > nins || !f->block_count)
        return 0;
    for (uint32_t i = 0; i < nins; i++)
        tmp[i] = VIR_COMPACT_NONE;
    /* 1. the constants an instruction still uses, numbered in the order of their first use (a
          pass that removed a use may have changed that order, which canonical form fixes) */
    tmp[0] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];

        for (uint32_t i = kb->first; i < kb->first + kb->insn_count && i < nins;
             i++) {
            vir::Insn y = f->insns[i];
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            if (y.op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, &y, false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p >= 1 && *p < nconst && tmp[*p] == VIR_COMPACT_NONE)
                    tmp[*p] = nc++;
        }
    }
    /* 2. the new index of every kept value */
    bool moved = false;

    for (uint32_t i = 1; i < nconst; i++)
        if (tmp[i] != i)
            moved = true;
    k = nc;
    for (const auto &block : f->blocks_range()) {
        const vir::Block *kb = &block;

        for (uint32_t i = kb->first; i < kb->first + kb->insn_count && i < nins;
             i++)
            if (f->insns[i].op != vir::Op::Nop)
                tmp[i] = k++;
    }
    if (k == nins && !moved) /* nothing to drop or reorder */
        return 0;
    /* 3. the source locations: a run starts at its first instruction that is kept */
    if (f->location_count) {
        uint32_t nl = 0;

        q = nconst;
        for (const auto &location :
             common::vspan(f->locations, f->location_count)) {
            vir::Location r = location;

            common::keep_max(q, r.first);
            while (q < nins && tmp[q] == VIR_COMPACT_NONE)
                q++;
            if (q >= nins)
                break;
            if (nl && f->locations[nl - 1].first == tmp[q])
                nl--; /* the earlier run lost all its instructions */
            if (nl && f->locations[nl - 1].source_location == r.source_location)
                continue;
            f->locations[nl].first = tmp[q];
            f->locations[nl].source_location = r.source_location;
            nl++;
        }
        f->location_count = nl;
    }
    /* 3a. the debug values: before the first kept instruction from theirs on (a block ends in a
           kept terminator), their value renumbered, a removed one none (D5a) */
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count)) {
        q = d.before;
        while (q < nins && tmp[q] == VIR_COMPACT_NONE)
            q++;
        if (q < nins)
            d.before = tmp[q];
        if (d.value) {
            if (d.value < nins && tmp[d.value] != VIR_COMPACT_NONE) {
                d.value = tmp[d.value];
            } else {
                d.value = 0;
            }
        }
    }
    /* 4. move the constants, then the block instructions, renumbering operands (never reading ins[] of a
	      value, so that overwriting an old slot is safe: kept values only move down) */
    constant_permute(f, tmp, nconst);
    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Block *kb = &f->blocks[b];
        uint32_t o = 0, end = kb->first + kb->insn_count;

        for (uint32_t i = kb->first; i < end && i < nins; i++) {
            vir::Insn y = f->insns[i];
            vir::OperandIterator it;
            uint32_t *p = nullptr;

            if (y.op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, &y, false);
            while ((p = vir::operand_iterator_next(&it))) {
                if (*p < nins && tmp[*p] != VIR_COMPACT_NONE) {
                    *p = tmp[*p];
                } else {
                    *p = 0;
                }
            }
            f->insns[tmp[i]] = y;
            o++;
        }
        kb->insn_count = o;
    }
    /* block starts: the first kept instruction's new index (an empty range cannot occur: a block ends in a terminator) */
    {
        uint32_t at = nc;

        for (auto &block : f->blocks_range()) {
            block.first = at;
            at += block.insn_count;
        }
    }
    f->insn_count = k;
    f->constant_count = nc;
    vir::constant_table_rebuild(f);
    return nins - k;
}

} // namespace vir
