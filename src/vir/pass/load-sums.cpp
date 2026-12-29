/*
 * load-sums (from -O2; x86-64): the integers side by side in memory that a sum adds up are added
 * as the lanes of vectors.
 *
 *     v1 = load.4 p;   v2 = load.4 p+4        v1:i32x4 = load.4 p
 *     v3 = add v1, v2                         v2:i32x4 = load.4 p+16
 *     v4 = load.4 p+8                  =>     v3 = add v1, v2
 *     v5 = add v3, v4                         v4:i32 = vreduce v3
 *     ...                (eight of them)
 *
 * An unrolled loop's round, or `v[0] + v[1] + ... + v[7]`.  Wrapping additions may be done in any
 * order, so the lanes need not come from any place in the sum, and what is left of the loads and
 * the other terms are added to the lanes' sum; a value that a loop carries comes last, one addition
 * a round.
 *
 * It takes eight ints or longs in whole vectors: the lanes' sum is five instructions of ints and
 * three of longs, where each further vector is one addition for four or two.  The loads are read
 * by the sum alone, and nothing in between writes memory: the vectors are loaded where the sum is
 * made.  Not from memory that the block stored to before, or from a slot: a vector over several
 * stores waits until they have reached the cache.
 *
 * As LLVM's SLP vectorizer does from a reduction (HorizontalReduction); slp starts from stores.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "accessed-bytes.h"
#include "sum-tree.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t LEAST_LOADS = 8;

struct SummedLoad {
    uint32_t insn = 0, leaf = 0; /* its place among the tree's leaves */
    Address address;
};

struct LoadSums {
    vir::Function *f = nullptr;
    SumTrees sums;
    uint32_t load_count = 0, vector_count = 0;
    std::array<SummedLoad, SUM_LEAVES> loads = {};
    std::array<uint32_t, SUM_LEAVES> vectors = {}; /* the lowest load of each */

    bool is_summed(uint32_t v, vir::Type type, uint32_t written) const;
    bool was_stored(const Address &address, uint32_t first, uint32_t end) const;
    void loads_find(const SumTree &tree);
    void vectors_find(SumTree *tree, uint32_t lanes);
    void rebuild(vir::Editor *ed, const SumTree &tree) const;
};

bool is_same_place(const Address &x, const Address &y)
{
    return x.base == y.base && x.index == y.index &&
           x.extension == y.extension && x.scale == y.scale;
}

bool is_before(const SummedLoad &x, const SummedLoad &y)
{
    const Address &a = x.address, &b = y.address;

    if (a.base != b.base)
        return a.base < b.base;
    if (a.index != b.index)
        return a.index < b.index;
    if (a.extension != b.extension)
        return a.extension < b.extension;
    if (a.scale != b.scale)
        return a.scale < b.scale;
    return static_cast<int64_t>(a.offset) < static_cast<int64_t>(b.offset);
}

uint32_t lane_count(vir::Type type)
{
    return type == vir::Type::I32 ? 4 : 2;
}

/* v is a load of the whole type behind `written`, read by the sum alone */
bool LoadSums::is_summed(uint32_t v, vir::Type type, uint32_t written) const
{
    const vir::Insn &in = f->insns[v];

    return v > written && in.op == vir::Op::Load && in.type == type &&
           sums.uses[v] == 1 && !(in.flags & vir::VirInsnFlagVol) &&
           vir::alias::access_bytes(f, &in) == 16 / lane_count(type);
}

/* a store in [first, end) goes to the same base */
bool LoadSums::was_stored(const Address &address, uint32_t first,
                          uint32_t end) const
{
    for (uint32_t v = first; v < end; v++)
        if (f->insns[v].op == vir::Op::Store &&
            address_split(f, f->insns[v].a).base == address.base)
            return true;
    return false;
}

void LoadSums::loads_find(const SumTree &tree)
{
    const vir::Type type = f->insns[tree.root].type;
    uint32_t written = tree.first;

    /* (the block's first value is a parameter or no load that matters) */
    for (uint32_t v = tree.first; v < tree.root; v++)
        if (vir::alias::may_write(f->insns[v].op))
            written = v;
    load_count = 0;
    for (uint32_t i = 0; i < tree.leaf_count; i++) {
        const uint32_t v = tree.leaf[i];

        if (v < tree.first || v >= tree.end || !is_summed(v, type, written))
            continue;
        const Address address = address_split(f, f->insns[v].a);
        if (f->insns[address.base].op != vir::Op::Slotaddr)
            loads[load_count++] = {.insn = v, .leaf = i, .address = address};
    }
}

