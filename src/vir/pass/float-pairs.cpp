/*
 * float-pairs (from -O2; x86-64): two floats that are computed the same way and stored side by side
 * are two lanes of one vector.
 *
 *     v2 = load.4 p                     v0:f64 = load.8 p
 *     v3 = fmul v2, v0                  v2:f32x4 = v0 (two lanes)
 *     v4 = fadd v3, 1.0                 v3 = fmul v2, (v0, v1)
 *     store.4 q, v4              =>     v4 = fadd v3, (1.0, 2.0)
 *     v5 = load.4 p+4                   v5:f64 = vextract v4, 0
 *     v6 = fmul v5, v1                  store.8 q, v5
 *     v7 = fadd v6, 2.0
 *     store.4 q+4, v7
 *
 * Two floats joined to one number of 8 bytes, a class of two that is copied or returned, are such
 * a start as well.
 *
 * An x and a y: Skia's points, and the corners of its rectangles.  From the stores back through
 * the arithmetic, a pair of values is
 *   - one operation, of two values that nothing else reads,
 *   - one load, of floats side by side that nothing writes in between,
 *   - the two lanes of a vector,
 *   - a constant, or
 *   - put together (unpcklps; shufps for one value twice), which is an instruction more.
 * The pairs are made when that is fewer instructions than the floats take one by one; a load that
 * its reader would take from memory is none there.  The operands of a sum or a product change
 * places when they match better so.
 *
 * Within a block; the pair is made where the second store was.  The lanes above the two hold
 * whatever the operands had there, which an fenv function could see.
 *
 * As LLVM's SLP vectorizer, from its store seeds, for two floats.
 */
#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "accessed-bytes.h"
#include "halves.h"

namespace vir
{

namespace
{

constexpr uint32_t FLOAT_STORES_MAX = 16, FLOAT_DEPTH_MAX = 8, MADE_MAX = 32;

/* per instruction (f->scratch): it goes, or, JOINED and the number of the earlier store, it
   becomes the store of both */
constexpr uint32_t GONE = 1, JOINED = 3;
/* ... or the number of 8 bytes that is two floats joined (HalfBuilder::pair) is made this way */
constexpr uint32_t VALUE = 2;

enum class PairKind : uint8_t {
    Operation,
    Load,
    Lanes,
    Constant,
    Gathered,
    Made /* for a pair before this one: in a register */
};

/* the pairs put together or loaded so far in this block, and (when they are) the vector */
struct Made {
    std::array<std::array<uint32_t, 3>, MADE_MAX> pair = {};
    uint32_t count = 0;

    uint32_t find(uint32_t x, uint32_t y) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (pair[i][0] == x && pair[i][1] == y)
                return i;
        return count;
    }
    void add(uint32_t x, uint32_t y, uint32_t v)
    {
        if (find(x, y) == count && count < MADE_MAX)
            pair[count++] = {x, y, v};
    }
};

struct FloatStore {
    uint32_t insn = 0;
    Bytes bytes;
};

struct FloatPairs {
    const vir::Function *f = nullptr;
    const uint8_t *escaped = nullptr;
    const uint32_t *uses = nullptr;
    /* the stores looked at: the earlier, and the later, where the pair is made */
    uint32_t earlier = 0, at = 0, block_first = 0;
    Made made;

    void block_begin(const vir::Block &k)
    {
        block_first = k.first + k.parameter_count;
        made.count = 0;
    }

