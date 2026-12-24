/*
 * Blocks in reverse postorder (not a pass): what the pre-IR's virbuild_block_order_compute gave
 * after a pass that made or redirected blocks (unroll's early exits, condition-merge's threaded
 * jumps).  Depth first from the entry, an invoke's unwind block before its normal one; then the
 * blocks renumbered and canon again (which keeps the order: each block comes after its
 * immediate dominator).  A block it does not reach is left where canon puts it.
 */
#include "../vir-internal.h"
#include "vir/pass.h"
#include "port/reserve.h"

namespace vir::block_order
{

namespace
{

thread_local vir::Block *placed_blocks;

} // namespace

} // namespace vir::block_order

namespace vir
{

/* the blocks in this order, all of them: what names a block follows (canon is the caller's).  bs[3]
   then has each old block's place */
void blocks_reorder(vir::Function *f, const uint32_t *order)
{
    using vir::block_order::placed_blocks;

    const uint32_t n = f->block_count;
    uint32_t *renumbered = vir::context_get()->bs[3];

    if (!placed_blocks)
        placed_blocks = static_cast<vir::Block *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_BLK) * sizeof(vir::Block),
            "vir: block order"));
    for (uint32_t i = 0; i < n; i++) {
        renumbered[order[i]] = i;
        placed_blocks[i] = f->blocks[order[i]];
    }
    for (uint32_t i = 0; i < n; i++) {
        f->blocks[i] = placed_blocks[i];
        const vir::Block *k = &f->blocks[i];

        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {
            vir::OperandIterator it;

            if (f->insns[q].op == vir::Op::Nop)
                continue;
            vir::operand_iterator_init(&it, f, &f->insns[q], true);
            for (uint32_t *p = nullptr; (p = vir::operand_iterator_next(&it));)
                if (*p < n)
                    *p = renumbered[*p];
        }
    }
    /* a labeladdr names its block too, from the constant region */
    for (uint32_t q = 0; q < f->constant_count; q++)
        if (f->insns[q].op == vir::Op::Labeladdr && f->insns[q].a < n)
            f->insns[q].a = renumbered[f->insns[q].a];
    vir::analyses_invalidate(f);
}

bool blocks_reverse_postorder(vir::Function *f)
{
    vir::Context *x = vir::context_get();
    uint32_t n = f->block_count, *stack = x->bs[0], *iterator = x->bs[1],
             *order = x->bs[2], *renumbered = x->bs[3], *seen = x->bs[4],
             *off = x->bs[5], *succ = x->sc;
    uint32_t sp = 0, m = 0, count = 0;

    /* each block's successors listed once (a switch's d targets are not scanned again each
       time the walk comes back to it) */
    if (!vir::cfg_build(f) || !vir::successors_build(f, off, succ))
        return false;
    for (uint32_t b = 0; b < n; b++)
        seen[b] = 0;
    seen[0] = 1;
    stack[sp] = 0, iterator[sp++] = 0;
    while (sp) {
        uint32_t b = stack[sp - 1], k = iterator[sp - 1],
                 ns = off[b + 1] - off[b];

        if (k < ns) {
            /* (an invoke's unwind target first, as the pre-IR walked it) */
            uint32_t j = k, t = vir::block_terminator(f, b);
            if (f->insns[t].op == vir::Op::Invoke)
                j = ns - 1 - k;
            t = succ[off[b] + j];

            iterator[sp - 1]++;
            if (!seen[t]) {
                seen[t] = 1;
                stack[sp] = t, iterator[sp++] = 0;
            }
            continue;
        }
        renumbered[count++] = b; /* postorder, for now */
        sp--;
    }
    for (uint32_t i = count; i-- > 0;)
        order[m++] = renumbered[i];
    if (m != n)
        return true; /* (a block it did not place: left in canon's order) */
    vir::blocks_reorder(f, order);
    return vir::canon(f);
}

} // namespace vir
