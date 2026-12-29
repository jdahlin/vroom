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
 * compare is passed instead.  if-conversion has made most of those one block: there the second compare
 * is in `select v14, v15, 0` or `select v14, 1, v15`, and the one compare takes the select's place.
 *
 * A number from in front of the loop that the test is in is paired there, once: the rectangle that
 * all the others are held against.  Constants are a constant.
 *
 * Everything but the second compare is computed in front of the first already; only what is
 * computed for these compares alone is taken, and only through an fmin, an fmax or arithmetic:
 * two compares of numbers from memory are as short as they are.  The lanes above the two are
 * zeros, which make no slow numbers; an fenv function could see the second compare's flags.
 *
 * As LLVM's SLP vectorizer on a reduction of compares.
 */
#include <algorithm>
#include <array>
#include <utility>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/loops.h"
#include "vir/pass.h"
#include "halves.h"

namespace vir
{

namespace
{

constexpr uint32_t PAIRS_MAX = 64, PAIR_DEPTH_MAX = 4, PAIR_ARGUMENTS_MAX = 16,
                   OUTSIDE_MAX = 64;

/* two values made in front of a loop, joined at the end of the block that makes the later one */
struct Outside {
    uint32_t x = 0, y = 0, block = 0;
    bool loaded = false; /* two loads: one of 8 bytes gives both */
    uint32_t made = 0;
};

struct PairCompare {
    uint32_t block = 0;
    std::array<uint32_t, 2> compare = {};
    uint32_t to = 0, other = 0; /* where both hold, or neither does; else */
    bool any = false;           /* a || b */
    uint32_t jump =
        0; /* the chain is a value: the `br` that passes the second */
    uint32_t joined = 0; /* ... or the instruction that joins the two */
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
    uint32_t block = 0;
    vir::Loops loops = {};
    std::array<Outside, OUTSIDE_MAX> outside = {};
    uint32_t outside_count = 0;

