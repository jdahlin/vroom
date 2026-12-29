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
uint64_t operand_name(const vir::Block &k, uint32_t v)
{
    if (v >= k.first && v < k.first + k.insn_count)
        return UINT64_C(1) << 32 | (v - k.first);
    return v;
}

/* the instruction without the operands that are values, and those in order; false: its lists are not
   ones this knows */
struct Shape {
    vir::Insn insn;
    std::array<uint64_t, 16> operand = {};
    uint32_t count = 0;
    const uint32_t *signature = nullptr; /* a call's */

    bool read(vir::Function *f, const vir::Block &k, uint32_t v)
    {
        insn = f->insns[v];
        count = 0;
        if (insn.op == vir::Op::Invoke || insn.op == vir::Op::Asm)
            return false;
        vir::Insn direct = insn;
        const auto *begin = reinterpret_cast<const char *>(&insn);
        vir::OperandIterator it = vir::operand_iterator(f, &insn, false);

        while (const uint32_t *p = vir::operand_iterator_next(&it)) {
            const auto *at = reinterpret_cast<const char *>(p);

            if (count == operand.size())
                return false;
            operand[count++] = operand_name(k, *p);
            if (p == &insn.a)
                direct.a = 0;
            else if (p == &insn.b)
                direct.b = 0;
            else if (p == &insn.c)
                direct.c = 0;
            else if (insn.op != vir::Op::Call ||
                     (at >= begin && at < begin + sizeof insn))
                return false;
        }
        /* (a call has a list and a signature of its own: how many operands it has is in `count`) */
        signature = nullptr;
        if (insn.op == vir::Op::Call) {
            signature = &f->extra[insn.b];
            direct.b = direct.c = 0;
        }
        insn = direct;
        return true;
    }

    uint64_t hash(uint64_t seed) const
    {
        seed = common::hash_combine(
            seed, static_cast<uint64_t>(insn.op) << 32 |
                      static_cast<uint64_t>(insn.type) << 16 | insn.flags);
        seed = common::hash_combine(seed, static_cast<uint64_t>(insn.a) << 32 |
                                              insn.b);
        seed = common::hash_combine(seed, insn.c);
        for (uint32_t i = 0; i < count; i++)
            seed = common::hash_combine(seed, operand[i]);
        return seed;
    }

    bool operator==(const Shape &other) const
    {
        if (insn.op != other.insn.op || insn.type != other.insn.type ||
            insn.flags != other.insn.flags || insn.a != other.insn.a ||
            insn.b != other.insn.b || insn.c != other.insn.c ||
            count != other.count)
            return false;
        for (uint32_t i = 0; i < count; i++)
            if (operand[i] != other.operand[i])
                return false;
        return !signature ||
               std::equal(signature,
                          signature + 3 +
                              2 * VIR_SIGNATURE_GROUP_COUNT(signature[0]),
                          other.signature);
    }
};

/* block b's hash, 0: it is not one to merge */
uint32_t block_hash(vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const uint32_t t = vir::block_terminator(f, b);
    uint64_t seed = k.insn_count;
    Shape shape;

    if (!t || f->insns[t].op != vir::Op::Trap || k.insn_count > INSNS_MAX ||
        (k.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return 0;
    for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
        if (!shape.read(f, k, v))
            return 0;
        seed = shape.hash(seed);
    }
    return common::hash_u64(seed) | 1;
}

bool blocks_are_equal(vir::Function *f, uint32_t one, uint32_t other)
{
    const vir::Block &k = f->blocks[one], &k2 = f->blocks[other];
    Shape shape, shape2;

    if (k.insn_count != k2.insn_count)
        return false;
    for (uint32_t i = 0; i < k.insn_count; i++)
        if (!shape.read(f, k, k.first + i) ||
            !shape2.read(f, k2, k2.first + i) || !(shape == shape2))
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
