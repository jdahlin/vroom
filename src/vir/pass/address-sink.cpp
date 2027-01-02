/*
 * address-sink (x86-64: -O0, -O1; arm64: from -O1): the address computation of a load or store, built where the
 * front end evaluated the lvalue, is moved to right before its access, so the lowering sees base,
 * scaled index, displacement and access next to each other and makes them one operand
 * (arch/x64/vir/folds.cpp: movl %eax, (%rcx,%rdx,4)).  As LLVM's CodeGenPrepare sinks
 * addressing into the block of its memory use, here within the block.
 *
 *     v7 = load $0;  v8 = ...;  v10 = mul v9, 4        v7 = load $0;  v5 = load $2
 *     v11 = add v7, v10;  v12 = i2p v11          =>    v6 = trunc v5;  v10 = mul v9, 4
 *     v5 = load $2;  v6 = trunc v5                     v11 = add v7, v10;  v12 = i2p v11
 *     store v12, v6                                    store v12, v6
 *
 * An address that several accesses of the block use (y[i] += x: its load and its store) is
 * computed again in front of each, so each is one operand and no register holds the address
 * between them (clang's -O0 instruction selection does the same per access).
 *
 * Only a part that the operand has room for is computed again: base, index times 1, 2, 4 or 8,
 * and a constant.  Another (the base of a[i][j], which is itself a sum; an index times 16) moves
 * when it has one use, and else stays where it is, in one register for all of them.
 *
 * Arm64's operand is a base and an index, or a base and a constant (TargetTraits'
 * offset_or_index): there only an index that is scaled by 1 or by the size of every access through
 * the address is computed again, and a base + index under a constant stays in its register, as does a base
 * that is itself a sum when several accesses go through the address.  Its
 * instruction costs the same with an index as without, so this runs at every level.
 *
 * What moves: an i2p, an i64 add, or an i64 mul or shl by a constant, in the access's block,
 * whose every use is the address of a load or store of that block or an operand of another such
 * instruction that moves; chains of at most SINK_DEPTH.  They are pure, so moving them later in
 * their block or computing them twice changes nothing but registers.  Not at -O2, whose
 * address-clone shares an indexed part between the accesses of one block on purpose.
 *
 * Scratch: f->scratch per value: its uses in the low bits, how many of them move or are
 * addresses in SINK_GOOD, the depth, SINK_MOVES, and SINK_REBUILD on a block's terminator.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/alias.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

#include <algorithm>
#include <array>
#include <bit>

namespace vir
{

namespace
{

constexpr uint32_t SINK_COUNT = (1u << 12) - 1, SINK_GOOD_SHIFT = 12,
                   SINK_DEPTH_SHIFT = 24, SINK_DEPTH = 6, SINK_SIZE_SHIFT = 27,
                   SINK_MIXED = 7, SINK_MOVES = 1u << 31,
                   SINK_REBUILD =
                       1u << 30; /* on a terminator: its block changes */

uint32_t sink_uses(const uint32_t *s, uint32_t v)
{
    return s[v] & SINK_COUNT;
}

uint32_t sink_good(const uint32_t *s, uint32_t v)
{
    return (s[v] >> SINK_GOOD_SHIFT) & SINK_COUNT;
}

uint32_t sink_depth(const uint32_t *s, uint32_t v)
{
    return (s[v] >> SINK_DEPTH_SHIFT) & 7;
}

/* v is an instruction of block b of a kind that may move */
bool sink_kind(const vir::Function *f, uint32_t b, uint32_t v)
{
    if (v < f->constant_count || v >= f->insn_count)
        return false;
    const vir::Block *k = &f->blocks[b];
    if (v < k->first || v >= k->first + k->insn_count)
        return false;
    const vir::Insn &in = f->insns[v];
    switch (in.op) {
    case vir::Op::I2p:
        return true;
    case vir::Op::Ptradd:
        return in.type == vir::Type::Ptr;
    case vir::Op::Add:
        return in.type == vir::Type::I64;
    case vir::Op::Mul:
    case vir::Op::Shl:
        return in.type == vir::Type::I64 && in.b < f->constant_count;
    default:
        return false;
    }
}

bool sink_access(const vir::Insn &in)
{
    return in.op == vir::Op::Load || in.op == vir::Op::Store;
}

