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
 *    the original did not run it);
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

#include "../vir-internal.h"
#include "common/checked-arithmetic.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t HOIST_MOVED = 0x80000000u, HOIST_NO_HOME = 0x7fffffffu,
                   HOIST_WRITERS_MAX = 64, HOIST_CHAIN_MAX = 8, HOIST_OUT = 1,
                   HOIST_IN = 2;
constexpr int64_t HOIST_OFFSET_MAX = int64_t{1} << 40;

struct Hoist {
    vir::Function *f;
    uint32_t *home;                                     /* f->scratch */
    uint32_t *in_loop, *queue, *order, *runs, *rebuild; /* per block */
    uint32_t stamp;
    std::array<uint32_t, HOIST_WRITERS_MAX> writers;
    uint32_t writer_count;
};

uint32_t hoist_home(const Hoist *H, uint32_t v)
{
    return H->home[v] & ~HOIST_MOVED;
}

bool hoist_dominates(const Hoist *H, uint32_t a, uint32_t b)
{
    const vir::Block *x = &H->f->blocks[a], *y = &H->f->blocks[b];

    return x->preorder <= y->preorder && y->preorder <= x->preorder_last;
}

bool hoist_is_inside(const Hoist *H, uint32_t v)
{
    uint32_t b = hoist_home(H, v);

    return b != HOIST_NO_HOME && H->in_loop[b] == H->stamp;
}

/* v is an iconst: its value */
bool hoist_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(c->b | static_cast<uint64_t>(c->c) << 32);
    return true;
}

/* the bytes an access reads or writes, 0: not known */
uint32_t hoist_access_bytes(const vir::Function *f, const vir::Insn *in)
{
    vir::Type t = in->type;

    if (in->op == vir::Op::Store)
        t = f->insns[in->b].type;
    if (t == vir::Type::I32 || t == vir::Type::I64)
        return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    return vir::type_size(t);
}

/* address v as a root value and constant offsets; false: an offset out of reach */
bool hoist_address(const vir::Function *f, uint32_t v, uint32_t *root,
                   int64_t *off)
{
    int64_t k = 0, sum = 0;

    while (f->insns[v].op == vir::Op::Ptradd &&
           hoist_constant(f, f->insns[v].b, &k)) {
        if (!common::checked_add(sum, k, &sum))
            return false;
        if (sum <= -HOIST_OFFSET_MAX || sum >= HOIST_OFFSET_MAX)
            return false;
        v = f->insns[v].a;
    }
    *root = v;
    *off = sum;
    return true;
}

/* the loop's stores into H->writers; false: something else may write memory, or too many stores */
bool hoist_writers_collect(Hoist *H, uint32_t count)
{
    const vir::Function *f = H->f;

    H->writer_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[H->queue[i]];

        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            vir::Op op = f->insns[v].op;

            if (!(vir::opcode_info(op).effects &
                  (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) &&
                op != vir::Op::Barrier && op != vir::Op::VaArg &&
                op != vir::Op::VaStart)
                continue;
            if (op != vir::Op::Store || H->writer_count == HOIST_WRITERS_MAX)
                return false;
            H->writers[H->writer_count++] = v;
        }
    }
    return true;
}

/* no store of the loop may write the w bytes at root + off that a load reads */
bool hoist_bytes_unwritten(const Hoist *H, uint32_t root, int64_t off,
                           int64_t w, uint32_t tag)
{
    const vir::Function *f = H->f;

    for (uint32_t i = 0; i < H->writer_count; i++) {
        const vir::Insn *in = &f->insns[H->writers[i]];
        uint32_t r = 0;
        int64_t o = 0, sw = hoist_access_bytes(f, in);

        if (!vir::may_alias(tag, vir::access_tag(in)))
            continue; /* (a store of another C type: SPEC 7.2) */
        if (!sw || !hoist_address(f, in->a, &r, &o) || r != root ||
            !(o + sw <= off || off + w <= o))
            return false;
    }
    return true;
}

