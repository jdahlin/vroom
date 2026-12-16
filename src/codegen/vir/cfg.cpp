/* The pre-IR's control flow graph: successors, block order, predecessors, dominators, edge splitting. */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "common/span.h"
namespace codegen
{

/* ---------------- sealing and emission ---------------- */

/* the successors of pre-block b, in operand order, through its terminator (n words at *out) */
VPRIV uint32_t virbuild_block_successor_count(VirbuildContext *V, uint32_t b)
{
    uint32_t t = V->blocks[b].terminator;

    if (!t)
        return 0;
    switch (V->insns[t].insn.op) {
    case vir::Op::Br:
        return 1;
    case vir::Op::Brif:
        return 2;
    case vir::Op::Ibr:
        return V->extra[V->insns[t].insn.c];
    case vir::Op::Switch:
        return 1 + V->extra[V->insns[t].insn.c];
    case vir::Op::Invoke:
        return 2;
    case vir::Op::Asmgoto: { /* (preir.h: after the values) */
        uint32_t c = V->insns[t].insn.c;

        return V->extra[c + 1 + V->extra[c]];
    }
    default:
        return 0;
    }
}

VPRIV uint32_t *virbuild_block_successor_pointer(VirbuildContext *V, uint32_t b,
                                                 uint32_t k)
{
    vir::Insn *in = &V->insns[V->blocks[b].terminator].insn;

    switch (in->op) {
    case vir::Op::Ibr:
        return &V->extra[in->c + 1 + k];
    case vir::Op::Asmgoto:
        return &V->extra[in->c + 2 + V->extra[in->c] + k];
    case vir::Op::Br:
        return &in->a;
    case vir::Op::Brif: {
        if (k) {
            return &in->c;
        }
        return &in->b;
    }
    case vir::Op::
        Invoke: /* the normal block, the unwind block: after the values */
        return &V->extra[in->c + 1 + V->extra[in->c] + k];
    default: {
        uint32_t st = vir::switch_stride(V->insns[in->a].insn.type);

        if (k) {
            return &V->extra[in->c + 1 + (k - 1) * st + st - 1];
        }
        return &in->b;
    }
    }
}

/* a block with nothing in it that only jumps on: its predecessors jump on directly */
VPRIV void virbuild_empty_blocks_thread(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    for (uint32_t b = 0; b < V->block_count; b++) {
        uint32_t n = virbuild_block_successor_count(V, b);

        if (b == V->indirect_dispatch)
            continue;
        /* (an invoke's normal block has it as its only predecessor; its unwind block is a pad) */
        if (V->blocks[b].terminator &&
            (V->insns[V->blocks[b].terminator].insn.op == vir::Op::Invoke ||
             V->insns[V->blocks[b].terminator].insn.op == vir::Op::Asmgoto))
            continue;
        for (uint32_t k = 0; k < n; k++) {
            uint32_t *t = virbuild_block_successor_pointer(V, b, k);

            for (int hop = 0; hop < 64; hop++) {
                VirbuildPreirBlock *q = &V->blocks[*t];

                if (*t == 0 || q->first_insn || q->has_definition ||
                    !q->terminator ||
                    V->insns[q->terminator].insn.op != vir::Op::Br ||
                    /* (a marked back edge is delete-loops' to read) */
                    (V->insns[q->terminator].insn.flags &
                     vir::VirInsnFlagFinite) ||
                    V->insns[q->terminator].insn.a == *t)
                    break;
                *t = V->insns[q->terminator].insn.a;
            }
        }
    }
}

/* reachable blocks in reverse postorder (V->order) */
VPRIV void virbuild_block_order_compute(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t n = 0, sp = 0;
    uint32_t *stk = nullptr, *it = nullptr;

    VIRBUILD_ARRAY_GROW(V->block_map, 0, V->block_map_capacity,
                        2 * V->block_count + 2);
    stk = V->block_map, it = V->block_map + V->block_count + 1;
    VIRBUILD_ARRAY_GROW(V->block_order, 0, V->block_order_capacity,
                        V->block_count + 1);
    for (auto &block : V->blocks_range())
        block.is_reachable = 0;
    V->blocks[0].is_reachable = 1;
    stk[sp] = 0, it[sp++] = 0;
    while (sp) {
        uint32_t b = stk[sp - 1], k = it[sp - 1];

        uint32_t count = virbuild_block_successor_count(V, b);
        if (k < count) {
            /* an invoke's unwind block first: the normal block, visited
               last, comes right after the invoke in reverse postorder, so
               the `proj`s of its result follow it (SPEC-vir.md 8.8; the
               allocator's 15.1 precondition) and the call falls through */
            uint32_t j = k;
            if (V->insns[V->blocks[b].terminator].insn.op == vir::Op::Invoke)
                j = count - 1 - k;
            uint32_t t = *virbuild_block_successor_pointer(V, b, j);

            it[sp - 1]++;
            if (!V->blocks[t].is_reachable) {
                V->blocks[t].is_reachable = 1;
                stk[sp] = t, it[sp++] = 0;
            }
            continue;
        }
        V->block_order[n++] = b; /* postorder */
        sp--;
    }
    for (uint32_t i = 0; i < n / 2; i++) {
        uint32_t t = V->block_order[i];

        V->block_order[i] = V->block_order[n - 1 - i],
        V->block_order[n - 1 - i] = t;
    }
    V->block_order_count = n;
}

/* the distinct reachable predecessors of every block */
VPRIV void virbuild_block_predecessors_compute(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    for (auto &block : V->blocks_range())
        block.predecessor_count = 0;
    V->predecessor_count = 0;
    /* count (with repeats), then fill and drop repeats */
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i],
                 n = virbuild_block_successor_count(V, b);

        for (uint32_t k = 0; k < n; k++)
            V->blocks[*virbuild_block_successor_pointer(V, b, k)]
                .predecessor_count++;
    }
    for (auto &block : V->blocks_range()) {
        block.predecessor_first = V->predecessor_count;
        V->predecessor_count += block.predecessor_count;
        block.predecessor_count = 0;
    }
    VIRBUILD_ARRAY_GROW(V->predecessors, 0, V->predecessor_capacity,
                        V->predecessor_count + 1);
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i],
                 n = virbuild_block_successor_count(V, b);

        for (uint32_t k = 0; k < n; k++) {
            VirbuildPreirBlock *t =
                &V->blocks[*virbuild_block_successor_pointer(V, b, k)];
            bool dup = false;

            for (uint32_t j = 0; j < t->predecessor_count; j++)
                dup |= V->predecessors[t->predecessor_first + j] == b;
            if (!dup)
                V->predecessors[t->predecessor_first + t->predecessor_count++] =
                    b;
        }
    }
}

} // namespace codegen
