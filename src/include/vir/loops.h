/*
 * The loops of a function as ranges of its block array (SPEC-vir.md 15.5): for the register
 * allocator, the lowerings, and the passes that ask how deep in loops a block is.
 */
#pragma once
#include "vir/vir.h"

namespace vir
{

struct Loop {
    uint32_t head, end; /* blocks [head, end] */
    uint32_t parent;    /* enclosing loop, vir::BLOCK_NONE at the top */
    uint32_t depth;     /* 1 for an outermost loop */
};
struct Loops {
    vir::Loop *
        loops; /* in order of head (an enclosing loop before the loops inside it) */
    uint32_t count;
    uint32_t *
        inner; /* per block: its innermost loop, vir::BLOCK_NONE outside loops */
};
/* every edge to the same or an earlier block that is on a cycle makes the range target..source;
 * of two partially overlapping ranges the first is extended to the end of the second */
bool loops_build(vir::Function *f, vir::Loops *lp);
/* ... every such edge, on a cycle or not: for the register allocator and the lowerings, which go
 * through the blocks in order */
bool block_ranges_build(vir::Function *f, vir::Loops *lp);

} // namespace vir
