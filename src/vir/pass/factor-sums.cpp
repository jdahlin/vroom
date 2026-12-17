/*
 * factor-sums: a sum of products by one constant is the product of the sum.
 *
 *     t0 = x0 * K; t1 = x1 * K; t2 = x2 * K           s = x0 + x1; s = s + x2
 *     r = ((a + t0) + t1) + t2                =>      r = (a + s * K)
 *
 * The same, with the constants: (x0 * K + C) + (x1 * K + C) is (x0 + x1) * K + 2 * C.  What clang's
 * reassociate pass does to an unrolled `result += hash(first[n + i])` once the hash is one
 * multiply and one addition (Adobe-C++/loop_unroll's integer tests): one multiply per round
 * instead of one per element.  Wrapping integer arithmetic is a ring, so the result is the same
 * value; the new instructions carry no nsw or nuw.
 *
 * A tree is the interior Add nodes of one block and type (each read once, by another node), and
 * its leaves; the tree is rebuilt when two or more leaves are products (read only by the tree) by
 * the same constant.  Its value is then replaced on the editing layer (vir/edit.h): the new
 * instructions go where the root was, the old nodes are left unread and dead-values removal takes
 * them.  At most FACTOR_LEAVES leaves a tree and FACTOR_TREES trees a function.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t FACTOR_LEAVES = 256, FACTOR_TREES = 1024;

struct Tree {
    uint32_t root = 0, block = 0, first = 0, end = 0, leaf_count = 0;
    std::array<uint32_t, FACTOR_LEAVES> leaf = {};
};

struct Factor {
    vir::Function *f = nullptr;
    /* f->scratch: reads per value; bit 31: claimed as an interior node */
    uint32_t *uses = nullptr;
    uint32_t tree_count = 0;
    std::array<std::array<uint32_t, 2>, FACTOR_TREES> tree =
        {}; /* (root, block) */
};

constexpr uint32_t FACTOR_CLAIMED = 0x80000000u;

bool factor_integer(vir::Type t)
{
    return t == vir::Type::I32 || t == vir::Type::I64;
}

bool factor_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn &c = f->insns[v];

    if (v >= f->constant_count || c.op != vir::Op::Iconst)
        return false;
    *k = c.b;
    if (c.type != vir::Type::I32)
        *k |= static_cast<uint64_t>(c.c) << 32;
    return true;
}

/* is node v an interior node of a tree in the instructions [first, end) of its block, of type t */
bool factor_interior(const Factor &factor, uint32_t v, const Tree &tree,
                     vir::Type t)
{
    const vir::Function *f = factor.f;

    return v >= tree.first && v < tree.end && f->insns[v].op == vir::Op::Add &&
           f->insns[v].type == t && (factor.uses[v] & ~FACTOR_CLAIMED) == 1;
}

/* the leaves of the tree under root, in order; false if too many */
bool factor_leaves(Factor &factor, Tree &tree)
{
    const vir::Function *f = factor.f;
    vir::Type t = f->insns[tree.root].type;
    std::array<uint32_t, FACTOR_LEAVES> stack = {};
    uint32_t top = 0;

    stack[top++] = tree.root;
    while (top) {
        uint32_t v = stack[--top];

        if (v != tree.root)
            factor.uses[v] |= FACTOR_CLAIMED;
        /* (b is pushed first, so a comes out first) */
        for (uint32_t side = 0; side < 2; side++) {
            uint32_t o = f->insns[v].b;

            if (side)
                o = f->insns[v].a;
            if (factor_interior(factor, o, tree, t)) {
                if (top == FACTOR_LEAVES)
                    return false;
                stack[top++] = o;
            } else {
                if (tree.leaf_count == FACTOR_LEAVES)
                    return false;
                tree.leaf[tree.leaf_count++] = o;
            }
        }
    }
    return true;
}

} // namespace