    static bool is_operation(vir::Op op)
    {
        return op == vir::Op::Fadd || op == vir::Op::Fsub ||
               op == vir::Op::Fmul || op == vir::Op::Fmin ||
               op == vir::Op::Fmax || op == vir::Op::Fneg ||
               op == vir::Op::Fabs;
    }
    static bool is_unary(vir::Op op)
    {
        return op == vir::Op::Fneg || op == vir::Op::Fabs;
    }
    bool is_own_load(uint32_t v) const
    {
        return f->insns[v].op == vir::Op::Load && uses[v] == 1 &&
               v >= block_first;
    }
    bool loads_pair(uint32_t x, uint32_t y) const;
    PairKind kind(uint32_t x, uint32_t y, uint32_t depth) const;
    /* how well x and y go together, for the choice of a sum's operands */
    uint32_t likeness(uint32_t x, uint32_t y) const
    {
        switch (kind(x, y, 0)) {
        case PairKind::Load:
        case PairKind::Lanes:
            return 4;
        case PairKind::Operation:
            return 3;
        case PairKind::Constant:
        case PairKind::Made:
            return 2;
        case PairKind::Gathered:
            break;
        }
        return x == y;
    }
    /* y's operands, in the order that goes with x's */
    std::array<uint32_t, 2> operands_beside(const vir::Insn &x,
                                            const vir::Insn &y) const
    {
        if ((x.op == vir::Op::Fadd || x.op == vir::Op::Fmul) &&
            likeness(x.a, y.b) + likeness(x.b, y.a) >
                likeness(x.a, y.a) + likeness(x.b, y.b))
            return {y.b, y.a};
        return {y.a, y.b};
    }
    /* the scalar operations compute in x and y, which nothing reads again: no copies of them */
    bool is_overwritten(uint32_t x, uint32_t y) const
    {
        return x >= f->constant_count && y >= f->constant_count &&
               uses[x] == 1 && uses[y] == 1;
    }
    bool is_folded(uint32_t x, uint32_t y) const
    {
        return is_own_load(x) && is_own_load(y) && loads_pair(x, y);
    }
    int saved(uint32_t x, uint32_t y, uint32_t depth) const;
    bool is_worth(uint32_t x, uint32_t y, bool joined) const;
    void note(uint32_t x, uint32_t y, uint32_t depth);
};

bool FloatPairs::loads_pair(uint32_t x, uint32_t y) const
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];
    if (x < block_first || y < block_first || uses[x] != uses[y] ||
        (p.flags | q.flags) & vir::VirInsnFlagVol)
        return false;
    Bytes bytes = accessed_bytes(f, p, escaped);
    const Bytes second = accessed_bytes(f, q, escaped);
    if (bytes.root != second.root || bytes.is_private != second.is_private ||
        static_cast<uint64_t>(second.offset) -
                static_cast<uint64_t>(bytes.offset) !=
            4)
        return false;
    bytes.size = 8;
    for (uint32_t i = std::min(x, y) + 1; i < at; i++) {
        const vir::Insn &in = f->insns[i];
        if (i == earlier || !vir::alias::may_write(in.op))
            continue;
        if (in.op != vir::Op::Store ||
            may_overlap(accessed_bytes(f, in, escaped), bytes))
            return false;
    }
    return true;
}

PairKind FloatPairs::kind(uint32_t x, uint32_t y, uint32_t depth) const
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];

    if (made.find(x, y) < made.count)
        return PairKind::Made;
    if (p.op == vir::Op::Fconst && q.op == vir::Op::Fconst)
        return PairKind::Constant;
    if (x == y || p.op != q.op || p.flags != q.flags)
        return PairKind::Gathered;
    if (p.op == vir::Op::Load && loads_pair(x, y))
        return PairKind::Load;
    if (p.op == vir::Op::Vextract && p.a == q.a && !(p.b & 1) &&
        q.b == p.b + 1 && vir::type_size(f->insns[p.a].type) == 16)
        return PairKind::Lanes;
    if (is_operation(p.op) && uses[x] == 1 && uses[y] == 1 &&
        x >= block_first && y >= block_first && depth < FLOAT_DEPTH_MAX)
        return PairKind::Operation;
    return PairKind::Gathered;
}

/* how many instructions fewer the pair is than x and y */
int FloatPairs::saved(uint32_t x, uint32_t y, uint32_t depth) const
{
    switch (kind(x, y, depth)) {
    case PairKind::Load:
        /* (read again, by the larger beside the smaller: those may be a pair or not) */
        return uses[x] == 1;
    case PairKind::Lanes:
        return 1;
    case PairKind::Made: /* (the loads have gone with both of their readers) */
        return f->insns[x].op == vir::Op::Load;
    case PairKind::Constant:
        return 0;
    case PairKind::Gathered:
        /* (loads that their readers took from memory are made as well) */
        if (x != y && (is_own_load(x) || is_own_load(y)))
            return -2;
        return -1;
    case PairKind::Operation:
        break;
    }
    const vir::Insn &p = f->insns[x], &q = f->insns[y];
    if (is_unary(p.op))
        return 1 + saved(p.a, q.a, depth + 1);
    const std::array<uint32_t, 2> beside = operands_beside(p, q);
    int sum =
        1 + saved(p.a, beside[0], depth + 1) + saved(p.b, beside[1], depth + 1);
    /* (a load that is a memory operand of the scalar operation, but not of this) */
    const bool commutes = p.op == vir::Op::Fadd || p.op == vir::Op::Fmul;
    if ((is_folded(p.b, beside[1]) && is_overwritten(p.a, beside[0])) ||
        (is_folded(p.a, beside[0]) && commutes &&
         is_overwritten(p.b, beside[1])))
        sum -= 2;
    return sum;
}

struct PairBuilder {
    FloatPairs &pairs;
    HalfBuilder make;

