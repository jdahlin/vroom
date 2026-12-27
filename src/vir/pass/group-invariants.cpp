/*
 * group-invariants (-O1 and up): what a sum in a loop adds that the loop does not change is added
 * up by itself, which hoist-loop-values then does once, in front of the loop.
 *
 *     s = s + (((x[i] + a) + b) - c)     =>     s = s + (x[i] + ((a + b) - c))
 *
 * The same for products and for the bitwise operations.  A tree is the operations of one kind in
 * one block (additions and subtractions are one kind) that are each read by the next one alone.
 * Two of its leaves or more are values from outside the innermost loop around it, and they are
 * joined with the rest in two places or more: in one place they are a group already.  Constants go
 * with them.  Wrapping integers: the value is the same in any order, but not what overflows on the
 * way, so the new operations carry no nsw or nuw.  Floats are left alone.
 *
 * Runs in front of hoist-loop-values.  As LLVM's Reassociate, whose ranks put what is computed
 * earliest together, and LICM's own reassociation.
 */
#include <algorithm>
#include <array>

#include "common/scoped-cleanup.h"
#include "loop-accesses.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t LEAVES = 16;

/* what a value is, in place of the count of its reads once a tree is found */
constexpr uint8_t READS_MOST = 253, NODE = 254, ROOT = 255;

struct Term {
    uint32_t value = 0;
    bool negated = false;
};

struct Tree {
    std::array<Term, LEAVES> leaves = {};
    uint32_t leaf_count = 0, invariants = 0, constants = 0;
    /* operations with only one side that the loop changes */
    uint32_t joins = 0;
};

struct Groups : LoopAccesses {
    uint8_t *uses = nullptr; /* per value: its reads, NODE or ROOT */
    uint32_t block = 0;

    bool is_invariant(uint32_t v) const
    {
        return !hoist_is_inside(this, v);
    }
    /* a parameter of a block of the loop: the sum so far, which each round waits for */
    bool is_carried(uint32_t v) const
    {
        return f->insns[v].op == vir::Op::Bparam;
    }

    /* v is an operation of a tree of op (Add for Sub too) and type */
    bool is_node(uint32_t v, vir::Op op, vir::Type type) const
    {
        const vir::Insn &in = f->insns[v];

        if (v < f->constant_count || hoist_home(this, v) != block ||
            in.type != type)
            return false;
        return in.op == op || (op == vir::Op::Add && in.op == vir::Op::Sub);
    }
    bool is_inner_node(uint32_t v, vir::Op op, vir::Type type) const
    {
        return (uses[v] == 1 || uses[v] == NODE) && is_node(v, op, type);
    }

    void leaf_add(Tree *tree, Term leaf) const
    {
        tree->leaves[tree->leaf_count++] = leaf;
        if (leaf.value < f->constant_count)
            tree->constants++;
        else if (is_invariant(leaf.value))
            tree->invariants++;
    }

    /* the tree under node, whose operations are marked; whether the loop changes its value */
    bool tree_read(Tree *tree, Term node,
                   vir::Op op) // NOLINT(misc-no-recursion)
    {
        const vir::Insn in = f->insns[node.value];
        std::array<bool, 2> varies = {};

        for (uint32_t side = 0; side < 2; side++) {
            Term o = {.value = in.a, .negated = node.negated};
            if (side) {
                o.value = in.b;
                o.negated = node.negated != (in.op == vir::Op::Sub);
            }
            /* (each level leaves room for the other sides above it) */
            if (is_inner_node(o.value, op, in.type) &&
                tree->leaf_count + depth + 3 < LEAVES) {
                uses[o.value] = NODE;
                depth++;
                varies[side] = tree_read(tree, o, op);
                depth--;
                continue;
            }
            leaf_add(tree, o);
            varies[side] = !is_invariant(o.value);
        }
        if (varies[0] != varies[1])
            tree->joins++;
        return varies[0] || varies[1];
    }
    bool is_worth_it(const Tree &tree) const
    {
        return tree.invariants >= 2 && tree.joins >= 2;
    }

    uint32_t depth = 0; /* of the operation being read */
};

