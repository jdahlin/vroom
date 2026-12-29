/*
 * merge-blocks (from -O1): blocks that do the same and end alike are one block (LLVM's BranchFolding
 * and SimplifyCFG merge such tails): in a trap, a return, or a jump to one block with the same values.
 *
 *     b2:  call @abort_message(@.L.str, 7)        b1:  brif v1, b4, b5
 *          trap                               =>  b4:  brif v5, b6, b5
 *     b5:  call @abort_message(@.L.str, 7)        b5:  call @abort_message(@.L.str, 7)
 *          trap                                        trap
 *
 * What a library's checks are after inlining: each `operator*` and each `operator[]` of a function brings
 * its own copy of the same report.  In ten files of V8 they were a third of all calls.
 *
 *     b3:  br b9(0:i32)                           b1:  brif v1, b2, b6
 *     b6:  br b9(0:i32)                      =>   b4:  brif v5, b5, b6
 *
 * And what `return false` in many places is, once inlined: a move and a jump for each.  Each copy ends in a
 * jump of its own, or falls through where the layout has it in front of its target, which is one of them: no
 * way gets longer.  (V8's elements.cc: 4,400 such copies.)
 *
 * Two blocks do the same when their instructions are equal one by one, each operand the same value from
 * outside the block or the result of the instruction at the same place inside it.  Such a value
 * dominates both blocks, so either may stand for the other, whoever jumps there.  Nothing behind
 * them can read what they make: their one way out has another way in.
 *
 * Not a jump back to a loop's header: the loop has one for each way through its body, which a processor
 * predicts apart.  The line of a merged block is the last copy's, as with every merged tail.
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

    if (!t || k.insn_count > INSNS_MAX || k.parameter_count ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return 0;
    const vir::Insn &out = f->insns[t];
    if (out.op != vir::Op::Trap && out.op != vir::Op::Ret &&
        (out.op != vir::Op::Br || out.a <= b))
        return 0;
    /* a jump and no more is no code, but an edge of its own: one block for a loop's way in and its way out
       would hide from the layout which is which */
    if (out.op == vir::Op::Br && k.insn_count == 1 &&
        !f->blocks[out.a].parameter_count)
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

/* one round: false when no two blocks are equal */
static bool equal_blocks_merge(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *stands_for = vir::context_get()->bs[0];
    uint32_t merged = 0;

    merge_index.clear();
    /* (an invoke's block is the only way into the one it returns to: that one stays, NONE until then) */
    for (uint32_t b = 0; b < f->block_count; b++)
        stands_for[b] = b;
    for (uint32_t b = 0; b < f->block_count; b++)
        if (const uint32_t t = vir::block_terminator(f, b);
            t && (f->insns[t].op == vir::Op::Invoke ||
                  f->insns[t].op == vir::Op::Asmgoto)) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[t], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it))
                stands_for[*to] = vir::BLOCK_NONE;
        }
    /* (the last copy stands for the others: each jump to it goes forward, as before) */
    for (uint32_t b = f->block_count; b-- > 0;) {
        if (stands_for[b] == vir::BLOCK_NONE) {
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
        /* (one way there runs: the block is not cold) */
        if (!(f->blocks[b].flags & vir::VirBlockFlagCold))
            f->blocks[index].flags &=
                static_cast<uint16_t>(~vir::VirBlockFlagCold);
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

bool merge_blocks_run(vir::Function *f, vir::PassContext *ctx)
{
    /* (what jumped to two equal blocks may be equal now) */
    constexpr uint32_t ROUNDS_MAX = 4;
    uint32_t round = 0;

    while (round < ROUNDS_MAX && equal_blocks_merge(f, ctx))
        round++;
    if (!round)
        return false;
    vir::dead_values_remove(f); /* a condition that chose between two copies */
    return true;
}

} // namespace vir