/* load v's address as constant offsets from a value outside the loop: the additions inside the
   loop into chain; false: it is not */
bool hoist_chain(const Hoist *H, uint32_t v,
                 std::array<uint32_t, HOIST_CHAIN_MAX> *chain, uint32_t *n)
{
    const vir::Function *f = H->f;
    uint32_t x = f->insns[v].a;
    int64_t k = 0;

    *n = 0;
    while (hoist_is_inside(H, x)) {
        const vir::Insn *in = &f->insns[x];

        if (in->op != vir::Op::Ptradd || *n == chain->size() ||
            !hoist_constant(f, in->b, &k))
            return false;
        (*chain)[(*n)++] = x;
        x = in->a;
    }
    return true;
}

/* v leaves its block for the end of block pre (the block it is in then is where it came from) */
void hoist_move(Hoist *H, uint32_t v, uint32_t pre)
{
    if (!(H->home[v] & HOIST_MOVED))
        H->rebuild[hoist_home(H, v)] |= HOIST_OUT;
    H->home[v] = pre | HOIST_MOVED;
    H->rebuild[pre] |= HOIST_IN;
}

/* the loads of the loop (H->queue[0..count)) that move, into pre */
bool hoist_loop_move(Hoist *H, uint32_t header, uint32_t pre, uint32_t count)
{
    vir::Function *f = H->f;
    uint32_t ncd = VIR_BLOCK_NONE;
    bool any = false, inner_cycle = false;

    /* the blocks that dominate every block with a back edge, an exit edge or no successor: the
       dominator chain from their common dominator up to the header */
    for (uint32_t i = 0; i < count; i++) {
        uint32_t b = H->queue[i], t = vir::block_terminator(f, b);
        vir::OperandIterator it;
        const uint32_t *o = nullptr;
        bool leaves = false, successors = false;

        if (!t)
            return false;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
        while ((o = vir::operand_iterator_next(&it))) {
            successors = true;
            leaves = leaves || *o == header || H->in_loop[*o] != H->stamp;
            /* (blocks are numbered so that an edge to a lower or the same number closes a cycle) */
            inner_cycle =
                inner_cycle ||
                (*o != header && H->in_loop[*o] == H->stamp && *o <= b);
        }
        if (!leaves && successors)
            continue;
        if (ncd == VIR_BLOCK_NONE) {
            ncd = b;
            continue;
        }
        for (uint32_t a = b; a != ncd;) {
            if (a > ncd) {
                a = f->blocks[a].immediate_dominator;
            } else {
                ncd = f->blocks[ncd].immediate_dominator;
            }
        }
    }
    if (ncd == VIR_BLOCK_NONE)
        return false;
    for (uint32_t x = ncd;; x = f->blocks[x].immediate_dominator) {
        H->runs[x] = H->stamp;
        if (x == header || x == f->blocks[x].immediate_dominator)
            break;
    }
    std::copy(H->queue, H->queue + count, H->order);
    std::sort(H->order, H->order + count,
              [](uint32_t a, uint32_t b) { return a < b; });
    for (uint32_t i = 0; i < count; i++) {
        uint32_t b = H->order[i];
        const vir::Block *k = &f->blocks[b];

        if (H->runs[b] != H->stamp)
            continue;
        /* an inner cycle may never end (`while (k != 7) k = k * 3 + 1;`): a load behind it is
           not one the program certainly reaches, so only the header's loads move */
        if (inner_cycle && b != header)
            continue;
        for (uint32_t v = k->first + k->parameter_count;
             v < k->first + k->insn_count; v++) {
            const vir::Insn *in = &f->insns[v];
            std::array<uint32_t, HOIST_CHAIN_MAX> chain;
            uint32_t nc = 0, root = 0;
            int64_t off = 0, w = 0;

            if (in->op != vir::Op::Load || (in->flags & vir::VirInsnFlagVol) ||
                (H->home[v] & HOIST_MOVED) ||
                !(w = hoist_access_bytes(f, in)) ||
                !hoist_chain(H, v, &chain, &nc) ||
                !hoist_address(f, in->a, &root, &off) ||
                !hoist_bytes_unwritten(H, root, off, w, vir::access_tag(in)))
                continue;
            for (uint32_t c = 0; c < nc; c++)
                hoist_move(H, chain[c], pre);
            hoist_move(H, v, pre);
            any = true;
        }
    }
    return any;
}