bool factor_sums_run(vir::Function *f, vir::PassContext *ctx)
{
    /* (an unread copy of a value would count as a second reader) */
    vir::dead_values_remove(f);
    Factor factor = {.f = f, .uses = f->scratch};

    for (uint32_t v = 0; v < f->insn_count; v++)
        factor.uses[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++) {
            vir::OperandIterator it = {};

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                factor.uses[*o]++;
        }
    /* the roots, last first (a root claims its interior nodes before they are looked at) */
    for (uint32_t b = f->block_count; b-- > 0;) {
        for (uint32_t v = f->blocks[b].first + f->blocks[b].insn_count;
             v-- > f->blocks[b].first;) {
            if (f->insns[v].op != vir::Op::Add ||
                !factor_integer(f->insns[v].type) ||
                (factor.uses[v] & FACTOR_CLAIMED))
                continue;
            Tree t_tree = {.root = v,
                           .block = b,
                           .first = f->blocks[b].first,
                           .end = f->blocks[b].first + f->blocks[b].insn_count};

            if (!factor_leaves(factor, t_tree) ||
                factor.tree_count == FACTOR_TREES)
                continue;
            /* two or more products by one constant, each read only here */
            bool worth = false;

            for (uint32_t i = 0; i < t_tree.leaf_count && !worth; i++) {
                const vir::Insn &m = f->insns[t_tree.leaf[i]];
                uint64_t k = 0;

                if (m.op != vir::Op::Mul || factor.uses[t_tree.leaf[i]] != 1 ||
                    !factor_constant(f, m.b, &k))
                    continue;
                for (uint32_t j = i + 1; j < t_tree.leaf_count; j++) {
                    const vir::Insn &n = f->insns[t_tree.leaf[j]];

                    if (n.op == vir::Op::Mul && n.b == m.b &&
                        factor.uses[t_tree.leaf[j]] == 1)
                        worth = true;
                }
            }
            if (worth)
                factor.tree[factor.tree_count++] = {t_tree.root, t_tree.block};
        }
    }
    if (!factor.tree_count)
        return false;
    vir::Editor ed(f);
    uint32_t done = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        bool any = false;

        for (uint32_t t = 0; t < factor.tree_count; t++)
            any = any || factor.tree[t][1] == b;
        if (!any)
            continue;
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
            bool is_root = false;

            for (uint32_t t = 0; t < factor.tree_count; t++)
                is_root = is_root || factor.tree[t][0] == v;
            if (!is_root) {
                ed.copy(v);
                continue;
            }
            Tree tree = {.root = v,
                         .block = b,
                         .first = old.first,
                         .end = old.first + old.insn_count};
            const Tree *t_value = &tree;

            factor_leaves(factor, tree);
            vir::Type ty = f->insns[v].type;
            std::array<uint32_t, FACTOR_LEAVES> term = {}, group_key = {},
                                                group_sum = {};
            std::array<uint32_t, FACTOR_LEAVES> group_count = {};
            uint32_t term_count = 0, groups = 0;
            uint64_t constants = 0;

            /* the leaves: constants added up, products grouped by their constant, the rest
               kept in order */
            for (uint32_t i = 0; i < t_value->leaf_count; i++) {
                uint32_t l = t_value->leaf[i];
                uint64_t k = 0;

                if (factor_constant(f, l, &k)) {
                    constants += k;
                    continue;
                }
                const vir::Insn m =
                    f->insns[l]; /* (a copy: an insert may move the array) */

                if (m.op == vir::Op::Mul && factor.uses[l] == 1 &&
                    factor_constant(f, m.b, &k)) {
                    uint32_t g = 0;

                    while (g < groups && group_key[g] != m.b)
                        g++;
                    if (g == groups) {
                        group_key[groups] = m.b;
                        group_count[groups] = 0;
                        group_sum[groups++] = 0;
                    }
                    if (!group_count[g]++) {
                        group_sum[g] = m.a;
                    } else {
                        group_sum[g] = ed.insert(vir::Insn{.op = vir::Op::Add,
                                                           .type = ty,
                                                           .a = group_sum[g],
                                                           .b = m.a},
                                                 v);
                    }
                    continue;
                }
                term[term_count++] = l;
            }
            for (uint32_t g = 0; g < groups; g++) {
                if (group_count[g] == 1) {
                    /* (a lone product: as it was, from its own operands) */
                    term[term_count++] = ed.insert(vir::Insn{.op = vir::Op::Mul,
                                                             .type = ty,
                                                             .a = group_sum[g],
                                                             .b = group_key[g]},
                                                   v);
                    continue;
                }
                term[term_count++] = ed.insert(vir::Insn{.op = vir::Op::Mul,
                                                         .type = ty,
                                                         .a = group_sum[g],
                                                         .b = group_key[g]},
                                               v);
            }
            if (ty == vir::Type::I32)
                constants &= 0xffffffffu;
            if (constants) {
                auto high = static_cast<uint32_t>(constants >> 32);

                if (ty == vir::Type::I32)
                    high = 0;
                term[term_count++] =
                    ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                        .type = ty,
                                        .b = static_cast<uint32_t>(constants),
                                        .c = high},
                              v);
            }
            uint32_t total = term[0];

            for (uint32_t i = 1; i < term_count; i++)
                total = ed.insert(vir::Insn{.op = vir::Op::Add,
                                            .type = ty,
                                            .a = total,
                                            .b = term[i]},
                                  v);
            ed.replace(v, total);
            done++;
        }
    }
    ctx->changes += done;
    if (!ed.finish())
        return true;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
