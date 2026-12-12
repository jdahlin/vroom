// A loop bound loaded from a frame slot and passed as a block argument stays in its register
// across the loop (x86-64 fold of a load into its one reader; found on x86_64-pc-windows-msvc,
// where vcc -O1 miscompiled virbuild_block_predecessors_compute).
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
namespace vir {
enum class Op : uint8_t { Br = 80, Brif = 81, Ibr = 83, Switch = 84, Invoke = 85, Asmgoto = 90, Other = 1 };
enum class Type : uint8_t { I32, I64 };
struct Insn { Op op; Type type; uint32_t a, b, c; };
static inline uint32_t switch_stride(Type t) { if (t == Type::I64) return 5; return 3; }
}
struct PreInsn { vir::Insn insn; };
struct PreBlock { uint32_t terminator, predecessor_first, predecessor_count; };
struct VirbuildContext {
    PreInsn *insns; PreBlock *blocks; uint32_t *extra; uint32_t block_count, block_order_count, predecessor_count, predecessor_capacity;
    uint32_t *block_order, *predecessors;
    auto blocks_range() const { struct R { PreBlock *b, *e; PreBlock *begin() const { return b; } PreBlock *end() const { return e; } }; return R{blocks, blocks + block_count}; }
};
struct CodegenContext { VirbuildContext *vir_builder; };
#define VIRBUILD_ARRAY_GROW(arr, zero, cap, need) do { if ((need) > (cap)) { uint32_t c2 = (cap) ? (cap) * 2 : 256; while (c2 < (need)) c2 <<= 1; (arr) = (uint32_t *)realloc((arr), c2 * 4); (cap) = c2; } } while (0)
uint32_t virbuild_block_successor_count(VirbuildContext *V, uint32_t b)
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

uint32_t *virbuild_block_successor_pointer(VirbuildContext *V, uint32_t b,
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

void virbuild_block_predecessors_compute(CodegenContext *e)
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
            PreBlock *t =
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

int main()
{
    PreInsn ins[8] = {};
    PreBlock bl[4] = {};
    uint32_t extra[32] = {}, order[4] = {0, 1, 2}, preds[64];
    ins[1].insn = {vir::Op::Brif, vir::Type::I32, 0, 1, 2};   // block 0: brif -> 1, 2
    ins[2].insn = {vir::Op::Br, vir::Type::I32, 2, 0, 0};     // block 1: br 2
    ins[3].insn = {vir::Op::Other, vir::Type::I32, 0, 0, 0};  // block 2: ret
    bl[0].terminator = 1; bl[1].terminator = 2; bl[2].terminator = 3;
    VirbuildContext V = {ins, bl, extra, 3, 3, 0, 0, order, nullptr};
    CodegenContext c = {&V};
    virbuild_block_predecessors_compute(&c);
    printf("preds %u: b0 %u b1 %u b2 %u\n", V.predecessor_count, bl[0].predecessor_count, bl[1].predecessor_count, bl[2].predecessor_count);
    return V.predecessor_count == 3 ? 0 : 1;
}
