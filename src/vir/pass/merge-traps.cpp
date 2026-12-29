/*
 * merge-traps (from -O1): blocks that do the same and end in a trap are one block (LLVM's BranchFolding
 * and SimplifyCFG merge such tails).
 *
 *     b2:  call @abort_message(@.L.str, 7)        b1:  brif v1, b4, b2
 *          trap                               =>  b2:  call @abort_message(@.L.str, 7)
 *     b5:  call @abort_message(@.L.str, 7)             trap
 *          trap                                   b4:  brif v5, b6, b2
 *
 * What a library's checks are after inlining: each `operator*` and each `operator[]` of a function brings
 * its own copy of the same report.  In ten files of V8 they were a third of all calls.
 *
 * Two blocks do the same when their instructions are equal one by one, each operand the same value from
 * outside the block or the result of the instruction at the same place inside it.  Such a value
 * dominates both blocks, so either may stand for the other, whoever jumps there.  Nothing behind a
 * trap can read what the block makes.
 *
 * Only blocks that trap: two ways out that run get a jump less from two copies, and the layout would
 * make the copy again.  The report is of the first copy's line, as with every merged tail.
 */
#include <algorithm>
#include <array>
#include "../vir-internal.h"
#include "insn-shape.h"
#include "common/hash.h"
#include "common/hash-table.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* a longer one is no report */
constexpr uint32_t INSNS_MAX = 24;

thread_local common::ClearableHashIndex merge_index;

/* an operand as the block sees it: its place inside, or the value itself */
uint64_t operand_name(const vir::Block &k, uint64_t v)
{
    if (v >= k.first && v < k.first + k.insn_count)
        return UINT64_C(1) << 32 | (v - k.first);
    return v;
}

bool shape_read(vir::Function *f, const vir::Block &k, uint32_t v,
                vir::InsnShape *shape)
{
    if (!shape->read(f, v))
        return false;
    for (uint32_t i = 0; i < shape->count; i++)
        shape->operand[i] = operand_name(k, shape->operand[i]);
    return true;
}

/* block b's hash, 0: it is not one to merge */
uint32_t block_hash(vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const uint32_t t = vir::block_terminator(f, b);
    uint64_t seed = k.insn_count;
    vir::InsnShape shape;

    if (!t || f->insns[t].op != vir::Op::Trap || k.insn_count > INSNS_MAX ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return 0;
    for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
        if (!shape_read(f, k, v, &shape))
            return 0;
        seed = shape.hash(seed);
    }
    return common::hash_u64(seed) | 1;
}

bool blocks_are_equal(vir::Function *f, uint32_t one, uint32_t other)
{
    const vir::Block &k = f->blocks[one], &k2 = f->blocks[other];
    vir::InsnShape shape, shape2;

    if (k.insn_count != k2.insn_count)
        return false;
    for (uint32_t i = 0; i < k.insn_count; i++)
        if (!shape_read(f, k, k.first + i, &shape) ||
            !shape_read(f, k2, k2.first + i, &shape2) || !(shape == shape2))
            return false;
    return true;
}

} // namespace

bool merge_traps_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *stands_for = vir::context_get()->bs[0];
    uint32_t merged = 0;

    merge_index.clear();
    /* (an invoke's block is the only way into the one it returns to: that one stays, NONE until then) */
    for (uint32_t b = 0; b < f->block_count; b++)
        stands_for[b] = b;
    for (uint32_t b = 0; b < f->block_count; b++)
        if (const uint32_t t = vir::block_terminator(f, b);
            t && f->insns[t].op == vir::Op::Invoke) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[t], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it))
                stands_for[*to] = VIR_BLOCK_NONE;
        }
    for (uint32_t b = 0; b < f->block_count; b++) {
        if (stands_for[b] == VIR_BLOCK_NONE) {
            stands_for[b] = b;
            continue;
        }
        const uint32_t hash = b ? block_hash(f, b) : 0;
        if (!hash)
            continue;
        const auto [index, added] =
            merge_index.try_emplace(hash, b, [f, b](uint32_t other) {
                return blocks_are_equal(f, b, other);
            });
        if (added)
            continue;
        stands_for[b] = index;
        merged++;
    }
    if (!merged)
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);

        if (!t)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[t], true);
        while (uint32_t *to = vir::operand_iterator_next(&it))
            if (*to < f->block_count)
                *to = stands_for[*to];
        vir::Insn &out = f->insns[t];
        if (out.op == vir::Op::Brif && out.b == out.c)
            out = vir::Insn{
                .op = vir::Op::Br, .type = vir::Type::Void, .a = out.b};
    }
    ctx->changes += merged;
    vir::analyses_invalidate(f);
    return vir::canon(f, false); /* the copies have no way in now */
}

} // namespace vir
