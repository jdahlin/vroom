/*
 * pair-compares (from -O2; x86-64): two float compares in a chain, whose operands lie side by side
 * in memory, are one compare of two lanes and one branch.
 *
 *     v2 = load.4 p                     v0:f64 = load.8 p
 *     v3 = load.4 q                     v1:f64 = load.8 q
 *     v4 = fmax v2, v3                  v2:f32x4 = v0, zeros
 *     v5 = load.4 p+4                   v3:f32x4 = v1, zeros
 *     v6 = load.4 q+4                   v4:f32x4 = fmax v2, v3
 *     v7 = fmax v5, v6            =>    ...
 *     ...                               v9:i32x4 = vfcmp.olt v4, v8
 *     v14 = fcmp.olt v4, v10            v10:i64 = vextract v9, 0        (both lanes)
 *     brif v14, b1, b3                  v11 = icmp.eq v10, -1
 *   b1:                                 brif v11, b2, b3
 *     v15 = fcmp.olt v7, v13
 *     brif v15, b2, b3
 *
 * Whether two rectangles overlap (SkRect::Intersects), the inner loop of every search in a tree of
 * them: which of the two compares fails is a coin toss, and the processor guesses each by itself.
 * `a || b` is the same with "neither lane".
 *
 * A chain that is a value (`return a && b;`) has `br J(v15)` in b1, and b3 is `br J(0)`: the one
 * compare is passed instead.
 *
 * Everything but the second compare is computed in front of the first already; only what is
 * computed for these compares alone is taken, and only through an fmin, an fmax or arithmetic:
 * two compares of numbers from memory are as short as they are.  The lanes above the two are
 * zeros, which make no slow numbers; an fenv function could see the second compare's flags.
 *
 * As LLVM's SLP vectorizer on a reduction of compares.
 */
#include <array>
#include <utility>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "halves.h"

namespace vir
{

namespace
{

constexpr uint32_t PAIRS_MAX = 64, PAIR_DEPTH_MAX = 4, PAIR_ARGUMENTS_MAX = 16;

struct PairCompare {
    uint32_t block = 0;
    std::array<uint32_t, 2> compare = {};
    uint32_t to = 0, other = 0; /* where both hold, or neither does; else */
    bool any = false;           /* a || b */
    uint32_t jump =
        0; /* the chain is a value: the `br` that passes the second */
};

/* the block an empty one without parameters leads on to, else b itself */
uint32_t led_on(const vir::Function *f, uint32_t b)
{
    const vir::Block &k = f->blocks[b];
    const vir::Insn &out = f->insns[vir::block_terminator(f, b)];

    if (k.insn_count == 1 && out.op == vir::Op::Br &&
        !f->blocks[out.a].parameter_count)
        return out.a;
    return b;
}

/* `jump` passes the compare it is behind once, and the block `away`, a jump to the same place, passes
   the constant `known` there and otherwise the same */
bool value_passed(const vir::Function *f, uint32_t jump, uint32_t compare,
                  uint32_t away, int64_t known)
{
    const vir::Insn &in = f->insns[jump];
    const vir::Insn &out = f->insns[vir::block_terminator(f, away)];

    if (f->blocks[away].insn_count != 1 || out.op != vir::Op::Br ||
        out.a != in.a || f->blocks[in.a].parameter_count > PAIR_ARGUMENTS_MAX)
        return false;
    bool alike = true;
    for (uint32_t i = 0; i < f->blocks[in.a].parameter_count; i++) {
        const uint32_t x = f->extra[in.c + i], y = f->extra[out.c + i];
        int64_t k = 0;

        if (x == compare)
            alike =
                alike && vir::alias::integer_constant(f, y, &k) && k == known;
        else
            alike = alike && x == y;
    }
    return alike;
}

struct PairFinder {
    vir::Function *f = nullptr;
    const uint32_t *uses = nullptr;
    uint32_t first_quiet =
        0; /* nothing from here to the end of the block writes memory */
    uint32_t end = 0;

