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
            static_cast<size_t>(VIR_MAX_BLK) * sizeof(vir::Block),
            MAP_NORESERVE, "vir: block snapshot"));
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

} // namespace vir::snapshot
