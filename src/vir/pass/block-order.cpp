/*
 * Blocks in reverse postorder (not a pass): what the pre-IR's virbuild_block_order_compute gave
 * after a pass that made or redirected blocks (unroll's early exits, condition-merge's threaded
 * jumps).  Depth first from the entry, an invoke's unwind block before its normal one; then the
 * blocks renumbered and canon again (which keeps the order: each block comes after its
 * immediate dominator).  A block it does not reach is left where canon puts it.
 *
 * The blocks of a loop are together, behind its header: a loop is a range of blocks (loops.cpp),
 * and depth first alone puts what follows a loop in front of its body, where it would count as part
 * of the loop, for the allocator and the passes, and keep the layout from turning the loop round.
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
            static_cast<size_t>(vir::MAX_BLK) * sizeof(vir::Block),
            "vir: block order"));
    for (uint32_t i = 0; i < n; i++) {
        renumbered[order[i]] = i;
        placed_blocks[i] = f->blocks[order[i]];
    }
    for (uint32_t i = 0; i < n; i++) {
        f->blocks[i] = placed_blocks[i];
        const vir::Block *k = &f->blocks[i];

        for (uint32_t q = k->first; q < k->first + k->insn_count; q++) {

            if (f->insns[q].op == vir::Op::Nop)
                continue;
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[q], true);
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

namespace
{

/* the loops of the blocks in an order in which only back edges go backwards: a loop is named by
   its header */
struct LoopGroups {
    vir::Function *f;
    const uint32_t *place; /* per block: its place in the order */
    uint32_t *worklist;
    uint32_t *loop;   /* per block: its innermost loop, a header's own */
    uint32_t *parent; /* per header: the loop around */
    uint32_t *next, *first, *last; /* the members of each loop in order */

    uint32_t around(uint32_t b) const
    {
        if (loop[b] == b)
            return parent[b];
        return loop[b];
    }

    uint32_t outermost(uint32_t b) const
    {
        uint32_t l = loop[b];
        while (parent[l] != vir::BLOCK_NONE)
            l = parent[l];
        return l;
    }

    /* the predecessors of b that are behind header h in the order, a latch of h itself too */
    void predecessors_add(uint32_t b, uint32_t h, uint32_t *count)
    {
        const vir::Block &k = f->blocks[b];
        for (uint32_t j = 0; j < k.predecessor_count; j++) {
            const uint32_t p = f->extra[k.predecessor_first + j];
            const uint32_t l = loop[p];
            if (place[p] <= place[h] || l == h ||
                (l != vir::BLOCK_NONE && outermost(p) == h))
                continue;
            if (l == vir::BLOCK_NONE) {
                loop[p] = h;
                worklist[(*count)++] = p;
            } else {
                const uint32_t inner = outermost(p);
                parent[inner] = h;
                worklist[(*count)++] = inner;
            }
        }
    }

    /* the loop of header h, whose inner loops are known */
    void find(uint32_t h)
    {
        const vir::Block &k = f->blocks[h];
        bool is_header = false;
        for (uint32_t j = 0; j < k.predecessor_count; j++)
            is_header = is_header ||
                        place[f->extra[k.predecessor_first + j]] >= place[h];
        if (!is_header)
            return;
        /* (a block of an irreducible region that is in another loop already stays there) */
        if (loop[h] != vir::BLOCK_NONE)
            return;
        loop[h] = h;
        uint32_t count = 0;
        predecessors_add(h, h, &count);
        while (count)
            predecessors_add(worklist[--count], h, &count);
    }
};

/* the n blocks of order with each loop's together, behind its header; order stays as it is when
   some edge that goes forward would go backwards */
