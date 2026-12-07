/*
 * The simplifier's loads across blocks (the port of codegen/vir/load-forwarding.cpp).
 *
 * The memory state of value numbering ends at every join and at every store.  A second table
 * keeps each load by base and constant offset for the blocks it dominates; a later load of the
 * same bytes is that value when nothing that may write them lies between the two.  "Between" is
 * by position in block order (canon's, which the pre-IR's was): a path from the first load L1
 * (after its last execution) to the second, L2, never visits a block before L1's (one that L1's
 * block does not dominate leads back through L1), and it passes L2's position only inside a
 * loop that holds L2 and not L1, since it must come back by a retreating edge.  So the positions
 * to check are those after L1 up to L2, or up to the end of the outermost such loop: a load in a
 * loop is the one before the loop when the loop writes nothing there, which is what hoisting it
 * would give.  Loops are the ranges of retreating edges; ranges that overlap without nesting
 * become one loop (`loop_is_merged`), which is always checked whole.
 *
 * What may write: a store, unless it is to the same base at an offset range apart from the
 * load's (the same value plus different constants are different addresses), and everything
 * else that starts a new memory state, which may write anything.
 */
#include "simplify-internal.h"

namespace vir::simplify
{

/* a = base + off: a value or a slot, and the constant offsets added to it */
void address_decompose(const State *S, uint32_t a, Address *A)
{
    const vir::Function *f = S->f;
    uint64_t off = 0;
    int64_t k;

    a = S->resolve(a);
    for (int hop = 0; hop < 16; hop++) {
        const vir::Insn *in = &f->insns[a];

        if (in->op != vir::Op::Ptradd || S->is_constant(a) ||
            !value_integer_constant(S, S->resolve(in->b), &k))
            break;
        off += static_cast<uint64_t>(k);
        a = S->resolve(in->a);
    }
    A->slot = f->insns[a].op == vir::Op::Slotaddr && S->is_constant(a);
    if (A->slot) {
        off += static_cast<uint64_t>(f->insns[a].b) |
               static_cast<uint64_t>(f->insns[a].c) << 32;
        a = f->insns[a].a;
    }
    A->base = a;
    A->off = static_cast<int64_t>(off);
}

namespace
{

/* nothing at positions (lo, hi] may write the w bytes at A */
bool bytes_are_unwritten(const State *S, uint32_t lo, uint32_t hi,
                         const Address *A, int64_t w)
{
    const vir::Function *f = S->f;
    uint32_t i = 0, n = S->writer_count;

    while (i < n) { /* the first writer after lo */
        uint32_t m = i + (n - i) / 2;

        if (S->positions[S->writers[m]] <= lo)
            i = m + 1;
        else
            n = m;
    }
    for (n = 0; i < S->writer_count && S->positions[S->writers[i]] <= hi;
         i++, n++) {
        const vir::Insn *in = &f->insns[S->writers[i]];
        Address B;

        if (n == FAR_LOAD_WRITERS_MAX || in->op != vir::Op::Store)
            return false;
        address_decompose(S, in->a, &B);
        auto sw = static_cast<int64_t>(access_bytes(f, in));
        if (B.base != A->base || B.slot != A->slot ||
            B.off <= -FAR_LOAD_OFFSET_MAX || B.off >= FAR_LOAD_OFFSET_MAX ||
            !(B.off + sw <= A->off || A->off + w <= B.off))
            return false;
    }
    return true;
}

bool insn_may_write(vir::Op op)
{
    return (vir::opcode_info(op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) ||
           op == vir::Op::Barrier || op == vir::Op::VaArg ||
           op == vir::Op::VaStart;
}

} // namespace

/* positions, writers and loops for far_load_find (the blocks in their order) */
void far_load_init(State *S)
{
    const vir::Function *f = S->f;
    uint32_t n = f->block_count, pos = 0, sp = 0, nl = 0, *stk = S->stack;
    uint32_t *iend = stk + n;

    for (uint32_t b = 0; b < n; b++) {
        uint32_t terminator = vir::block_terminator(f, b);

        for (uint32_t q = S->first[b];; q = S->next[q]) {
            uint32_t x = q;

            if (!q)
                x = terminator;
            if (!x)
                break;
            if (S->resolve(x) == x) {
                S->positions[x] = ++pos;
                if (insn_may_write(f->insns[x].op))
                    S->writers[S->writer_count++] = x;
            }
            if (!q)
                break;
        }
        S->block_end_positions[b] = pos;
        /* the last block a retreating edge comes from */
        iend[b] = NONE;
        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t r = f->extra[f->blocks[b].predecessor_first + j];

            if (r >= b && (iend[b] == NONE || r > iend[b]))
                iend[b] = r;
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        while (sp && S->loop_end[stk[sp - 1]] < i)
            sp--;
        if (iend[i] != NONE) {
            if (sp && S->loop_end[stk[sp - 1]] < iend[i]) {
                /* it leaves the open loops it ends after: one loop with each of them */
                for (uint32_t k = sp; k-- > 0 && S->loop_end[stk[k]] < iend[i];)
                    S->loop_end[stk[k]] = iend[i],
                    S->loop_is_merged[stk[k]] = 1;
            } else {
                S->loop_start[nl] = i, S->loop_end[nl] = iend[i];
                S->loop_is_merged[nl] = 0;
                S->loop_parent[nl] = NONE;
                if (sp)
                    S->loop_parent[nl] = stk[sp - 1];
                stk[sp++] = nl++;
            }
        }
        S->loop_innermost[i] = NONE;
        if (sp)
            S->loop_innermost[i] = stk[sp - 1];
    }
}

/* load q of the bytes at A: the table's entry for them, and whether its load (an earlier one in
 * a dominating block) still holds at q */
ValueEntry *far_load_find(State *S, uint32_t q, const Address *A, bool *ok)
{
    const vir::Function *f = S->f;
    const vir::Insn *in = &f->insns[q];
    uint32_t slot = 0;

    if (A->slot)
        slot = 0x100;
    ValueEntry key = {
        .opcode = vir::Op::Load,
        .type = in->type,
        .flags = static_cast<uint32_t>((in->flags & (3 | vir::VirInsnFlagMs)) |
                                       slot),
        .a = A->base,
        .b = static_cast<uint32_t>(static_cast<uint64_t>(A->off)),
        .c = static_cast<uint32_t>(static_cast<uint64_t>(A->off) >> 32),
        .generation = 0,
        .value = 0,
        .far_load = true};
    ValueEntry *t = value_table_lookup(S, &key);
    uint32_t l1 = t->value, hi = S->positions[q];

    *ok = false;
    if (!l1) {
        *t = key; /* (the caller sets the value and logs it) */
        return t;
    }
    if (!S->positions[l1] || S->positions[l1] >= S->positions[q] ||
        S->resolve(l1) != l1 || f->insns[l1].op != vir::Op::Load)
        return t;
    uint32_t ia = S->block_of[l1];
    for (uint32_t l = S->loop_innermost[S->block_of[q]]; l != NONE;
         l = S->loop_parent[l]) {
        if (S->loop_start[l] <= ia && !S->loop_is_merged[l])
            break; /* it holds l1 too: round it is through l1 again */
        if (S->block_end_positions[S->loop_end[l]] > hi)
            hi = S->block_end_positions[S->loop_end[l]];
    }
    *ok = bytes_are_unwritten(S, S->positions[l1], hi, A,
                              static_cast<int64_t>(access_bytes(f, in)));
    return t;
}

} // namespace vir::simplify
