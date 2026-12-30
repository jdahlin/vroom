/*
 * The blocks as a CFG pass found them (if-conversion, condition-merge, the trivial parameters):
 * vir::Editor::block_restart empties a block's range in f->blocks, so a pass that reads blocks
 * while it rebuilds them reads this copy.  One per thread, shared: a pass that calls another
 * (vir::parameters_trivial_remove) reads its own copy no more after the call.
 */
#pragma once
#include "../vir-internal.h"
#include "port/reserve.h"

namespace vir::snapshot
{

inline thread_local vir::Block *blocks;

inline void blocks_save(const vir::Function *f)
{
    if (!blocks)
        blocks = static_cast<vir::Block *>(port::vreserve(
            static_cast<size_t>(vir::MAX_BLK) * sizeof(vir::Block),
            "vir: block snapshot"));
    memcpy(blocks, f->blocks,
           static_cast<size_t>(f->block_count) * sizeof(vir::Block));
}

/* b's terminator (its last instruction that is not a constant), 0 none */
inline uint32_t terminator(const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &blocks[b];

    for (uint32_t i = k->first + k->insn_count; i > k->first; i--)
        if (!vir::opcode_is_constant(f->insns[i - 1].op))
            return i - 1;
    return 0;
}

inline uint32_t predecessor(const vir::Function *f, uint32_t b, uint32_t i)
{
    return f->extra[blocks[b].predecessor_first + i];
}

/* the argument br t passes to its target's parameter i */
inline uint32_t br_argument(const vir::Function *f, uint32_t t, uint32_t i)
{
    return f->extra[f->insns[t].c + i];
}

/* b's non-parameter, non-terminator instructions: [*begin, *end) */
inline void block_body(const vir::Function *f, uint32_t b, uint32_t *begin,
                       uint32_t *end)
{
    const vir::Block *k = &blocks[b];
    uint32_t t = terminator(f, b);

    *begin = k->first + k->parameter_count;
    *end = k->first + k->insn_count;
    if (t)
        *end = t;
}

/* e is an edge block: a br alone, no parameters, one predecessor that does not end in br */
inline bool edge_block(const vir::Function *f, uint32_t e)
{
    const vir::Block *k = &blocks[e];
    uint32_t t = terminator(f, e);

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1 ||
        (k->flags & vir::VirBlockFlagAddr) || !t ||
        f->insns[t].op != vir::Op::Br)
        return false; /* (an address-taken block is never bypassed: a labeladdr names it) */
    uint32_t pt = terminator(f, predecessor(f, e, 0));
    return pt && f->insns[pt].op != vir::Op::Br;
}

/* the block an edge to x reaches: behind x when x is an edge block */
inline uint32_t behind(const vir::Function *f, uint32_t x)
{
    if (edge_block(f, x))
        return f->insns[terminator(f, x)].a;
    return x;
}

/* per value: its block (vir::BLOCK_NONE: a constant), in the function's scratch, and how often it is read */
struct ValueUses {
    uint32_t *block_of, *uses;
};

inline thread_local uint32_t *use_counts;

/* of the blocks as blocks_save left them */
inline ValueUses value_uses_count(vir::Function *f)
{
    if (!use_counts)
        use_counts = static_cast<uint32_t *>(
            port::vreserve(static_cast<size_t>(vir::MAX_INS) * sizeof(uint32_t),
                           "vir: uses of a value"));
    const ValueUses of = {.block_of = f->scratch, .uses = use_counts};

    for (uint32_t v = 0; v < f->insn_count; v++)
        of.uses[v] = 0, of.block_of[v] = vir::BLOCK_NONE;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = blocks[b].first;
             i < blocks[b].first + blocks[b].insn_count; i++) {
            of.block_of[i] = b;
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                if (*o < f->insn_count)
                    of.uses[*o]++;
        }
    return of;
}

} // namespace vir::snapshot