vir::Op kind_of(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Sub:
        return vir::Op::Add;
    case vir::Op::Add:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return in.op;
    default:
        return vir::Op::Nop;
    }
}

/* a and b together (an a without a value: b) */
Term joined(vir::Editor &ed, vir::Op op, Term a, Term b, uint32_t at)
{
    const vir::Type type = ed.f->insns[at].type;

    if (!a.value)
        return b;
    if (a.negated && !b.negated) {
        const Term first = a;
        a = b;
        b = first;
    }
    if (a.negated != b.negated)
        op = vir::Op::Sub;
    return {
        .value = ed.insert(
            vir::Insn{.op = op, .type = type, .a = a.value, .b = b.value}, at),
        .negated = a.negated && b.negated};
}

/* the tree again, in place of its root: what varies, the group, and then what the loop carries */
void tree_make(const Groups &groups, vir::Editor &ed, const Tree &tree,
               uint32_t root, vir::Op op)
{
    Term varying = {}, group = {}, carried = {};

    for (uint32_t i = 0; i < tree.leaf_count; i++) {
        const Term leaf = tree.leaves[i];

        if (groups.is_invariant(leaf.value))
            group = joined(ed, op, group, leaf, root);
        else if (groups.is_carried(leaf.value))
            carried = joined(ed, op, carried, leaf, root);
        else
            varying = joined(ed, op, varying, leaf, root);
    }
    Term all = group;
    if (varying.value)
        all = joined(ed, op, varying, group, root);
    if (carried.value)
        all = joined(ed, op, carried, all, root);
    /* (the first leaf is not negated: neither is the whole) */
    ed.replace(root, all.value);
}

/* finds the trees of block b that are worth it, roots marked; whether there is any */
bool block_find(Groups *groups, uint32_t b)
{
    const vir::Block &k = groups->f->blocks[b];
    bool any = false;

    groups->block = b;
    /* (a root before its operands) */
    for (uint32_t v = k.first + k.insn_count; v-- > k.first;) {
        const vir::Insn &in = groups->f->insns[v];
        const vir::Op op = kind_of(in);
        Tree tree = {};

        if (op == vir::Op::Nop || groups->uses[v] == NODE)
            continue;
        groups->tree_read(&tree, {.value = v}, op);
        if (!groups->is_worth_it(tree))
            continue;
        groups->uses[v] = ROOT;
        any = true;
    }
    return any;
}

void block_make(Groups *groups, vir::Editor &ed, uint32_t b)
{
    const vir::Block k = groups->f->blocks[b];

    groups->block = b;
    ed.block_restart(b);
    for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
        if (groups->uses[v] != ROOT) {
            ed.copy(v);
            continue;
        }
        const vir::Op op = kind_of(groups->f->insns[v]);
        Tree tree = {};
        groups->tree_read(&tree, {.value = v}, op);
        tree_make(*groups, ed, tree, v, op);
    }
}

} // namespace

bool group_invariants_run(vir::Function *f, vir::PassContext *ctx)
{
    /* (an unread value would count as a reader) */
    vir::dead_values_remove(f);
    if (!vir::dominators_build(f))
        return false;
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));
    if (!uses)
        common::out_of_memory();
    vir::uses_count(f, uses);
    for (uint32_t v = 0; v < f->insn_count; v++)
        uses[v] = std::min(uses[v], READS_MOST);
    Groups groups = {};
    hoist_values_home(&groups, f, ctx);
    groups.uses = uses;
    vir::Editor ed(f);
    const uint32_t blocks = f->block_count;
    /* a later header is the inner one, whose blocks are then done */
    for (uint32_t b = 0; b < blocks; b++)
        groups.covered[b] = 0;
    for (uint32_t h = blocks; h-- > 1;) {
        uint32_t pre = 0;
        const uint32_t count = groups.find(h, &pre);

        for (uint32_t i = 0; i < count; i++) {
            const uint32_t b = groups.queue[i];

            if (groups.covered[b])
                continue;
            groups.covered[b] = 1;
            if (block_find(&groups, b))
                block_make(&groups, ed, b);
        }
    }
    if (!ed.changes)
        return false;
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