/* the operand fields of a movable kind that may name another movable value */
uint32_t *sink_operand(vir::Insn *in, uint32_t n)
{
    if (n == 0)
        return &in->a;
    if (n == 1 && (in->op == vir::Op::Add || in->op == vir::Op::Ptradd))
        return &in->b;
    return nullptr;
}

/* v times 2, 4 or 8, an operand's scaled index */
bool sink_scales(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Mul && in.op != vir::Op::Shl)
        return false;
    const vir::Insn &by = f->insns[in.b];
    if (by.op != vir::Op::Iconst || by.c)
        return false;
    /* (arm64's 16 bytes at an index times 16) */
    const uint32_t most = vir::target_traits(f).offset_or_index ? 4 : 3;
    if (in.op == vir::Op::Shl)
        return by.b <= most;
    return std::has_single_bit(by.b) && by.b <= 1u << most;
}

uint32_t sink_scale_log2(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    if (in.op == vir::Op::Shl)
        return f->insns[in.b].b;
    return static_cast<uint32_t>(std::countr_zero(f->insns[in.b].b));
}

/* the accesses through address i are of this size too: 1 + its power of two, SINK_MIXED for two sizes */
void sink_size_add(uint32_t *s, uint32_t i, uint32_t log2)
{
    const uint32_t old = s[i] >> SINK_SIZE_SHIFT & SINK_MIXED;
    uint32_t size = std::min(log2 + 1, SINK_MIXED);

    if (old && old != size)
        size = SINK_MIXED;
    s[i] = (s[i] & ~(SINK_MIXED << SINK_SIZE_SHIFT)) | size << SINK_SIZE_SHIFT;
}

/* operand n of movable instruction in is part of the memory operand made of in: it is what a
   conversion converts, what a constant is added to, or a scaled index */
bool sink_folds(const vir::Function *f, uint32_t i, uint32_t n)
{
    const vir::Insn &in = f->insns[i];
    uint32_t v = in.a;

    if (n == 1)
        v = in.b;
    if (in.op == vir::Op::I2p)
        return true;
    if (in.op != vir::Op::Add && in.op != vir::Op::Ptradd)
        return false;
    if (vir::target_traits(f).offset_or_index) {
        /* (an index, by 1 or by the size of the access, alone beside the base) */
        const uint32_t size = f->scratch[i] >> SINK_SIZE_SHIFT & SINK_MIXED;
        return n == 1 && in.op == vir::Op::Ptradd && size &&
               size != SINK_MIXED && sink_scales(f, v) &&
               sink_scale_log2(f, v) + 1 == size;
    }
    return in.b < f->constant_count || sink_scales(f, v);
}

/* v, which is no part of the operand made of in, moves with it: in is its one reader.  Arm64's operand has so few
   parts that what is left is an instruction of its own, which is not made for each of several accesses */
bool sink_moves_alone(const vir::Function *f, uint32_t i, uint32_t v)
{
    const uint32_t *s = f->scratch;

    if (sink_uses(s, v) != 1)
        return false;
    return !vir::target_traits(f).offset_or_index ||
           (f->insns[i].op == vir::Op::Ptradd && sink_uses(s, i) == 1);
}

/* the placed values of an instruction's moved operands (0: not moved) */
using SinkOperands = std::array<uint32_t, 2>;

/* The order a block takes: each instruction that does not move, each access preceded by its
   address chain (operands first).  emit(old, operands) is called per instruction placed, with
   the placed values of its moved operands (0: not moved); it returns the placed value. */
struct SinkPlan {
    vir::Function *f;
    uint32_t *s;
    uint32_t b;
    uint32_t first, n; /* the block's instructions before the edit */
};

template <typename Emit>
uint32_t sink_chain(SinkPlan *plan, uint32_t v, Emit &emit)
{
    vir::Insn in = plan->f->insns[v];
    SinkOperands operands{};

    for (uint32_t n = 0; n < 2; n++) {
        uint32_t *p = sink_operand(&in, n);
        if (p && (plan->s[*p] & SINK_MOVES))
            operands[n] = sink_chain(plan, *p, emit);
    }
    return emit(v, operands);
}

template <typename Emit> void sink_block(SinkPlan *plan, Emit &emit)
{
    uint32_t first = plan->first, n = plan->n;

    for (uint32_t i = first; i < first + n; i++) {
        if (plan->s[i] & SINK_MOVES)
            continue;
        SinkOperands operands{};
        if (sink_access(plan->f->insns[i]) &&
            (plan->s[plan->f->insns[i].a] & SINK_MOVES))
            operands[0] = sink_chain(plan, plan->f->insns[i].a, emit);
        emit(i, operands);
    }
}

} // namespace