    /* 8 bytes as the lower lanes; nothing reads the upper ones (arch/x64/vir/operators.cpp) */
    uint32_t lanes(uint32_t both) const
    {
        return make.as(make.insn(vir::Op::Vsplat, vir::Type::F64x2, both, 0, 0),
                       vir::Type::F32x4);
    }
    uint32_t gathered(uint32_t x, uint32_t y) const
    {
        return lanes(make.pair(make.ed->resolve(x), make.ed->resolve(y),
                               vir::Type::F64));
    }
    uint32_t loaded(const vir::Insn &low) const
    {
        /* (8 bytes, as aligned as the lower 4 are) */
        uint32_t alignment = VIR_INSN_FLAG_ALIGN_LOG2(low.flags);
        if (!alignment)
            alignment = 2;
        return lanes(make.insn(vir::Op::Load, vir::Type::F64,
                               make.ed->resolve(low.a), 0, 0,
                               static_cast<uint16_t>(3u | alignment << 4)));
    }
    uint32_t build(uint32_t x, uint32_t y, uint32_t depth) const;
};

uint32_t PairBuilder::build(uint32_t x, uint32_t y, uint32_t depth) const
{
    const vir::Insn p = pairs.f->insns[x], q = pairs.f->insns[y];
    const PairKind kind = pairs.kind(x, y, depth);

    if (kind == PairKind::Lanes) {
        const uint32_t whole = make.as(make.ed->resolve(p.a), vir::Type::F64x2);
        if (!p.b)
            return make.as(whole, vir::Type::F32x4);
        return lanes(
            make.insn(vir::Op::Vextract, vir::Type::F64, whole, p.b / 2, 0));
    }
    if (kind != PairKind::Operation) {
        if (kind == PairKind::Made)
            return pairs.made.pair[pairs.made.find(x, y)][2];
        uint32_t v = 0;
        if (kind == PairKind::Load)
            v = loaded(p);
        else
            v = gathered(x, y);
        pairs.made.add(x, y, v);
        return v;
    }
    const std::array<uint32_t, 2> beside = pairs.operands_beside(p, q);
    const uint32_t a = build(p.a, beside[0], depth + 1);
    uint32_t b = 0;
    if (!FloatPairs::is_unary(p.op))
        b = build(p.b, beside[1], depth + 1);
    return make.insn(p.op, vir::Type::F32x4, a, b, 0, p.flags);
}

/* the pair is computed: stores of constants and copies are left to merge-stores, which joins more
   than two; two floats that something joined may be loaded as one */
bool FloatPairs::is_worth(uint32_t x, uint32_t y, bool joined) const
{
    const PairKind is = kind(x, y, 0);

    return ((joined && is == PairKind::Load) || is == PairKind::Operation ||
            is == PairKind::Lanes) &&
           1 + saved(x, y, 0) > 0;
}

/* the pair is made: the vectors it is made of are there for the next one */
void FloatPairs::note(uint32_t x, uint32_t y, uint32_t depth)
{
    const vir::Insn &p = f->insns[x], &q = f->insns[y];
    const PairKind is = kind(x, y, depth);

    if (is == PairKind::Operation) {
        const std::array<uint32_t, 2> beside = operands_beside(p, q);
        note(p.a, beside[0], depth + 1);
        if (!is_unary(p.op))
            note(p.b, beside[1], depth + 1);
    } else if (is != PairKind::Lanes) {
        made.add(x, y, 0);
    }
}

/* 4 when y is right behind x, -4 when in front of it, else 0 */
int distance(const Bytes &x, const Bytes &y)
{
    if (x.root != y.root || x.is_private != y.is_private)
        return 0;
    const uint64_t apart =
        static_cast<uint64_t>(y.offset) - static_cast<uint64_t>(x.offset);
    if (apart == 4)
        return 4;
    if (0 - apart == 4)
        return -4;
    return 0;
}

/* the stores in the order of their addresses */
std::array<uint32_t, 2> in_order(const FloatPairs &pairs)
{
    const vir::Function *f = pairs.f;
    const int apart =
        distance(accessed_bytes(f, f->insns[pairs.earlier], pairs.escaped),
                 accessed_bytes(f, f->insns[pairs.at], pairs.escaped));

    if (apart == 4)
        return {pairs.earlier, pairs.at};
    return {pairs.at, pairs.earlier};
}

/* v is the low 8 bytes of two floats that were put together for it */
bool is_joined(const FloatPairs &pairs, uint32_t v,
               std::array<uint32_t, 2> *halves)
{
    const vir::Function *f = pairs.f;
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Vextract || in.type != vir::Type::F64 || in.b)
        return false;
    const vir::Insn &cast = f->insns[in.a];
    if (cast.op != vir::Op::Bitcast || pairs.uses[in.a] != 1)
        return false;
    const vir::Insn &insert = f->insns[cast.a];
    if (insert.op != vir::Op::Vinsert || insert.type != vir::Type::F32x4 ||
        insert.c != 1 || pairs.uses[cast.a] != 1)
        return false;
    const vir::Insn &splat = f->insns[insert.a];
    if (splat.op != vir::Op::Vsplat || pairs.uses[insert.a] != 1)
        return false;
    *halves = {splat.a, insert.b};
    return true;
}

