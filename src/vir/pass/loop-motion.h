/*
 * Values moved out of a loop, to the end of the block in front of it: what hoist-loop-loads and
 * hoist-loop-values share once they have chosen them.
 */
#pragma once
#include "loop-accesses.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

struct LoopMotion : LoopAccesses {
    static constexpr uint32_t OUT = 1, IN = 2;
    uint32_t *rebuild =
        nullptr; /* per block: whether values leave it, or come */
};

inline void motion_begin(LoopMotion *motion, uint32_t *rebuild)
{
    motion->rebuild = rebuild;
    for (uint32_t b = 0; b < motion->f->block_count; b++)
        rebuild[b] = 0;
}

/* v leaves its block for the end of block pre (the block it is in then is where it came from) */
inline void motion_move(LoopMotion *motion, uint32_t v, uint32_t pre)
{
    if (!(motion->home[v] & HOIST_MOVED))
        motion->rebuild[hoist_home(motion, v)] |= LoopMotion::OUT;
    motion->home[v] = pre | HOIST_MOVED;
    motion->rebuild[pre] |= LoopMotion::IN;
}

/* the function with the moved values where they went; false: it could not be rebuilt */
inline bool motion_apply(const LoopMotion *motion, vir::PassContext *ctx)
{
    vir::Function *f = motion->f;
    const uint32_t values = f->insn_count, blocks = f->block_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);

        if (!motion->rebuild[b])
            continue;
        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++)
            ed.copy(v);
        for (uint32_t v = first + np; v < t; v++)
            if (!(motion->home[v] & HOIST_MOVED))
                ed.copy(v);
        /* (in order of number, which keeps definitions before uses) */
        if (motion->rebuild[b] & LoopMotion::IN)
            for (uint32_t v = f->constant_count; v < values; v++)
                if ((motion->home[v] & HOIST_MOVED) &&
                    hoist_home(motion, v) == b)
                    ed.copy(v);
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