/* takes the loads that fill vectors out of the leaves */
void LoadSums::vectors_find(SumTree *tree, uint32_t lanes)
{
    const uint64_t size = 16 / lanes;

    vector_count = 0;
    std::sort(loads.data(), loads.data() + load_count, is_before);
    for (uint32_t i = 0; i + lanes <= load_count;) {
        const Address &low = loads[i].address;
        uint32_t beside = 1;

        while (beside < lanes &&
               is_same_place(low, loads[i + beside].address) &&
               loads[i + beside].address.offset == low.offset + beside * size)
            beside++;
        if (beside < lanes || was_stored(low, tree->first, tree->root)) {
            i++;
            continue;
        }
        vectors[vector_count++] = loads[i].insn;
        for (uint32_t k = 0; k < lanes; k++)
            tree->leaf[loads[i + k].leaf] = vir::BLOCK_NONE;
        i += lanes;
    }
}

void LoadSums::rebuild(vir::Editor *ed, const SumTree &tree) const
{
    const vir::Type type = f->insns[tree.root].type;
    const vir::Type vector =
        type == vir::Type::I32 ? vir::Type::I32x4 : vir::Type::I64x2;
    uint32_t total = 0;

    for (uint32_t i = 0; i < vector_count; i++) {
        const vir::Insn low = f->insns[vectors[i]];
        const uint32_t loaded =
            ed->insert(vir::Insn{.op = vir::Op::Load,
                                 .type = vector,
                                 .flags = static_cast<uint16_t>(
                                     low.flags & ~unsigned{vir::VirInsnFlagMs}),
                                 .a = ed->resolve(low.a)},
                       tree.root);
        total = i ? ed->insert(vir::Insn{.op = vir::Op::Add,
                                         .type = vector,
                                         .a = total,
                                         .b = loaded},
                               tree.root)
                  : loaded;
    }
    total = ed->insert(
        vir::Insn{.op = vir::Op::Vreduce, .type = type, .a = total}, tree.root);
    for (const bool carried : {false, true})
        for (uint32_t i = 0; i < tree.leaf_count; i++) {
            const uint32_t v = tree.leaf[i];

            if (v == vir::BLOCK_NONE ||
                (f->insns[v].op == vir::Op::Bparam) != carried)
                continue;
            total = ed->insert(vir::Insn{.op = vir::Op::Add,
                                         .type = type,
                                         .a = total,
                                         .b = ed->resolve(v)},
                               tree.root);
        }
    ed->replace(tree.root, total);
}

} // namespace

bool load_sums_run(vir::Function *f, vir::PassContext *ctx)
{
    if (ctx->no_vectors)
        return false;
    /* (an unread copy of a value would count as a second reader) */
    vir::dead_values_remove(f);
    LoadSums s = {.f = f, .sums = {.f = f, .uses = f->scratch}};
    std::array<uint32_t, SUM_TREES> roots = {};
    uint32_t root_count = 0;

    s.sums.uses_count();
    /* the roots, last first (a root claims its interior nodes before they are looked at) */
    for (uint32_t b = f->block_count; b-- > 0;) {
        const uint32_t first = f->blocks[b].first;
        const uint32_t end = first + f->blocks[b].insn_count;

        for (uint32_t v = end; v-- > first;) {
            if (!s.sums.is_root(v))
                continue;
            SumTree tree = {.root = v, .first = first, .end = end};
            if (!s.sums.leaves_find(&tree) || tree.leaf_count < LEAST_LOADS ||
                root_count == SUM_TREES)
                continue;
            const uint32_t lanes = lane_count(f->insns[v].type);
            s.loads_find(tree);
            s.vectors_find(&tree, lanes);
            if (s.vector_count * lanes >= LEAST_LOADS)
                roots[root_count++] = v;
        }
    }
    if (!root_count)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < f->block_count && root_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;

        if (roots[root_count - 1] >= end)
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < end; v++) {
            if (!root_count || roots[root_count - 1] != v) {
                ed.copy(v);
                continue;
            }
            root_count--;
            SumTree tree = {.root = v, .first = old.first, .end = end};
            s.sums.leaves_find(&tree);
            s.loads_find(tree);
            s.vectors_find(&tree, lane_count(f->insns[v].type));
            s.rebuild(&ed, tree);
            ctx->changes++;
        }
    }
    if (!ed.finish())
        return true;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