bool address_sink_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *s = f->scratch;
    bool any = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        s[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            const uint32_t *p = nullptr;

            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
            while ((p = vir::operand_iterator_next(&it)))
                if (*p < f->insn_count && sink_uses(s, *p) < SINK_COUNT)
                    s[*p]++;
            /* (depth: 1 + the deepest movable operand in the block) */
            if (sink_kind(f, b, i)) {
                uint32_t d = 1;
                vir::Insn in = f->insns[i];
                for (uint32_t n = 0; n < 2; n++) {
                    uint32_t *q = sink_operand(&in, n);
                    if (q && sink_kind(f, b, *q) && sink_depth(s, *q) + 1 > d)
                        d = sink_depth(s, *q) + 1;
                }
                d = std::min<uint32_t>(d, 7);
                s[i] |= d << SINK_DEPTH_SHIFT;
            }
        }
    }
    /* backwards, so every use of a value is seen before the value: it moves when each use is
       an access's address or an operand of what moves */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first + k->insn_count; i-- > k->first;) {
            const vir::Insn in = f->insns[i];

            if (sink_kind(f, b, i) && sink_uses(s, i) &&
                sink_uses(s, i) < SINK_COUNT &&
                sink_good(s, i) == sink_uses(s, i) &&
                sink_depth(s, i) <= SINK_DEPTH)
                s[i] |= SINK_MOVES;
            if (sink_access(in) && sink_kind(f, b, in.a) &&
                !(in.op == vir::Op::Store && in.b == in.a)) {
                s[in.a] += 1u << SINK_GOOD_SHIFT;
                sink_size_add(s, in.a,
                              static_cast<uint32_t>(std::countr_zero(
                                  alias::access_bytes(f, &in))));
            } else if (s[i] & SINK_MOVES) {
                vir::Insn c = in;
                for (uint32_t n = 0; n < 2; n++) {
                    uint32_t *q = sink_operand(&c, n);
                    if (q && sink_kind(f, b, *q) && !(n == 1 && *q == c.a) &&
                        (sink_moves_alone(f, i, *q) || sink_folds(f, i, n)))
                        s[*q] += 1u << SINK_GOOD_SHIFT;
                }
            }
        }
    }
    /* (per value: placed once already; the editor's map later) */
    uint32_t *placed = vir::context_get()->auxiliary;

    /* which blocks change: the planned order differs from the block's */
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t t = vir::block_terminator(f, b), at = k->first;
        bool differs = false;
        SinkPlan plan{.f = f,
                      .s = s,
                      .b = b,
                      .first = f->blocks[b].first,
                      .n = f->blocks[b].insn_count};

        if (!t)
            continue;
        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            placed[i] = 0;
        auto compare = [&](uint32_t v, const SinkOperands &) {
            if (placed[v] || v != at)
                differs = true;
            placed[v] = 1;
            at++;
            return v;
        };
        sink_block(&plan, compare);
        if (differs) {
            s[t] |= SINK_REBUILD;
            any = true;
        }
    }
    if (!any)
        return false;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t t = vir::block_terminator(f, b);
        SinkPlan sink_plan{.f = f,
                           .s = s,
                           .b = b,
                           .first = f->blocks[b].first,
                           .n = f->blocks[b].insn_count};

        if (!t || !(s[t] & SINK_REBUILD))
            continue;
        ed.block_restart(b);
        /* (a value placed once already has its copy in the map: the next is a new instruction) */
        auto place = [&](uint32_t v, const SinkOperands &operands) {
            uint32_t q = 0;

            if (ed.map[v] == v) {
                q = ed.copy(v);
            } else {
                q = ed.insert(f->insns[v], v);
            }
            if (!q)
                return v;
            vir::Insn *in = &f->insns[q];
            if (sink_access(*in)) {
                if (operands[0])
                    in->a = operands[0];
                return q;
            }
            for (uint32_t n = 0; n < 2; n++) {
                uint32_t *p = sink_operand(in, n);
                if (p && operands[n])
                    *p = operands[n];
            }
            return q;
        };
        sink_block(&sink_plan, place);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