/* the block's pairs, in mark; how many */
uint32_t block_pairs(FloatPairs &pairs, const vir::Block &k, bool is_strict,
                     uint32_t *mark)
{
    const vir::Function *f = pairs.f;
    std::array<FloatStore, FLOAT_STORES_MAX> pending = {};
    uint32_t count = 0, joined = 0;

    pairs.block_begin(k);
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn &in = f->insns[i];

        mark[i] = 0;
        std::array<uint32_t, 2> halves = {};
        if (is_joined(pairs, i, &halves)) {
            pairs.earlier = pairs.at = i;
            /* (the unpcklps goes) */
            if (pairs.is_worth(halves[0], halves[1], true)) {
                pairs.note(halves[0], halves[1], 0);
                mark[i] = VALUE;
                joined++;
            }
            continue;
        }
        if (in.op != vir::Op::Store && in.op != vir::Op::Load) {
            /* (no fenv function: what an operation raises is not seen) */
            const uint32_t effects =
                vir::opcode_info(in.op).effects &
                ~static_cast<uint32_t>(vir::VirEffectUf | vir::VirEffectF);
            if (effects != vir::VirEffectP || in.op == vir::Op::X86)
                count = 0;
            continue;
        }
        if (in.flags & vir::VirInsnFlagVol) {
            count = 0;
            continue;
        }
        const FloatStore store = {
            .insn = i, .bytes = accessed_bytes(f, in, pairs.escaped)};
        bool is_float =
            in.op == vir::Op::Store && f->insns[in.b].type == vir::Type::F32;
        for (uint32_t j = 0; j < count; j++) {
            bool pair = is_float && distance(pending[j].bytes, store.bytes);

            if (pair) {
                pairs.earlier = pending[j].insn;
                pairs.at = i;
                const std::array<uint32_t, 2> order = in_order(pairs);
                const vir::Insn &low = f->insns[order[0]],
                                &high = f->insns[order[1]];
                /* (and one store for two) */
                pair =
                    (!is_strict || VIR_INSN_FLAG_ALIGN_LOG2(low.flags) >= 3) &&
                    pairs.is_worth(low.b, high.b, false);
                if (pair)
                    pairs.note(low.b, high.b, 0);
            }
            if (pair) {
                mark[pending[j].insn] = GONE;
                mark[i] = JOINED + pending[j].insn;
                joined++;
                is_float = false;
            }
            if (pair || may_overlap(pending[j].bytes, store.bytes)) {
                pending[j] = pending[--count];
                j--;
            }
        }
        if (is_float && count < FLOAT_STORES_MAX)
            pending[count++] = store;
    }
    return joined;
}

} // namespace

bool float_pairs_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->flags & vir::VirFunctionFlagFenv)
        return false;
    common::AutoFree uses =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    if (!uses)
        return false;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            uses[*o]++;
    }
    FloatPairs pairs = {
        .f = f, .escaped = vir::alias::slots_escaping(f), .uses = uses};
    uint32_t *mark = f->scratch;
    const uint32_t block_count = f->block_count;
    uint32_t joined = 0;
    for (uint32_t b = 0; b < block_count; b++)
        joined += block_pairs(pairs, f->blocks[b], ctx->aligned_accesses, mark);
    if (!joined)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        pairs.block_begin(old);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (!mark[i])
                ed.copy(i);
            if (mark[i] < VALUE)
                continue;
            pairs.earlier = pairs.at = i;
            std::array<uint32_t, 2> halves = {};
            uint32_t low = 0;
            if (mark[i] == VALUE) {
                is_joined(pairs, i, &halves);
            } else {
                pairs.earlier = mark[i] - JOINED;
                const std::array<uint32_t, 2> order = in_order(pairs);
                low = order[0];
                halves = {f->insns[low].b, f->insns[order[1]].b};
            }
            const PairBuilder builder = {.pairs = pairs,
                                         .make = {.ed = &ed, .at = i}};
            const HalfBuilder &make = builder.make;
            const uint32_t v = builder.build(halves[0], halves[1], 0);
            const uint32_t both = make.insn(vir::Op::Vextract, vir::Type::F64,
                                            make.as(v, vir::Type::F64x2), 0, 0);
            if (mark[i] == VALUE) {
                ed.replace(i, both);
                continue;
            }
            const vir::Insn store = f->insns[low];
            make.insn(vir::Op::Store, vir::Type::Void, ed.resolve(store.a),
                      both, 0,
                      static_cast<uint16_t>(3u | (store.flags & 15u << 4)));
        }
    }
    ctx->changes += joined;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