    bool same_base(uint32_t x, uint32_t y) const
    {
        const vir::Insn &p = f->insns[x], &q = f->insns[y];

        return x == y || (p.op == vir::Op::Ptradd && q.op == p.op &&
                          p.a == q.a && p.b == q.b);
    }
    bool loads_side_by_side(const vir::Insn &x, const vir::Insn &y) const
    {
        uint64_t x_offset = 0, y_offset = 0;
        const uint32_t x_base =
                           vir::alias::without_constants(f, x.a, &x_offset),
                       y_base =
                           vir::alias::without_constants(f, y.a, &y_offset);

        return !((x.flags | y.flags) & vir::VirInsnFlagVol) &&
               y_offset - x_offset == 4 && same_base(x_base, y_base);
    }
    /* x and y are the two lanes of a value that can be computed at the end of the block */
    bool is_pair(uint32_t x, uint32_t y, uint32_t depth) const
    {
        const vir::Insn &p = f->insns[x], &q = f->insns[y];

        if (x == y || p.op != q.op || p.type != vir::Type::F32 ||
            q.type != vir::Type::F32 || x < first_quiet || y < first_quiet ||
            x >= end || y >= end || uses[x] != 1 || uses[y] != 1)
            return false;
        if (p.op == vir::Op::Load)
            return loads_side_by_side(p, q);
        return is_operation(p.op) && depth < PAIR_DEPTH_MAX &&
               is_pair(p.a, q.a, depth + 1) && is_pair(p.b, q.b, depth + 1);
    }
    static bool is_operation(vir::Op op)
    {
        return op == vir::Op::Fmin || op == vir::Op::Fmax ||
               op == vir::Op::Fadd || op == vir::Op::Fsub ||
               op == vir::Op::Fmul;
    }
};

/* the address v again, next to its load, which has room for the sum */
uint32_t address_make(const HalfBuilder &make, uint32_t v)
{
    const vir::Insn in = make.ed->f->insns[v];

    if (in.op != vir::Op::Ptradd)
        return v;
    return make.insn(in.op, in.type, address_make(make, in.a), in.b, in.c,
                     in.flags);
}

/* the values x and y as lanes 0 and 1 */
uint32_t pair_make(const HalfBuilder &make, uint32_t x, uint32_t y)
{
    const vir::Insn from = make.ed->f->insns[x];

    if (from.op == vir::Op::Load) {
        /* (8 bytes, as aligned as the lower 4 are) */
        uint32_t alignment = VIR_INSN_FLAG_ALIGN_LOG2(from.flags);
        if (!alignment)
            alignment = 2;
        const uint32_t both =
            make.insn(vir::Op::Load, vir::Type::F64, address_make(make, from.a),
                      0, 0, static_cast<uint16_t>(3u | alignment << 4));
        const uint32_t twice =
            make.insn(vir::Op::Vsplat, vir::Type::F64x2, both, 0, 0);
        const uint32_t zero =
            make.insn(vir::Op::Fconst, vir::Type::F64, 0, 0, 0);
        return make.as(
            make.insn(vir::Op::Vinsert, vir::Type::F64x2, twice, zero, 1),
            vir::Type::F32x4);
    }
    const vir::Insn second = make.ed->f->insns[y];
    const uint32_t a = pair_make(make, from.a, second.a);
    const uint32_t b = pair_make(make, from.b, second.b);
    return make.insn(from.op, vir::Type::F32x4, a, b, 0, from.flags);
}

/* block b ends in the first of two such compares */
bool pair_find(PairFinder &finder, uint32_t b, PairCompare *pair)
{
    const vir::Function *f = finder.f;
    const vir::Block &k = f->blocks[b];
    const uint32_t t = vir::block_terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Brif)
        return false;
    const vir::Insn &out = f->insns[t];
    const vir::Insn &first = f->insns[out.a];
    if (first.op != vir::Op::Fcmp || finder.uses[out.a] != 1)
        return false;
    /* (`x || y`: the second compare is on the way where the first does not hold) */
    for (const bool any : {false, true}) {
        uint32_t next = out.b, away = out.c;
        if (any) {
            next = out.c;
            away = out.b;
        }
        const vir::Block &n = f->blocks[next];
        if (n.predecessor_count != 1 || n.insn_count != 2 ||
            (n.flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            continue;
        const vir::Insn &second = f->insns[n.first],
                        &branch = f->insns[n.first + 1];
        if (second.op != vir::Op::Fcmp || finder.uses[n.first] != 1 ||
            (second.flags & 15) != (first.flags & 15))
            continue;
        uint32_t to = 0, other = 0, jump = 0;
        if (branch.op == vir::Op::Brif && branch.a == n.first) {
            to = branch.b;
            other = branch.c;
            if (any)
                std::swap(to, other);
            if (led_on(f, away) != led_on(f, other))
                continue;
        } else if (branch.op == vir::Op::Br) {
            jump = n.first + 1;
            if (!value_passed(f, jump, n.first, away, any))
                continue;
        } else {
            continue;
        }
        finder.end = k.first + k.insn_count;
        finder.first_quiet = finder.end;
        while (finder.first_quiet > k.first + k.parameter_count &&
               !vir::alias::may_write(f->insns[finder.first_quiet - 1].op))
            finder.first_quiet--;
        /* (which of them is the lower in memory) */
        const std::array<uint32_t, 2> in_order = {out.a, n.first};
        for (uint32_t low = 0; low < 2; low++) {
            const uint32_t c0 = in_order[low], c1 = in_order[1 - low];
            const vir::Insn &x = f->insns[c0], &y = f->insns[c1];

            if (!PairFinder::is_operation(f->insns[x.a].op) ||
                !PairFinder::is_operation(f->insns[x.b].op) ||
                !finder.is_pair(x.a, y.a, 0) || !finder.is_pair(x.b, y.b, 0))
                continue;
            *pair = PairCompare{.block = b,
                                .compare = {c0, c1},
                                .to = to,
                                .other = other,
                                .any = any,
                                .jump = jump};
            return true;
        }
    }
    return false;
}

void pair_compare_make(vir::Editor &ed, const PairCompare &pair)
{
    vir::Function *f = ed.f;
    const vir::Block k = f->blocks[pair.block];
    const uint32_t t = k.first + k.insn_count - 1;
    const vir::Insn x = f->insns[pair.compare[0]],
                    y = f->insns[pair.compare[1]];

    ed.block_restart(pair.block);
    for (uint32_t v = k.first; v < t; v++)
        ed.copy(v);
    const HalfBuilder make = {.ed = &ed, .at = t};
    const uint32_t a = pair_make(make, x.a, y.a);
    const uint32_t b = pair_make(make, x.b, y.b);
    const uint32_t lanes =
        make.as(make.insn(vir::Op::Vfcmp, vir::Type::I32x4, a, b, 0, x.flags),
                vir::Type::I64x2);
    uint32_t bits = 0xffffffffu;
    if (pair.any)
        bits = 0;
    const uint32_t both =
        make.insn(vir::Op::Vextract, vir::Type::I64, lanes, 0, 0);
    const uint32_t wanted =
        make.insn(vir::Op::Iconst, vir::Type::I64, 0, bits, bits);
    /* (neither lane: the value is that one does) */
    auto condition = vir::IntCondition::Eq;
    if (pair.jump && pair.any)
        condition = vir::IntCondition::Ne;
    const uint32_t holds =
        make.insn(vir::Op::Icmp, vir::Type::I32, both, wanted, 0,
                  static_cast<uint16_t>(condition));
    if (!pair.jump) {
        make.insn(vir::Op::Brif, vir::Type::Void, holds, pair.to, pair.other);
        return;
    }
    const uint32_t compare = pair.jump - 1;
    const vir::Insn jump = f->insns[pair.jump];
    std::array<uint32_t, PAIR_ARGUMENTS_MAX> passed = {};
    const uint32_t count = f->blocks[jump.a].parameter_count;
    for (uint32_t i = 0; i < count; i++) {
        passed[i] = f->extra[jump.c + i];
        if (passed[i] == compare)
            passed[i] = holds;
    }
    make.insn(vir::Op::Br, vir::Type::Void, jump.a, jump.b,
              vir::extra_add(f, passed.data(), count));
}

} // namespace

bool pair_compares_run(vir::Function *f, vir::PassContext *ctx)
{
    std::array<PairCompare, PAIRS_MAX> pairs;
    uint32_t count = 0;

    if ((f->flags & vir::VirFunctionFlagFenv) || !vir::cfg_build(f))
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        f->scratch[v] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            f->scratch[*o]++;
    }
    /* (two pairs share no block: the second compare's holds nothing that is a pair) */
    PairFinder finder = {.f = f, .uses = f->scratch};
    for (uint32_t b = 0; b < f->block_count && count < PAIRS_MAX; b++)
        if (pair_find(finder, b, &pairs[count]))
            count++;
    if (!count)
        return false;
    vir::Editor ed(f);
    for (uint32_t i = 0; i < count; i++)
        pair_compare_make(ed, pairs[i]);
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::join_blocks_run(f, ctx);
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