    uint32_t block_of(uint32_t v) const
    {
        uint32_t b = 0;

        while (v >= f->blocks[b].first + f->blocks[b].insn_count)
            b++;
        return b;
    }
    uint32_t depth_of(uint32_t b) const
    {
        if (loops.inner[b] == VIR_BLOCK_NONE)
            return 0;
        return loops.loops[loops.inner[b]].depth;
    }
    /* where nothing to the end of block b writes memory */
    uint32_t quiet_from(uint32_t b) const
    {
        const vir::Block &k = f->blocks[b];
        uint32_t v = k.first + k.insn_count;

        while (v > k.first + k.parameter_count &&
               !vir::alias::may_write(f->insns[v - 1].op))
            v--;
        return v;
    }
    /* x and y, of any use, are made where the test's block is not repeated with them */
    bool is_outside(uint32_t x, uint32_t y)
    {
        if (x < f->constant_count || y < f->constant_count)
            return false;
        for (uint32_t i = 0; i < outside_count; i++)
            if (outside[i].x == x && outside[i].y == y)
                return depth_of(outside[i].block) < depth_of(block);
        const uint32_t b = std::max(block_of(x), block_of(y));
        /* (block_make joins them in front of the terminator, which an invoke's result is) */
        if (b >= block || depth_of(b) >= depth_of(block) ||
            outside_count == OUTSIDE_MAX ||
            std::max(x, y) == vir::block_terminator(f, b))
            return false;
        const vir::Insn &p = f->insns[x], &q = f->insns[y];
        const uint32_t quiet = quiet_from(b);
        outside[outside_count++] = Outside{
            .x = x,
            .y = y,
            .block = b,
            .loaded = p.op == vir::Op::Load && q.op == p.op && x >= quiet &&
                      y >= quiet && loads_side_by_side(p, q)};
        return true;
    }
    uint32_t outside_made(uint32_t x, uint32_t y) const
    {
        for (uint32_t i = 0; i < outside_count; i++)
            if (outside[i].x == x && outside[i].y == y)
                return outside[i].made;
        return 0;
    }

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
    bool is_pair(uint32_t x, uint32_t y, uint32_t depth)
    {
        const vir::Insn &p = f->insns[x], &q = f->insns[y];

        if (p.type != vir::Type::F32 || q.type != vir::Type::F32)
            return false;
        if ((is_constant(p) && is_constant(q)) || is_outside(x, y))
            return true;
        if (x == y || p.op != q.op || x < first_quiet || y < first_quiet ||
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

/* the address v again, next to its load, which has room for the sum; a symbol's own is one that
   hoist-loop-constants made in front of the loop */
uint32_t address_make(const HalfBuilder &make, uint32_t v)
{
    const vir::Insn in = make.ed->f->insns[v];

    if (in.op != vir::Op::Ptradd ||
        make.ed->f->insns[in.a].op == vir::Op::Symaddr)
        return v;
    return make.insn(in.op, in.type, address_make(make, in.a), in.b, in.c,
                     in.flags);
}

/* 8 bytes as the lanes 0 and 1, zeros above them */
uint32_t lanes_make(const HalfBuilder &make, uint32_t both)
{
    const uint32_t twice =
        make.insn(vir::Op::Vsplat, vir::Type::F64x2, both, 0, 0);
    const uint32_t zero = make.insn(vir::Op::Fconst, vir::Type::F64, 0, 0, 0);

    return make.as(
        make.insn(vir::Op::Vinsert, vir::Type::F64x2, twice, zero, 1),
        vir::Type::F32x4);
}

/* the 8 bytes at which load v reads the lower 4, as aligned as those are */
uint32_t both_loaded(const HalfBuilder &make, uint32_t v)
{
    const vir::Insn from = make.ed->f->insns[v];
    uint32_t alignment = VIR_INSN_FLAG_ALIGN_LOG2(from.flags);

    if (!alignment)
        alignment = 2;
    return lanes_make(make,
                      make.insn(vir::Op::Load, vir::Type::F64,
                                address_make(make, from.a), 0, 0,
                                static_cast<uint16_t>(3u | alignment << 4)));
}

/* the values x and y as lanes 0 and 1 */
uint32_t pair_make(const HalfBuilder &make, const PairFinder &finder,
                   uint32_t x, uint32_t y)
{
    const vir::Insn from = make.ed->f->insns[x];
    const vir::Insn second = make.ed->f->insns[y];

    if (is_constant(from) && is_constant(second))
        return lanes_make(make, make.pair(x, y, vir::Type::F64));
    if (const uint32_t made = finder.outside_made(x, y))
        return made;
    if (from.op == vir::Op::Load)
        return both_loaded(make, x);
    const uint32_t a = pair_make(make, finder, from.a, second.a);
    const uint32_t b = pair_make(make, finder, from.b, second.b);
    return make.insn(from.op, vir::Type::F32x4, a, b, 0, from.flags);
}

/* the compares `first` and `second` can be one, made at finder.end */
bool pair_match(PairFinder &finder, uint32_t first, uint32_t second,
                PairCompare *pair)
{
    const vir::Function *f = finder.f;
    /* (which of them is the lower in memory) */
    const std::array<uint32_t, 2> in_order = {first, second};

    for (uint32_t low = 0; low < 2; low++) {
        const uint32_t c0 = in_order[low], c1 = in_order[1 - low];
        const vir::Insn &x = f->insns[c0], &y = f->insns[c1];

        const uint32_t known = finder.outside_count;
        if (!PairFinder::is_operation(f->insns[x.a].op) ||
            !PairFinder::is_operation(f->insns[x.b].op) ||
            !finder.is_pair(x.a, y.a, 0) || !finder.is_pair(x.b, y.b, 0)) {
            finder.outside_count = known;
            continue;
        }
        pair->compare = {c0, c1};
        return true;
    }
    return false;
}

/* instruction v of block b joins two such compares, which nothing else reads */
bool joined_find(PairFinder &finder, uint32_t b, uint32_t v, PairCompare *pair)
{
    const vir::Function *f = finder.f;
    const vir::Insn &in = f->insns[v];
    uint32_t second = in.b;
    int64_t known = 0;
    bool any = in.op == vir::Op::Or;

    if (in.type != vir::Type::I32)
        return false;
    if (in.op == vir::Op::Select) {
        uint32_t constant = in.c;
        if (vir::alias::integer_constant(f, in.b, &known)) {
            any = true;
            constant = in.b;
            second = in.c;
        }
        if (!vir::alias::integer_constant(f, constant, &known) ||
            known != int64_t{any})
            return false;
    } else if (in.op != vir::Op::And && in.op != vir::Op::Or) {
        return false;
    }
    const vir::Insn &x = f->insns[in.a], &y = f->insns[second];
    if (x.op != vir::Op::Fcmp || y.op != vir::Op::Fcmp || in.a == second ||
        finder.uses[in.a] != 1 || finder.uses[second] != 1 ||
        (x.flags & 15) != (y.flags & 15))
        return false;
    finder.end = v;
    finder.first_quiet = finder.quiet_from(b);
    finder.block = b;
    *pair = PairCompare{.block = b, .any = any, .joined = v};
    return pair_match(finder, in.a, second, pair);
}

/* block b ends in the first of two such compares */
bool chain_find(PairFinder &finder, uint32_t b, PairCompare *pair)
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
        finder.first_quiet = finder.quiet_from(b);
        finder.block = b;
        *pair = PairCompare{
            .block = b, .to = to, .other = other, .any = any, .jump = jump};
        if (pair_match(finder, out.a, n.first, pair))
            return true;
    }
    return false;
}

/* two such compares, of which the first is in block b */
bool pair_find(PairFinder &finder, uint32_t b, PairCompare *pair)
{
    const vir::Block &k = finder.f->blocks[b];

    if (chain_find(finder, b, pair))
        return true;
    for (uint32_t v = k.first + k.parameter_count; v < k.first + k.insn_count;
         v++)
        if (joined_find(finder, b, v, pair))
            return true;
    return false;
}

/* the compare of both in place of block pair.block's terminator, or of what joins them */
void pair_compare_make(const HalfBuilder &make, const PairFinder &finder,
                       const PairCompare &pair)
{
    vir::Function *f = make.ed->f;
    const vir::Insn x = f->insns[pair.compare[0]],
                    y = f->insns[pair.compare[1]];
    const uint32_t a = pair_make(make, finder, x.a, y.a);
    const uint32_t b = pair_make(make, finder, x.b, y.b);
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
    if ((pair.jump || pair.joined) && pair.any)
        condition = vir::IntCondition::Ne;
    const uint32_t holds =
        make.insn(vir::Op::Icmp, vir::Type::I32, both, wanted, 0,
                  static_cast<uint16_t>(condition));
    if (pair.joined) {
        make.ed->replace(pair.joined, holds);
        return;
    }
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

/* writes block b again when it holds a pair or makes values for one */
void block_make(vir::Editor &ed, PairFinder &finder, uint32_t b,
                const PairCompare *pair)
{
    bool joins = false;

    for (uint32_t i = 0; i < finder.outside_count; i++)
        joins |= finder.outside[i].block == b;
    if (!pair && !joins)
        return;
    const vir::Block k = ed.f->blocks[b];
    const uint32_t t = k.first + k.insn_count - 1;
    ed.block_restart(b);
    for (uint32_t v = k.first; v < t; v++) {
        if (pair && v == pair->joined)
            pair_compare_make({.ed = &ed, .at = v}, finder, *pair);
        else
            ed.copy(v);
    }
    const HalfBuilder make = {.ed = &ed, .at = t};
    for (uint32_t i = 0; i < finder.outside_count; i++) {
        Outside &o = finder.outside[i];
        if (o.block != b)
            continue;
        if (o.loaded)
            o.made = both_loaded(make, o.x);
        else
            o.made = lanes_make(make, make.pair(o.x, o.y, vir::Type::F64));
    }
    if (pair && !pair->joined)
        pair_compare_make(make, finder, *pair);
    else
        ed.copy(t);
}

} // namespace

bool pair_compares_run(vir::Function *f, vir::PassContext *ctx)
{
    std::array<PairCompare, PAIRS_MAX> pairs;
    uint32_t count = 0;

    PairFinder finder = {.f = f, .uses = f->scratch};

    if ((f->flags & vir::VirFunctionFlagFenv) ||
        !vir::loops_build(f, &finder.loops))
        return false;
    for (uint32_t v = 0; v < f->insn_count; v++)
        f->scratch[v] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            f->scratch[*o]++;
    }
    /* (two pairs share no block: the second compare's holds nothing that is a pair) */
    for (uint32_t b = 0; b < f->block_count && count < PAIRS_MAX; b++)
        if (pair_find(finder, b, &pairs[count]))
            count++;
    if (!count)
        return false;
    vir::Editor ed(f);
    uint32_t next = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const PairCompare *pair = nullptr;
        if (next < count && pairs[next].block == b)
            pair = &pairs[next++];
        block_make(ed, finder, b, pair);
    }
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::join_blocks_run(f, ctx);
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
