/*
 * The natural loop of a header, with the block in front of it: what hoist-loop-loads and
 * hoist-loop-constants both start from.  A header, the blocks that reach a back edge to it without
 * passing through it, and one block in front of it (the preheader) that ends in a `br` to the
 * header alone.  Needs the dominators (vir::dominators_build).
 */
#pragma once
#include "vir/alias.h"
#include "vir/vir.h"

namespace vir
{

/* what a round adds to header parameter p that is `next` in the round after: a constant but 0 */
inline bool loop_step(const vir::Function *f, uint32_t p, uint32_t next,
                      int64_t *step)
{
    const vir::Insn &in = f->insns[next];

    if ((in.op != vir::Op::Add && in.op != vir::Op::Ptradd &&
         in.op != vir::Op::Sub) ||
        in.a != p || !vir::alias::signed_constant(f, in.b, step) || !*step ||
        *step == INT64_MIN)
        return false;
    if (in.op == vir::Op::Sub)
        *step = -*step;
    return true;
}

struct LoopFinder {
    vir::Function *f = nullptr;
    /* per block: the stamp of the loop it is in; the loop's blocks */
    uint32_t *in_loop = nullptr, *queue = nullptr;
    uint32_t stamp = 0;

    bool dominates(uint32_t a, uint32_t b) const
    {
        return vir::block_dominates(f, a, b);
    }

    /* v does not change in the loop found last: a constant, or made outside it */
    bool is_outside(uint32_t v) const
    {
        return v < f->constant_count ||
               in_loop[vir::block_holding(f, v)] != stamp;
    }

    /* the loop of header h: its blocks into queue, in_loop marked with a new stamp, the block in
       front of it in *pre; the count, 0: no loop to work on */
    uint32_t find(uint32_t h, uint32_t *pre)
    {
        const vir::Block *hb = &f->blocks[h];
        uint32_t n = 1, latches = 0, outside = vir::BLOCK_NONE,
                 outside_count = 0;

        stamp++;
        in_loop[h] = stamp;
        queue[0] = h;
        if (hb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr))
            return 0;
        for (uint32_t j = 0; j < hb->predecessor_count; j++) {
            uint32_t p = f->extra[hb->predecessor_first + j];

            if (!dominates(h, p)) {
                if (p >= h)
                    return 0; /* (an edge into a loop with two entries) */
                continue;
            }
            latches++;
            if (in_loop[p] != stamp) {
                in_loop[p] = stamp;
                queue[n++] = p;
            }
        }
        if (!latches)
            return 0;
        for (uint32_t i = 1; i < n; i++) {
            const vir::Block *k = &f->blocks[queue[i]];

            for (uint32_t j = 0; j < k->predecessor_count; j++) {
                uint32_t p = f->extra[k->predecessor_first + j];

                if (in_loop[p] == stamp)
                    continue;
                in_loop[p] = stamp;
                queue[n++] = p;
            }
        }
        for (uint32_t i = 1; i < n; i++)
            if (!dominates(h, queue[i]))
                return 0; /* (entered in the middle) */
        for (uint32_t j = 0; j < hb->predecessor_count; j++) {
            uint32_t p = f->extra[hb->predecessor_first + j];

            if (in_loop[p] != stamp) {
                outside = p;
                outside_count++;
            }
        }
        if (outside_count != 1 ||
            (f->blocks[outside].flags & vir::VirBlockFlagLpad))
            return 0;
        uint32_t t = vir::block_terminator(f, outside);

        if (!t || f->insns[t].op != vir::Op::Br)
            return 0;
        *pre = outside;
        return n;
    }
};

/* the loop's blocks hold no call, atomic, barrier or asm (a pinned value would have to live
   across it); const_calls: calls whose result depends on their arguments alone may be there */
inline bool loop_is_plain(const vir::Function *f, const LoopFinder &finder,
                          uint32_t count, bool const_calls = false)
{
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[finder.queue[i]];

        for (uint32_t v = k->first;
             v < vir::block_terminator(f, finder.queue[i]); v++)
            if (!(const_calls && f->insns[v].op == vir::Op::Call &&
                  (f->insns[v].flags & vir::VirInsnFlagCallConst)) &&
                vir::opcode_info(f->insns[v].op).effects &
                    (vir::VirEffectC | vir::VirEffectA | vir::VirEffectT))
                return false;
    }
    return true;
}

/* no other loop inside the loop of header h: a block of it with a back edge to another block */
inline bool loop_is_innermost(const LoopFinder &finder, uint32_t h,
                              uint32_t count)
{
    const vir::Function *f = finder.f;

    for (uint32_t i = 1; i < count; i++) {
        const vir::Block *k = &f->blocks[finder.queue[i]];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            if (finder.dominates(finder.queue[i], p))
                return false;
        }
    }
    return finder.queue[0] == h;
}

} // namespace vir