/* the loop of header h: its blocks into H->queue, in_loop marked with a new stamp, the block in
   front of it in *pre; the count, 0: no loop to work on */
uint32_t hoist_loop_find(Hoist *H, uint32_t h, uint32_t *pre)
{
    const vir::Function *f = H->f;
    const vir::Block *hb = &f->blocks[h];
    uint32_t n = 1, latches = 0, outside = VIR_BLOCK_NONE, outside_count = 0;

    H->stamp++;
    H->in_loop[h] = H->stamp;
    H->queue[0] = h;
    if (hb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr))
        return 0;
    for (uint32_t j = 0; j < hb->predecessor_count; j++) {
        uint32_t p = f->extra[hb->predecessor_first + j];

        if (!hoist_dominates(H, h, p)) {
            if (p >= h)
                return 0; /* (an edge into a loop with two entries) */
            continue;
        }
        latches++;
        if (H->in_loop[p] != H->stamp) {
            H->in_loop[p] = H->stamp;
            H->queue[n++] = p;
        }
    }
    if (!latches)
        return 0;
    for (uint32_t i = 1; i < n; i++) {
        const vir::Block *k = &f->blocks[H->queue[i]];

        for (uint32_t j = 0; j < k->predecessor_count; j++) {
            uint32_t p = f->extra[k->predecessor_first + j];

            if (H->in_loop[p] == H->stamp)
                continue;
            H->in_loop[p] = H->stamp;
            H->queue[n++] = p;
        }
    }
    for (uint32_t i = 1; i < n; i++)
        if (!hoist_dominates(H, h, H->queue[i]))
            return 0; /* (entered in the middle) */
    for (uint32_t j = 0; j < hb->predecessor_count; j++) {
        uint32_t p = f->extra[hb->predecessor_first + j];

        if (H->in_loop[p] != H->stamp) {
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

/* one round over the loops, innermost first; whether anything moved (and the edit's result) */
bool hoist_round(vir::Function *f, vir::PassContext *ctx, bool *failed)
{
    vir::Context *x = vir::context_get();
    Hoist H = {};
    uint32_t nb = f->block_count;
    bool any = false;

    if (!vir::dominators_build(f))
        return false;
    H.f = f;
    H.home = f->scratch;
    H.in_loop = x->bs[6];
    H.queue = x->bs[7];
    H.order = x->bs[8];
    H.runs = x->bs[9];
    H.rebuild = x->bs[10];
    for (uint32_t b = 0; b < nb; b++)
        H.in_loop[b] = H.runs[b] = H.rebuild[b] = 0;
    for (uint32_t v = 0; v < f->insn_count; v++)
        H.home[v] = HOIST_NO_HOME;
    for (uint32_t b = 0; b < nb; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++)
            H.home[v] = b;
    /* a later header is the inner one */
    for (uint32_t h = nb; h-- > 1;) {
        uint32_t pre = 0, count = hoist_loop_find(&H, h, &pre);

        if (!count || !hoist_writers_collect(&H, count))
            continue;
        any = hoist_loop_move(&H, h, pre, count) || any;
    }
    if (!any)
        return false;
    uint32_t values = f->insn_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);

        if (!H.rebuild[b])
            continue;
        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++)
            ed.copy(v);
        for (uint32_t v = first + np; v < t; v++)
            if (!(H.home[v] & HOIST_MOVED))
                ed.copy(v);
        if (H.rebuild[b] & HOIST_IN)
            for (uint32_t v = f->constant_count; v < values; v++)
                if ((H.home[v] & HOIST_MOVED) && hoist_home(&H, v) == b)
                    ed.copy(v);
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    *failed = !ed.finish();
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
