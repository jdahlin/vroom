/*
 * place-blocks (from -O1): the blocks in an order in which only a loop's edges go back.
 *
 *     b1:  brif v1, b2, b4                   b1:  brif v1, b3, b2
 *     b2:  ...                               b2:  brif v2, b3, b5
 *     b3:  ret                      =>       b3:  ...
 *     b4:  brif v2, b2, b3                   ...
 *
 * An edit puts a new block behind all others (vir/edit.h), also one that runs in the middle, as
 * a test that thread-branches copied or a way into a computed goto does.  The register allocator goes through the blocks in order and holds a
 * range of them for a loop (vir/loops.cpp, block_ranges_build): what lives where such an edge goes back to
 * then lives in every block in between, and across the calls there.  CPython's _PyObject_Free saved three
 * registers on each call for a copy of values that a call in its last block does not leave alive.
 *
 * An edge back is a loop's when its target dominates its source.  One into a cycle of several entries is
 * neither; the order is made again there, and stays as it is when it was made before.
 *
 * Behind the rows that make blocks, in front of cold-blocks, which only marks them.
 */
#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* an edge goes back to a block that is no loop's head */
bool is_out_of_order(const vir::Function *f)
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t i = 0; i < k.predecessor_count; i++) {
            const uint32_t from = f->extra[k.predecessor_first + i];
            if (from > b && !vir::block_dominates(f, b, from))
                return true;
        }
    }
    return false;
}

} // namespace

bool place_blocks_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->block_count < 4 || !vir::dominators_build(f) || !is_out_of_order(f))
        return false;
    ctx->changes++;
    return vir::blocks_reverse_postorder(f);
}

} // namespace vir
