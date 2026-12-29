/*
 * wide-stores: a loop that stores one 16-byte vector twice, side by side, stores 32 bytes once.
 *
 *     v1:i32x4 = vsplat v0              v1:i32x4 = vsplat v0
 *     br b1                             v2:i64x4 = vjoin v1, v1
 *     b1:                        =>     br b1
 *       store.4 p, v1                   b1:
 *       v3:ptr = ptradd p, 16             store.8 p, v2
 *       store.4 v3, v1
 *
 * What a fill is whose pattern is 32 bytes (Skia's memset16 to memset64): a register of sixteen
 * bytes holds it, so promotion and merge-stores make two stores of what the source copied at
 * once.  For x86-64 with AVX, whose stores of 32 bytes cost what one of 16 does.
 *
 * The join is one instruction, made behind the vector, so the vector is from in front of the loop
 * that the stores are in: elsewhere two stores are as short.  Within a block, the wide store
 * stands where the second was, and an address that only the higher store read goes; nothing between the two may read or write the first one's bytes
 * (accessed-bytes.h).  A private slot keeps the width its loads have.
 */
#include <stdlib.h>

#include <array>
#include <bit>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
#include "accessed-bytes.h"

namespace vir
{

namespace
{

constexpr uint32_t HALF = 16, PENDING_STORES_MAX = 16;

/* per instruction (f->scratch): the store goes; the vector is joined; or, JOINED and the number
   of the earlier store, it becomes the store of both */
constexpr uint32_t GONE = 1, JOIN = 2, JOINED = 3;

struct HalfStore {
    uint32_t insn = 0;
    Bytes bytes;
};

/* a store of a vector that an instruction in front of `loop` made; not a call's result or a
   parameter, right behind which nothing may stand */
bool is_half(const vir::Function *f, const vir::Insn &in, uint32_t loop)
{
    if (in.op != vir::Op::Store || in.b < f->constant_count || in.b >= loop)
        return false;
    const vir::Insn &vector = f->insns[in.b];
    if (!vir::type_is_vector(vector.type) ||
        vir::type_size(vector.type) != HALF)
        return false;
    return vector.op == vir::Op::Load ||
           (vir::opcode_info(vector.op).effects == vir::VirEffectP &&
            vector.op != vir::Op::Param && vector.op != vir::Op::Bparam &&
            vector.op != vir::Op::Proj);
}

/* the bytes from x to y, 0: not known */
int64_t distance(const Bytes &x, const Bytes &y)
{
    if (x.root != y.root)
        return 0;
    return static_cast<int64_t>(static_cast<uint64_t>(y.offset) -
                                static_cast<uint64_t>(x.offset));
}

/* the block's pairs, in mark; how many */
uint32_t block_pairs(const vir::Function *f, const vir::Block &k, uint32_t loop,
                     const uint8_t *escaped, uint32_t *mark)
{
    std::array<HalfStore, PENDING_STORES_MAX> pending = {};
    uint32_t count = 0, joined = 0;

    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        if (in.op != vir::Op::Store && in.op != vir::Op::Load) {
            const uint32_t effects = vir::opcode_info(in.op).effects &
                                     static_cast<uint32_t>(~vir::VirEffectUf);
            if (effects != vir::VirEffectP || in.op == vir::Op::X86)
                count = 0;
            continue;
        }
        if (in.flags & vir::VirInsnFlagVol) {
            count = 0;
            continue;
        }
        const HalfStore store = {.insn = i,
                                 .bytes = accessed_bytes(f, in, escaped)};
        bool half = is_half(f, in, loop) && !store.bytes.is_private;
        for (uint32_t j = 0; j < count; j++) {
            const Bytes &other = pending[j].bytes;
            const int64_t apart = distance(other, store.bytes);
            const bool pair = half && f->insns[pending[j].insn].b == in.b &&
                              (apart == HALF || apart == -int64_t{HALF});
            if (pair) {
                mark[pending[j].insn] = GONE;
                mark[i] = JOINED + pending[j].insn;
                mark[in.b] = JOIN;
                joined++;
                half = false;
            }
            if (pair || may_overlap(other, store.bytes)) {
                pending[j] = pending[--count];
                j--;
            }
        }
        if (half && count < PENDING_STORES_MAX)
            pending[count++] = store;
    }
    return joined;
}

/* the stores of a pair: the lower one's instruction, and the higher one's */
struct Pair {
    uint32_t low, high;
};

Pair pair_of(const vir::Function *f, uint32_t earlier, uint32_t later,
             const uint8_t *escaped)
{
    if (distance(accessed_bytes(f, f->insns[earlier], escaped),
                 accessed_bytes(f, f->insns[later], escaped)) > 0)
        return {.low = earlier, .high = later};
    return {.low = later, .high = earlier};
}

/* the address that only a pair's higher store reads goes: no later row removes it below -O2 */
void addresses_drop(vir::Function *f, const uint8_t *escaped, uint32_t *mark)
{
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    if (!uses)
        return;
    vir::uses_count(f, uses.get());
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        if (mark[i] < JOINED)
            continue;
        const Pair pair = pair_of(f, mark[i] - JOINED, i, escaped);
        const uint32_t address = f->insns[pair.high].a;
        if (f->insns[address].op != vir::Op::Ptradd || uses.get()[address] != 1)
            continue;
        mark[address] = GONE;
        for (uint32_t d = 0; d < f->debug_value_count; d++)
            if (f->debug_values[d].value == address)
                f->debug_values[d].value = 0;
    }
}

} // namespace

bool wide_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    if (ctx->vector_bytes < 2 * HALF || ctx->no_vectors ||
        ctx->aligned_accesses ||
        vir::target_traits(f).vector_bytes_max < 2 * HALF || !vir::cfg_build(f))
        return false;
    const uint8_t *escaped = vir::alias::slots_escaping(f);
    uint32_t *mark = f->scratch;
    uint32_t *loop_first = vir::context_get()->bs[6];
    const uint32_t block_count = f->block_count;
    uint32_t joined = 0;

    loops_note(f, loop_first);
    for (uint32_t i = 0; i < f->insn_count; i++)
        mark[i] = 0;
    for (uint32_t b = 0; b < block_count; b++)
        if (loop_first[b])
            joined +=
                block_pairs(f, f->blocks[b], loop_first[b], escaped, mark);
    if (!joined)
        return false;
    addresses_drop(f, escaped, mark);
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (mark[i] < JOINED && mark[i] != GONE)
                ed.copy(i);
            if (mark[i] == JOIN) { /* (the join's number for the stores) */
                const uint32_t v = ed.resolve(i);
                mark[i] = ed.insert({.op = vir::Op::Vjoin,
                                     .type = vir::Type::I64x4,
                                     .a = v,
                                     .b = v},
                                    i);
            } else if (mark[i] >= JOINED) {
                const vir::Insn from =
                    f->insns[pair_of(f, mark[i] - JOINED, i, escaped).low];
                ed.insert({.op = vir::Op::Store,
                           .type = vir::Type::Void,
                           .flags = static_cast<uint16_t>(
                               3u | (from.flags & 15u << 4)),
                           .a = ed.resolve(from.a),
                           .b = ed.resolve(mark[from.b])},
                          i);
            }
        }
    }
    ctx->changes += joined;
    return ed.finish();
}

} // namespace vir
