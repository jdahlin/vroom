/*
 * hoist-loop-loads (doc/PLAN-vir-passes.md): a load whose bytes nothing in the loop writes moves
 * in front of the loop, with the constant-offset address it reads through.
 *
 *     do {                              t = s->hash_shift; u = s->hash_mask;
 *         h = (h << s->hash_shift) ^ c;     do {
 *         h &= s->hash_mask;         =>         h = (h << t) ^ c; h &= u;
 *         s->ins_h = h;                         s->ins_h = h;
 *     } while (--n);                        } while (--n);
 *
 * zlib's deflate_fast insert loop loaded nine fields of `s` each round, which clang keeps in
 * registers (the forwarding of loads across blocks makes a load the one before the loop only
 * when there is one).
 *
 * A natural loop (a header, the blocks that reach a back edge to it without passing through it)
 * with one block in front of it, the preheader, that ends in a `br` to the header alone.  A load of
 * the loop moves to the end of the preheader (in front of its `br`) when
 *  - it is not volatile and of a scalar type, and its address is constant offsets from a value
 *    defined outside the loop, a frame slot's too (one whose address escapes, which promotion
 *    leaves: a count a call wrote through a pointer, read as a loop's bound);
 *  - its block dominates every block of the loop that has a back edge, an edge out of the loop or
 *    no successor (a `ret`), so it runs whenever the loop is entered (the load cannot trap where
 *    the original did not run it); the edge out of a header whose test is known to hold the first time
 *    does not count (loop_first_round_runs).  Or its bytes can be read wherever the function is, in
 *    a frame slot or an object that a reference leads to (vir::alias::is_readable);
 *  - the loop has no call, atomic, barrier, asm, memcpy or memset, and no store that may write its
 *    bytes.  A store is taken to write the bytes unless it is a store to the same base value at a
 *    disjoint constant offset or its alias tag is another nonzero one than the load's
 *    (`vir::may_alias`, SPEC 7.2: C's type-based aliasing, tag 0 is any type); a store through
 *    any other pointer stops the move.  More than
 *    HOIST_WRITERS_MAX stores in a loop: nothing moves.
 * Loops are taken innermost first, so a load leaves a nest one loop at a time: a load that an inner
 * loop moved into its preheader is a candidate of the outer loop in the next round (the pass runs
 * up to `budget` rounds), while the address additions an outer load needs are taken from there at
 * once.  -fno-hoist-loop-loads leaves the pass out.
 *
 * Scratch: f->scratch is per value its block (HOIST_NO_HOME for a constant) and, in bit 31,
 * whether the pass moved it; a moved value's block is the preheader it goes to.  The context's
 * block arrays: 6 the loop a block is in (a stamp), 7 and 8 the loop's blocks as found and sorted,
 * 9 the blocks that dominate every exit (a stamp), 10 per block: bit 0 an instruction goes out,
 * bit 1 one comes in.  The blocks that change are rebuilt on the editing layer (vir/edit.h): an
 * instruction that goes out is left out of its block, one that comes in is copied at the end of
 * the preheader's body (in order of value number, which keeps definitions before uses).
 */
#include <algorithm>
#include <array>

#include "loop-motion.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

struct Hoist : LoopMotion {
    uint32_t *order{}; /* per block */
};

/* b is where the header's test goes on in the loop, and nothing else goes there */
bool is_body(const Hoist *hoist, uint32_t header, uint32_t b)
{
    const vir::Function *f = hoist->f;
    const vir::Insn &branch = f->insns[vir::block_terminator(f, header)];

    return (branch.b == b || branch.c == b) &&
           f->blocks[b].predecessor_count == 1;
}

/* the loads of the loop (H->queue[0..count)) that move, into pre */
bool hoist_loop_move(Hoist *hoist, uint32_t header, uint32_t pre,
                     uint32_t count)
{
    vir::Function *f = hoist->f;
    bool any = false, inner_cycle = false;

    uint32_t without = vir::BLOCK_NONE;
    if (loop_first_round_runs(hoist, header, pre))
        without = header;
    if (!hoist_runs_mark(hoist, header, count, without, &inner_cycle))
        return false;
    std::copy(hoist->queue, hoist->queue + count, hoist->order);
    std::sort(hoist->order, hoist->order + count,
              [](uint32_t a, uint32_t b) { return a < b; });
    for (uint32_t i = 0; i < count; i++) {
        uint32_t b = hoist->order[i];
        const vir::Block *k = &f->blocks[b];

        bool is_certain = hoist->runs[b] == hoist->stamp;
        /* an inner cycle may never end (`while (k != 7) k = k * 3 + 1;`): a load behind it is
           not one the program certainly reaches, so only the header's loads move */
        if (inner_cycle && b != header &&
            !(without == header && is_body(hoist, header, b)))
            is_certain = false;
        for (uint32_t v = k->first + k->parameter_count;
             v < k->first + k->insn_count; v++) {
            const vir::Insn *in = &f->insns[v];
            std::array<uint32_t, HOIST_CHAIN_MAX> chain = {};
            uint32_t nc = 0, root = 0;
            int64_t off = 0, w = 0;

            if (in->op != vir::Op::Load || (in->flags & vir::VirInsnFlagVol) ||
                (hoist->home[v] & HOIST_MOVED) ||
                !(w = hoist_access_bytes(f, in)) ||
                !hoist_chain(hoist, v, &chain, &nc) ||
                !hoist_address(f, in->a, &root, &off) ||
                !hoist_bytes_unwritten(hoist, root, off, w,
                                       vir::access_tag(in)) ||
                (!is_certain &&
                 !vir::alias::is_readable(f, in->a, static_cast<uint64_t>(w))))
                continue;
            if (!is_certain)
                f->insns[v].c = 0; /* (what it says of its value) */
            for (uint32_t c = 0; c < nc; c++)
                motion_move(hoist, chain[c], pre);
            motion_move(hoist, v, pre);
            any = true;
        }
    }
    return any;
}

/* one round over the loops, innermost first; whether anything moved (and the edit's result) */
bool hoist_round(vir::Function *f, vir::PassContext *ctx, bool *failed)
{
    vir::Context *x = vir::context_get();
    Hoist hoist = {};
    uint32_t nb = f->block_count;
    bool any = false;

    if (!vir::dominators_build(f))
        return false;
    hoist_values_home(&hoist, f, ctx);
    hoist.order = x->bs[8];
    motion_begin(&hoist, x->bs[10]);
    /* a later header is the inner one */
    for (uint32_t h = nb; h-- > 1;) {
        uint32_t pre = 0, count = hoist.find(h, &pre);

        if (!count || !hoist_writers_collect(&hoist, count))
            continue;
        any = hoist_loop_move(&hoist, h, pre, count) || any;
    }
    if (!any)
        return false;
    *failed = !motion_apply(&hoist, ctx);
    return true;
}

} // namespace

bool hoist_loop_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    for (uint32_t round = 0; round < std::max<uint32_t>(ctx->budget, 1);
         round++) {
        bool failed = false;

        if (!hoist_round(f, ctx, &failed))
            break;
        changed = true;
        if (failed)
            break;
    }
    return changed;
}

} // namespace vir
