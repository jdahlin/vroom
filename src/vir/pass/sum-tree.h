/* sum-tree.h: an integer sum as the leaves of its additions, for the passes that add them up in
   another way (factor-sums, load-sums) */
#ifndef VIR_PASS_SUM_TREE_H
#define VIR_PASS_SUM_TREE_H
#include <array>
#include <cstdint>

#include "../vir-internal.h"

namespace vir
{

constexpr uint32_t SUM_LEAVES = 256, SUM_TREES = 1024,
                   SUM_CLAIMED = 0x80000000u;

/* the additions of one block and type, each but the root read once, by another one */
struct SumTree {
    uint32_t root = 0, first = 0, end = 0, leaf_count = 0;
    std::array<uint32_t, SUM_LEAVES> leaf = {};
};

struct SumTrees {
    vir::Function *f = nullptr;
    /* f->scratch: reads per value; SUM_CLAIMED: an addition inside a tree */
    uint32_t *uses = nullptr;

    void uses_count() const
    {
        for (uint32_t v = 0; v < f->insn_count; v++)
            uses[v] = 0;
        for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                uses[*o]++;
        }
    }

    /* v is the root of a tree, if its block is looked at from the end */
    bool is_root(uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];

        return in.op == vir::Op::Add &&
               (in.type == vir::Type::I32 || in.type == vir::Type::I64) &&
               !(uses[v] & SUM_CLAIMED);
    }

    bool is_inside(uint32_t v, const SumTree &tree) const
    {
        const vir::Insn &in = f->insns[v];

        return v >= tree.first && v < tree.end && in.op == vir::Op::Add &&
               in.type == f->insns[tree.root].type &&
               (uses[v] & ~SUM_CLAIMED) == 1;
    }

    /* the leaves under tree.root, in order; false: too many */
    bool leaves_find(SumTree *tree) const
    {
        std::array<uint32_t, SUM_LEAVES> stack = {};
        uint32_t top = 0;

        stack[top++] = tree->root;
        while (top) {
            const uint32_t v = stack[--top];

            if (v != tree->root)
                uses[v] |= SUM_CLAIMED;
            /* (b is pushed first, so a comes out first) */
            for (const uint32_t o : {f->insns[v].b, f->insns[v].a}) {
                if (is_inside(o, *tree)) {
                    if (top == SUM_LEAVES)
                        return false;
                    stack[top++] = o;
                } else {
                    if (tree->leaf_count == SUM_LEAVES)
                        return false;
                    tree->leaf[tree->leaf_count++] = o;
                }
            }
        }
        return true;
    }
};

} // namespace vir
#endif
