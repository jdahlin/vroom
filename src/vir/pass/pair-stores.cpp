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
 * as two f64 (vir/pass/slot-promotion.cpp makes the lanes).  One store is shorter, and a load of the
 * 16 bytes later can be forwarded from it, which it cannot from two.
 *
 * On x86-64 the low lanes of two vectors, or two doubles, are joined too:
 *
 *     store.8 p, v1  (f64)              v3:f64x2 = vsplat v1
 *     v2:ptr = ptradd p, 8       =>     v4:f64x2 = vinsert v3, v5, 1
 *     store.8 v2, v5 (f64)              store.8 p, v4
 *
 * One shuffle (unpcklpd) for one store, as many instructions: SkRect's two corners, computed as
 * two vectors and copied as four floats.  Not two that were only loaded, whose copy is two moves
 * either way, nor constants (merge-stores); arm64 has `stp`.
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
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
#include "accessed-bytes.h"

namespace vir
{

namespace
{

/* a store of 8 bytes: a lane of a vector (0: none), a double that is computed */
struct LaneStore {
    uint32_t insn = 0, vector = 0, lane = 0;
    bool is_double = false;
    Bytes bytes;
};

constexpr uint32_t LANE_STORES_MAX = 16;

/* per instruction (f->scratch): it goes, or, JOINED and the number of the earlier store, it
   becomes the store of both */
constexpr uint32_t GONE = 1, JOINED = 2;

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

/* v is a double in a vector register that some instruction made */
bool is_computed_double(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    if (in.type != vir::Type::F64 || v < f->constant_count ||
        in.op == vir::Op::Load)
        return false;
    /* (the upper lane alone has a store: movhps) */
    return in.op != vir::Op::Vextract || !in.b;
}

/* 8 when y is right behind x, -8 when in front of it, else 0 */
int distance(const LaneStore &x, const LaneStore &y)
{
    if (x.bytes.root != y.bytes.root ||
        x.bytes.is_private != y.bytes.is_private)
        return 0;
    const uint64_t apart = static_cast<uint64_t>(y.bytes.offset) -
                           static_cast<uint64_t>(x.bytes.offset);
    if (apart == 8)
        return 8;
    if (0 - apart == 8)
        return -8;
    return 0;
}

/* whether the two are better stored as one; is_strict: not wider than its claimed alignment */
bool are_a_pair(const vir::Function *f, const LaneStore &x, const LaneStore &y,
                bool is_strict)
{
    const int apart = distance(x, y);

    if (!apart)
        return false;
    uint32_t low = x.insn;
    if (apart < 0)
        low = y.insn;
    if (is_strict && VIR_INSN_FLAG_ALIGN_LOG2(f->insns[low].flags) < 4)
        return false;
    if (x.vector && x.vector == y.vector && x.lane != y.lane)
        return (x.lane == 0) == (apart == 8);
    return vir::target_traits(f).joins_doubles && x.is_double && y.is_double;
}

/* the block's pairs, in mark; how many */
uint32_t block_pairs(const vir::Function *f, const vir::Block &k,
                     const uint8_t *escaped, bool is_strict, uint32_t *mark)
{
    std::array<LaneStore, LANE_STORES_MAX> pending = {};
    uint32_t count = 0, joined = 0;

    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn in = f->insns[i];

        mark[i] = 0;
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
        LaneStore store = {.insn = i,
                           .vector = 0,
                           .lane = 0,
                           .is_double = false,
                           .bytes = accessed_bytes(f, in, escaped)};
        if (in.op == vir::Op::Store && store.bytes.size == 8) {
            store.vector = lane_of(f, in.b, &store.lane);
            store.is_double = is_computed_double(f, in.b);
        }
        for (uint32_t j = 0; j < count; j++) {
            const bool pair = (store.vector || store.is_double) &&
                              are_a_pair(f, pending[j], store, is_strict);

            if (pair) {
                mark[pending[j].insn] = GONE;
                mark[i] = JOINED + pending[j].insn;
                joined++;
                store.vector = 0;
                store.is_double = false;
            }
            if (pair || may_overlap(pending[j].bytes, store.bytes)) {
                pending[j] = pending[--count];
                j--;
            }
        }
        if ((store.vector || store.is_double) && count < LANE_STORES_MAX)
            pending[count++] = store;
    }
    return joined;
}

/* stores `earlier` and `at` as one, in place of at */
void joined_store(vir::Editor &ed, uint32_t earlier, uint32_t at,
                  const uint8_t *escaped)
{
    const vir::Function *f = ed.f;
    LaneStore x = {.insn = earlier}, y = {.insn = at};
    x.bytes = accessed_bytes(f, f->insns[earlier], escaped);
    y.bytes = accessed_bytes(f, f->insns[at], escaped);
    uint32_t low = earlier, high = at;
    if (distance(x, y) < 0)
        low = at, high = earlier;
    uint32_t lane = 0, high_lane = 0;
    uint32_t v = lane_of(f, f->insns[low].b, &lane);
    if (!v || lane || v != lane_of(f, f->insns[high].b, &high_lane) ||
        !high_lane) {
        const uint32_t splat = ed.insert({.op = vir::Op::Vsplat,
                                          .type = vir::Type::F64x2,
                                          .a = ed.resolve(f->insns[low].b)},
                                         at);
        v = ed.insert({.op = vir::Op::Vinsert,
                       .type = vir::Type::F64x2,
                       .a = splat,
                       .b = ed.resolve(f->insns[high].b),
                       .c = 1},
                      at);
    } else {
        v = ed.resolve(v);
    }
    const vir::Insn from = f->insns[low];
    const uint32_t lane_bytes = vir::type_lane_size(f->insns[v].type);
    ed.insert({.op = vir::Op::Store,
               .type = vir::Type::Void,
               .flags = static_cast<uint16_t>(
                   static_cast<uint32_t>(std::countr_zero(lane_bytes)) |
                   (from.flags & 15u << 4)),
               .a = ed.resolve(from.a),
               .b = v},
              at);
}

} // namespace

bool pair_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint8_t *escaped = vir::alias::slots_escaping(f);
    uint32_t *mark = f->scratch;
    const uint32_t block_count = f->block_count;
    uint32_t joined = 0;

    for (uint32_t b = 0; b < block_count; b++)
        joined +=
            block_pairs(f, f->blocks[b], escaped, ctx->aligned_accesses, mark);
    if (!joined)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (!mark[i])
                ed.copy(i);
            else if (mark[i] >= JOINED)
                joined_store(ed, mark[i] - JOINED, i, escaped);
        }
    }
    ctx->changes += joined;
    return ed.finish();
}

} // namespace vir