void loops_group(vir::Function *f, uint32_t *order, uint32_t n)
{
    vir::Context *x = vir::context_get();
    uint32_t *place = x->bs[3];
    LoopGroups groups = {.f = f,
                         .place = place,
                         .worklist = x->bs[0],
                         .loop = x->bs[1],
                         .parent = x->bs[4],
                         .next = x->bs[5],
                         .first = x->bs[6],
                         .last = x->bs[7]};
    for (uint32_t i = 0; i < n; i++) {
        place[order[i]] = i;
        groups.loop[i] = groups.parent[i] = vir::BLOCK_NONE;
        groups.next[i] = groups.first[i] = vir::BLOCK_NONE;
    }
    for (uint32_t i = n; i-- > 0;)
        groups.find(order[i]);
    uint32_t outside = vir::BLOCK_NONE;
    for (uint32_t i = 0; i < n; i++) {
        const uint32_t b = order[i], l = groups.around(b);
        uint32_t *last = &outside;
        if (l != vir::BLOCK_NONE)
            last = &groups.last[l];
        if (l != vir::BLOCK_NONE && groups.first[l] == vir::BLOCK_NONE)
            groups.first[l] = b;
        else if (*last != vir::BLOCK_NONE)
            groups.next[*last] = b;
        *last = b;
    }
    uint32_t *grouped = x->bs[0], count = 0;
    for (uint32_t b = order[0]; b != vir::BLOCK_NONE;) {
        grouped[count++] = b;
        if (groups.first[b] != vir::BLOCK_NONE) {
            b = groups.first[b];
            continue;
        }
        while (b != vir::BLOCK_NONE && groups.next[b] == vir::BLOCK_NONE)
            b = groups.around(b);
        if (b != vir::BLOCK_NONE)
            b = groups.next[b];
    }
    if (count != n)
        return;
    uint32_t *position = x->bs[1];
    for (uint32_t i = 0; i < n; i++)
        position[grouped[i]] = i;
    for (uint32_t b = 0; b < n; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t j = 0; j < k.predecessor_count; j++) {
            const uint32_t p = f->extra[k.predecessor_first + j];
            if (place[p] < place[b] && position[p] > position[b])
                return;
        }
    }
    memcpy(order, grouped, static_cast<size_t>(n) * sizeof *order);
}

/* b is a loop's header, or a block that only jumps to one */
bool enters_a_loop(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const vir::Insn &first = f->insns[k.first];

    if (k.insn_count == 1 && first.op == vir::Op::Br)
        b = first.a;
    const vir::Block &to = f->blocks[b];
    for (uint32_t j = 0; j < to.predecessor_count; j++)
        if (vir::block_dominates(f, b, f->extra[to.predecessor_first + j]))
            return true;
    return false;
}

/* the way to `past` goes round the loop the other way enters: its block is in front of the loop
   then, and what it passes on is not kept over the loop */
bool passes_a_loop(const vir::Function *f, uint32_t past, uint32_t entry)
{
    const vir::Block &k = f->blocks[past];

    return k.insn_count == 1 && f->insns[k.first].op == vir::Op::Br &&
           !enters_a_loop(f, past) && enters_a_loop(f, entry);
}

} // namespace

bool blocks_reverse_postorder(vir::Function *f)
{
    vir::Context *x = vir::context_get();
    uint32_t n = f->block_count, *stack = x->bs[0], *iterator = x->bs[1],
             *order = x->bs[2], *renumbered = x->bs[3], *seen = x->bs[4],
             *off = x->bs[5], *succ = x->sc;
    uint32_t sp = 0, m = 0, count = 0;

    /* each block's successors listed once (a switch's d targets are not scanned again each
       time the walk comes back to it) */
    if (!vir::cfg_build(f) || !vir::dominators_build(f) ||
        !vir::successors_build(f, off, succ))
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
            if (f->insns[t].op == vir::Op::Invoke ||
                (f->insns[t].op == vir::Op::Brif && ns == 2 &&
                 passes_a_loop(f, succ[off[b]], succ[off[b] + 1])))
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
    loops_group(f, order, n);
    bool moves = false;
    for (uint32_t b = 0; b < n; b++)
        moves = moves || order[b] != b;
    if (!moves)
        return true;
    vir::blocks_reorder(f, order);
    return vir::canon(f);
}

} // namespace vir
