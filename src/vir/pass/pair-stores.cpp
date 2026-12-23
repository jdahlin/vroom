/*
 * pair-stores: the two 8-byte lanes of one vector stored next to each other are one store of the
 * vector.
 *
 *     v1:f64 = vextract v0, 0
 *     v2:f64 = vextract v0, 1
 *     store.8 p, v1                     store.8 p, v0
 *     v3:ptr = ptradd p, 8      =>
 *     store.8 v3, v2
 *
 * What a class of 16 bytes returned by an inlined function leaves when it is stored: it travels
 * as two f64 (vir/pass/pair-loads.cpp makes the lanes).  One store is shorter, and a load of the
 * 16 bytes later can be forwarded from it, which it cannot from two.
 *
 * Within a block; the vector is stored where the second lane was, so nothing between the two
 * stores may read or write the first one's bytes: an access from the same address at other bytes
 * and one of a private slot (vir/alias.h: slots_escaping) do not, anything else that touches
 * memory may.  Volatile stores stay as they are.
 */
#include <array>
#include <bit>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the bytes of an access: a slot's when private, else from an address value */
struct Bytes {
    uint32_t root;
    bool is_private;
    int64_t offset;
    uint64_t size;
};

struct LaneStore {
    uint32_t insn, vector, lane;
    Bytes bytes;
};

constexpr uint32_t LANE_STORES_MAX = 16;

Bytes accessed_bytes(const vir::Function *f, const vir::Insn &in,
                     const uint8_t *escaped)
{
    vir::alias::SlotRange range = {};
    Bytes bytes = {.root = in.a,
                   .is_private = false,
                   .offset = 0,
                   .size = vir::alias::access_bytes(f, &in)};

    if (vir::alias::slot_address(f, in.a, &range.slot, &range.offset)) {
        bytes.root = range.slot;
        bytes.offset = range.offset;
        bytes.is_private = !escaped[range.slot];
        /* (two addresses of an escaped slot are different constants: known by the slot) */
        if (!bytes.is_private)
            bytes.root += f->insn_count;
        return bytes;
    }
    uint64_t offset = 0;
    bytes.root = vir::alias::without_constants(f, in.a, &offset);
    bytes.offset = static_cast<int64_t>(offset);
    return bytes;
}

bool may_overlap(const Bytes &x, const Bytes &y)
{
    if (x.is_private != y.is_private)
        return false;
    if (x.root != y.root)
        return !x.is_private;
    const auto apart =
        static_cast<uint64_t>(y.offset) - static_cast<uint64_t>(x.offset);
    return apart < x.size || 0 - apart < y.size;
}

/* the 16-byte vector of which v is an 8-byte lane, 0: none */
uint32_t lane_of(const vir::Function *f, uint32_t v, uint32_t *lane)
{
    while (f->insns[v].op == vir::Op::Bitcast &&
           !vir::type_is_vector(f->insns[f->insns[v].a].type))
        v = f->insns[v].a;
    const vir::Insn &in = f->insns[v];
    if (in.op != vir::Op::Vextract || vir::type_size(in.type) != 8)
        return 0;
    *lane = in.b;
    v = in.a;
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    return v;
}

/* whether the two store the lanes of one vector as they lie in it */
bool are_a_pair(const LaneStore &x, const LaneStore &y)
{
    const LaneStore *low = &x, *high = &y;

    if (x.lane)
        low = &y, high = &x;
    return x.vector && x.vector == y.vector && !low->lane && high->lane == 1 &&
           low->bytes.root == high->bytes.root &&
           low->bytes.is_private == high->bytes.is_private &&
           static_cast<uint64_t>(high->bytes.offset) -
                   static_cast<uint64_t>(low->bytes.offset) ==
               8;
}

/* the later of the pair becomes the vector's store, the earlier goes */
void pair_join(vir::Function *f, const LaneStore &first, const LaneStore &last)
{
    uint32_t low = first.insn;
    if (first.lane)
        low = last.insn;
    const vir::Insn from = f->insns[low];
    const vir::Type type = f->insns[last.vector].type;
    const uint32_t lane_bytes = vir::type_size(vir::type_element(type));
    vir::Insn &joined = f->insns[last.insn];

    joined.a = from.a;
    joined.b = last.vector;
    joined.flags = static_cast<uint16_t>(
        static_cast<uint32_t>(std::countr_zero(lane_bytes)) |
        (from.flags & 15u << 4));
    f->insns[first.insn] =
        vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
}

} // namespace

bool pair_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t joined = 0;
    const uint8_t *escaped = vir::alias::slots_escaping(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        std::array<LaneStore, LANE_STORES_MAX> pending = {};
        uint32_t count = 0;

        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            const vir::Insn in = f->insns[i];

            if (in.op != vir::Op::Store && in.op != vir::Op::Load) {
                const uint32_t effects =
                    vir::opcode_info(in.op).effects &
                    static_cast<uint32_t>(~vir::VirEffectUf);
                if (effects != vir::VirEffectP || in.op == vir::Op::X86)
                    count = 0;
                continue;
            }
            if (in.flags & vir::VirInsnFlagVol) {
                count = 0;
                continue;
            }
            LaneStore store = {.insn = i,
                               .vector = 0,
                               .lane = 0,
                               .bytes = accessed_bytes(f, in, escaped)};
            if (in.op == vir::Op::Store && store.bytes.size == 8)
                store.vector = lane_of(f, in.b, &store.lane);
            for (uint32_t j = 0; j < count; j++) {
                const bool pair = are_a_pair(pending[j], store);

                if (pair) {
                    pair_join(f, pending[j], store);
                    joined++;
                    store.vector = 0;
                }
                if (pair || may_overlap(pending[j].bytes, store.bytes)) {
                    pending[j] = pending[--count];
                    j--;
                }
            }
            if (store.vector && count < LANE_STORES_MAX)
                pending[count++] = store;
        }
    }
    if (!joined)
        return false;
    ctx->changes += joined;
    vir::function_compact(f);
    return true;
}

} // namespace vir
