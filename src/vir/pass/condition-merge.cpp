/*
 * condition-merge (doc/PLAN-vir-passes.md P3, the port of codegen/vir/condition-merge.cpp): two
 * branches to a common destination become one, as LLVM's SimplifyCFG (FoldBranchToCommonDest).
 *
 * b ends in brif c1, S, O (or O, S) where S is b's alone, holds one integer compare c2 and ends
 * in brif c2 with O as one target.  Then b computes c2 too and branches once on c1 and c2 (S on
 * c1's true side) or c1 or c2 (false side), c2 inverted when O is S's true target; S goes.  O's
 * parameters must take the same values from b and from S.  The lowering turns the joined
 * condition into cmp + ccmp, so a compare that is a cbz or tbz on its own (against 0 or -1) is
 * left as its own branch.  Repeated: a && b && c is one chain.  -fvir-ccmp=select (the default)
 * joins only where if-conversion can follow (a value, not control flow), `all` every pair,
 * `none` none.
 *
 * Two compares of a float with a constant and its negative are one compare of its magnitude, where
 * the two branches are: `x > c || x < -c` is fabs(x) > c, `x <= c && x >= -c` fabs(x) <= c (LLVM's
 * InstCombine).  A NaN fails all four.
 *
 * So are two compares of an integer with constants, where the numbers for which both hold (or one does)
 * are one interval: `c >= '0' && c <= '9'` is c - '0' < 10 as unsigned, `n == 0 || n > 512` n - 1 >= 512
 * (InstCombine's foldAndOrOfICmps).
 *
 * Behind thread-branches, which takes out the branches that a constant or an earlier branch decides.
 *
 * On VIR an edge with arguments goes through a block of its own (rule C4): "O" and "X" are the
 * blocks behind such edge blocks, and the edge blocks themselves are kept as the edges b now
 * takes.  After the edits, trivial parameters go (vir::parameters_trivial_remove: the pre-IR
 * row's ThenTrivial flag).
 *
 * Rounds on the editing layer (vir/edit.h): each joins what it can without two joins touching
 * one block, then canon, until none is left.
 */
#include <algorithm>
#include <array>
#include <utility>
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "block-snapshot.h"

namespace vir::condition_merge
{

namespace
{

constexpr uint32_t NONE = vir::BLOCK_NONE;

using vir::snapshot::behind;
using vir::snapshot::block_body;
using vir::snapshot::blocks;
using vir::snapshot::blocks_save;
using vir::snapshot::br_argument;
using vir::snapshot::predecessor;
using vir::snapshot::terminator;

struct Pass {
    vir::Function *f;
    vir::PassContext *ctx;
    uint32_t *block_of; /* per value: its block, NONE a constant */
    uint32_t *uses;     /* per value: its uses */

    void count()
    {
        const vir::snapshot::ValueUses counted =
            vir::snapshot::value_uses_count(f);

        block_of = counted.block_of;
        uses = counted.uses;
    }

    /* a compare the lowering makes a cbz or tbz on its own (against 0 or -1) */
    bool is_zero_test(uint32_t c) const
    {
        const vir::Insn *in = &f->insns[c];
        int cc = in->flags & 15;
        int64_t k = 0;

        if (!vir::alias::signed_constant(f, in->b, &k))
            return false;
        if (!k)
            return cc == 0 || cc == 1 || cc == 2 || cc == 5 || cc == 7 ||
                   cc == 8;
        return k == -1 && (cc == 3 || cc == 4);
    }

    /* v is a condition the lowering reads from the flags: a compare, or and/or of such a
       condition and a compare; all in block b, each read once */
    bool is_chainable(uint32_t v, uint32_t b) const
    {
        for (;;) {
            const vir::Insn *in = &f->insns[v];

            if (block_of[v] != b || uses[v] != 1)
                return false;
            if (in->op == vir::Op::Icmp)
                return !is_zero_test(v);
            if ((in->op != vir::Op::And && in->op != vir::Op::Or) ||
                in->type != vir::Type::I32)
                return false;
            uint32_t r = in->b;
            if (f->insns[r].op != vir::Op::Icmp || block_of[r] != b ||
                uses[r] != 1 || is_zero_test(r))
                return false;
            v = in->a;
        }
    }

    /* arm a of s (if-conversion's test): one predecessor, no parameters, a br, at most 2
       cheap instructions */
    bool arm_is_hoistable(uint32_t a, uint32_t s) const
    {
        const vir::Block *k = &blocks[a];
        uint32_t t = terminator(f, a), begin = 0, end = 0, n = 0;

        if (a == s || !t || f->insns[t].op != vir::Op::Br ||
            k->predecessor_count != 1 || predecessor(f, a, 0) != s ||
            k->parameter_count)
            return false;
        block_body(f, a, &begin, &end);
        for (uint32_t q = begin; q < end; q++) {
            switch (f->insns[q].op) {
            case vir::Op::Add:
            case vir::Op::Sub:
            case vir::Op::And:
            case vir::Op::Or:
            case vir::Op::Xor:
            case vir::Op::Shl:
            case vir::Op::Lshr:
            case vir::Op::Ashr:
            case vir::Op::Ext:
            case vir::Op::Trunc:
            case vir::Op::I2p:
            case vir::Op::P2i:
            case vir::Op::Ptradd:
                break;
            default:
                return false;
            }
            if (++n > 2)
                return false;
        }
        return true;
    }

    /* a brif that could join: into a block alone behind it that ends in a brif too */
    bool has_candidate() const
    {
        for (uint32_t b = 0; b < f->block_count; b++) {
            uint32_t t = terminator(f, b);

            if (!t || f->insns[t].op != vir::Op::Brif)
                continue;
            for (int side = 0; side < 2; side++) {
                uint32_t s = f->insns[t].b, o = behind(f, f->insns[t].c);
                if (side)
                    s = f->insns[t].c, o = behind(f, f->insns[t].b);
                uint32_t ts = terminator(f, s);

                if (blocks[s].predecessor_count == 1 && ts &&
                    f->insns[ts].op == vir::Op::Brif &&
                    (behind(f, f->insns[ts].b) == o ||
                     behind(f, f->insns[ts].c) == o))
                    return true;
            }
        }
        return false;
    }

    bool join_round();
};

/* one round of joins; whether any */
/* fcmp's conditions that a magnitude has: ordered, and one the other's mirror image */
constexpr uint32_t LESS = 2, LESS_EQUAL = 3, GREATER = 4, GREATER_EQUAL = 5;

/* a compare of value with a constant, the constant second */
struct ConstantCompare {
    uint32_t value = 0, constant = 0, condition = 0;
};

/* v as such a compare; value 0: it is none */
ConstantCompare constant_compare(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    ConstantCompare compare = {
        .value = in.a, .constant = in.b, .condition = in.flags & 15U};

    if (in.op != vir::Op::Fcmp || compare.condition < LESS ||
        compare.condition > GREATER_EQUAL)
        return {};
    if (f->insns[in.a].op == vir::Op::Fconst) {
        compare.value = in.b;
        compare.constant = in.a;
        /* (less and greater trade places) */
        compare.condition ^= LESS ^ GREATER;
    }
    if (f->insns[compare.constant].op != vir::Op::Fconst ||
        f->insns[compare.value].op == vir::Op::Fconst)
        return {};
    return compare;
}

/* c1 or c2 (either) or c1 and c2 as one compare of value's magnitude with the constant; value 0:
   they are no such pair */
ConstantCompare magnitude_compare(const vir::Function *f, uint32_t c1,
                                  uint32_t c2, bool either)
{
    if (f->flags & vir::VirFunctionFlagFenv)
        return {};
    ConstantCompare above = constant_compare(f, c1),
                    below = constant_compare(f, c2);
    if (!above.value || above.value != below.value)
        return {};
    /* above: the one with the plain constant */
    const bool outside = above.condition >= GREATER;
    if (outside != either) {
        const ConstantCompare first = above;
        above = below;
        below = first;
    }
    if (either) {
        if (above.condition < GREATER)
            return {};
    } else if (above.condition > LESS_EQUAL) {
        return {};
    }
    if (below.condition != (above.condition ^ LESS ^ GREATER))
        return {};
    const vir::Insn &plus = f->insns[above.constant],
                    &minus = f->insns[below.constant];
    constexpr uint32_t SIGN = 0x80000000U;
    if (plus.type == vir::Type::F64) {
        if (plus.b != minus.b || plus.c != (minus.c ^ SIGN))
            return {};
    } else if (plus.type != vir::Type::F32 || plus.b != (minus.b ^ SIGN)) {
        return {};
    }
    return above;
}

constexpr std::array<uint8_t, 10> inverse = {1, 0, 5, 4, 3, 2, 9, 8, 7, 6};

/* the numbers low, low + 1, ... of a type, `size` of them, past the largest on from 0; size 0: not one
   interval, or it holds none or all */
struct Interval {
    uint64_t low = 0, size = 0;
};

/* the numbers for which `icmp condition x, k` holds; mask: the type's largest */
Interval interval_of(vir::IntCondition condition, uint64_t k, uint64_t mask)
{
    using enum vir::IntCondition;
    /* the smallest number of the order */
    uint64_t least = 0;
    if (condition >= Slt && condition <= Sge)
        least = mask / 2 + 1;
    Interval interval = {};

    switch (condition) {
    case Eq:
        interval = {.low = k, .size = 1};
        break;
    case Ne:
        interval = {.low = k + 1, .size = mask};
        break;
    case Slt:
    case Ult:
        interval = {.low = least, .size = k - least};
        break;
    case Sle:
    case Ule:
        interval = {.low = least, .size = k + 1 - least};
        break;
    case Sgt:
    case Ugt:
        interval = {.low = k + 1, .size = least - (k + 1)};
        break;
    case Sge:
    case Uge:
        interval = {.low = k, .size = least - k};
        break;
    }
    interval.low &= mask;
    interval.size &= mask;
    return interval;
}

Interval intersection(Interval a, Interval b, uint64_t mask)
{
    /* (as if a began at 0) */
    const uint64_t from = (b.low - a.low) & mask;
    const bool wraps = b.size - 1 > mask - from;

    if (!a.size || !b.size)
        return {};
    if (from < a.size) {
        /* (one that wraps comes to a's beginning again: two intervals) */
        if (wraps)
            return {};
        return {.low = b.low, .size = std::min(a.size - from, b.size)};
    }
    if (!wraps)
        return {};
    return {.low = a.low, .size = std::min(a.size, b.size - 1 - (mask - from))};
}

/* `value - low` compared with a constant; value 0: none */
struct IntervalCompare {
    uint32_t value = 0;
    uint64_t low = 0, constant = 0;
    vir::IntCondition condition = vir::IntCondition::Eq;
};

/* c1 and c2 (c1 or c2: either), c2 inverted first when `flip`, as one compare */
IntervalCompare interval_compare(const vir::Function *f, uint32_t c1,
                                 uint32_t c2, bool either, bool flip)
{
    using enum vir::IntCondition;
    const vir::Insn &first = f->insns[c1], &second = f->insns[c2];
    int64_t k1 = 0, k2 = 0;

    if (first.op != vir::Op::Icmp || second.op != vir::Op::Icmp ||
        first.a != second.a || !vir::alias::signed_constant(f, first.b, &k1) ||
        !vir::alias::signed_constant(f, second.b, &k2))
        return {};
    const vir::Type type = f->insns[first.a].type;
    if (type != vir::Type::I32 && type != vir::Type::I64)
        return {};
    const uint64_t mask = ~uint64_t{0} >> (64 - 8 * vir::type_size(type));
    vir::IntCondition one = vir::int_condition(&first),
                      other = vir::int_condition(&second);
    if (flip)
        other = vir::int_condition_inverted(other);
    if (either) {
        /* (not a and not b: the numbers for which neither holds) */
        one = vir::int_condition_inverted(one);
        other = vir::int_condition_inverted(other);
    }
    const Interval interval = intersection(
        interval_of(one, static_cast<uint64_t>(k1) & mask, mask),
        interval_of(other, static_cast<uint64_t>(k2) & mask, mask), mask);
    if (!interval.size)
        return {};
    const uint64_t sign = mask / 2 + 1,
                   end = (interval.low + interval.size) & mask;
    IntervalCompare compare = {.value = first.a};
    if (interval.size == 1) {
        compare.constant = interval.low;
    } else if (interval.size == mask) {
        compare.constant = end;
        compare.condition = Ne;
    } else if (!interval.low || interval.low == sign) {
        compare.constant = end;
        compare.condition = interval.low ? Slt : Ult;
    } else if (!end || end == sign) {
        compare.constant = interval.low;
        compare.condition = end ? Sge : Uge;
    } else if (interval.size > mask / 2) {
        /* (the others are fewer: two numbers, not all but two) */
        compare.low = end;
        compare.constant = (0 - interval.size) & mask;
        compare.condition = Uge;
    } else {
        compare.low = interval.low;
        compare.constant = interval.size;
        compare.condition = Ult;
    }
    if (either)
        compare.condition = vir::int_condition_inverted(compare.condition);
    return compare;
}

uint32_t integer_make(vir::Editor &ed, vir::Type type, uint64_t k, uint32_t at)
{
    return ed.insert(vir::Insn{.op = vir::Op::Iconst,
                               .type = type,
                               .b = static_cast<uint32_t>(k),
                               .c = static_cast<uint32_t>(k >> 32)},
                     at);
}

/* the likelihood of the branch that takes the place of two to `o`, of which the first goes to it on its
   side c (b: first_on_b) and the second likewise: as likely as either says, unlikely if both say so.
   As seen from o: Likely, Unlikely or 0 */
uint32_t likelihood_joined(const vir::Insn &first, bool first_on_b,
                           const vir::Insn &second, bool second_on_b)
{
    constexpr uint32_t HINTS =
        vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely;
    uint32_t one = first.flags & HINTS, other = second.flags & HINTS;

    if (one && !first_on_b)
        one ^= HINTS;
    if (other && !second_on_b)
        other ^= HINTS;
    if (one == vir::VirInsnFlagLikely || other == vir::VirInsnFlagLikely)
        return vir::VirInsnFlagLikely;
    return one & other;
}

bool Pass::join_round()
{
    uint32_t n = f->block_count, *touched = vir::context_get()->bs[0];
    vir::Editor ed(f);
    bool any = false;

    for (uint32_t b = 0; b < n; b++)
        touched[b] = 0;
    for (uint32_t b = 0; b < n; b++) {
        uint32_t t = terminator(f, b);

        if (touched[b] || !t || f->insns[t].op != vir::Op::Brif ||
            f->insns[t].b == f->insns[t].c)
            continue;
        uint32_t c1 = f->insns[t].a;
        for (int side = 0; side < 2; side++) {
            uint32_t s = f->insns[t].b,
                     oe_value = f->insns[t].c; /* (Oe: b's edge toward O) */
            bool onfalse = side != 0, flip = false;

            if (side)
                s = f->insns[t].c, oe_value = f->insns[t].b;
            uint32_t o = behind(f, oe_value), ts = terminator(f, s);
            if (s == b || o == b || touched[s] ||
                (blocks[s].flags & vir::VirBlockFlagAddr) ||
                blocks[s].predecessor_count != 1 || predecessor(f, s, 0) != b ||
                !ts || f->insns[ts].op != vir::Op::Brif ||
                f->insns[ts].b == f->insns[ts].c)
                continue;
            uint32_t xe = 0, se_xe = 0; /* S's edges toward X and toward O */
            if (behind(f, f->insns[ts].b) == o)
                xe = f->insns[ts].c, se_xe = f->insns[ts].b,
                flip =
                    !onfalse; /* (and: S goes on when c2 fails; or: O when c2 holds) */
            else if (behind(f, f->insns[ts].c) == o)
                xe = f->insns[ts].b, se_xe = f->insns[ts].c, flip = onfalse;
            else
                continue;
            uint32_t x = behind(f, xe);
            if (x == s || x == b || x == o)
                continue; /* (X == O: both of S's edges reach O; the pre-IR's S had one target) */
            const uint32_t c2 = f->insns[ts].a;
            ConstantCompare magnitude = {};
            if (!flip)
                magnitude = magnitude_compare(f, c1, c2, onfalse);
            const IntervalCompare interval =
                interval_compare(f, c1, c2, onfalse, flip);
            const bool is_one = magnitude.value || interval.value;
            if (ctx->ccmp == 2 && !is_one)
                continue;
            if (ctx->ccmp == 0 && !is_one) {
                /* only where if-conversion can follow: X's edge an empty arm into O, or
                   both into one block.  Joining a plain branch pair costs the second compare
                   whenever the first decided alone (sqlite, all: +0.4 % instructions, cycles
                   the same).  The arm is S's edge toward X: if-conversion on VIR takes an
                   edge block for an arm too. */
                bool ex = arm_is_hoistable(xe, s);
                uint32_t jx = NONE, ot = terminator(f, o), ob = 0, oe = 0;
                if (ex)
                    jx = f->insns[terminator(f, xe)].a;
                block_body(f, o, &ob, &oe);
                bool eo = ot && f->insns[ot].op == vir::Op::Br &&
                          blocks[o].predecessor_count == 2 &&
                          !blocks[o].parameter_count && ob == oe;
                if (!ex || (jx != o && !(eo && f->insns[ot].a == jx)))
                    continue;
            }
            uint32_t sb = 0, se = 0;
            block_body(f, s, &sb, &se);
            if (blocks[s].parameter_count || se - sb != 1 || sb != c2 ||
                uses[c2] != 1)
                continue;
            if (!is_one && (f->insns[c2].op != vir::Op::Icmp ||
                            is_zero_test(c2) || !is_chainable(c1, b)))
                continue;
            /* c1 is b's last instruction, or a compare that can move there */
            uint32_t bb = 0, be = 0;
            block_body(f, b, &bb, &be);
            if (!is_one && (be == bb || be - 1 != c1) &&
                f->insns[c1].op != vir::Op::Icmp)
                continue;
            /* O's parameters take the same values from b and from S */
            if (blocks[o].parameter_count) {
                uint32_t tb = terminator(f, oe_value),
                         tsx = terminator(f, se_xe);
                bool same = oe_value != o && se_xe != o;

                for (uint32_t i = 0; same && i < blocks[o].parameter_count; i++)
                    same = br_argument(f, tb, i) == br_argument(f, tsx, i);
                if (!same)
                    continue;
            }
            /* b: c1 last, c2 after it, then the and/or, then one brif */
            uint32_t hint = likelihood_joined(
                f->insns[t], onfalse, f->insns[ts], f->insns[ts].b == se_xe);
            if (hint && !onfalse)
                hint ^= vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely;
            uint32_t first = blocks[b].first;
            ed.block_restart(b);
            uint32_t j = 0;
            if (magnitude.value) {
                for (uint32_t q = first; q < be; q++)
                    ed.copy(q);
                ed.debug_values_none(s, true);
                const vir::Type type = f->insns[magnitude.value].type;
                const uint32_t size = ed.insert(vir::Insn{.op = vir::Op::Fabs,
                                                          .type = type,
                                                          .a = magnitude.value},
                                                t);
                j = ed.insert(vir::Insn{.op = vir::Op::Fcmp,
                                        .type = vir::Type::I32,
                                        .flags = static_cast<uint16_t>(
                                            magnitude.condition),
                                        .a = size,
                                        .b = magnitude.constant},
                              t);
            } else if (interval.value) {
                for (uint32_t q = first; q < be; q++)
                    ed.copy(q);
                ed.debug_values_none(s, true);
                const vir::Type type = f->insns[interval.value].type;
                uint32_t value = interval.value;
                if (interval.low)
                    value = ed.insert(
                        vir::Insn{.op = vir::Op::Sub,
                                  .type = type,
                                  .a = value,
                                  .b = integer_make(ed, type, interval.low, t)},
                        t);
                j = ed.insert(
                    vir::Insn{.op = vir::Op::Icmp,
                              .type = vir::Type::I32,
                              .flags = static_cast<uint16_t>(
                                  std::to_underlying(interval.condition)),
                              .a = value,
                              .b =
                                  integer_make(ed, type, interval.constant, t)},
                    t);
            } else {
                for (uint32_t q = first; q < be; q++)
                    if (q != c1)
                        ed.copy(q);
                ed.copy(c1);
                uint32_t c2b = ed.copy(c2);
                ed.debug_values_none(
                    s, true); /* (D5b: S's records ran on c1's side only) */
                if (flip && c2b)
                    f->insns[c2b].flags = static_cast<uint16_t>(
                        (f->insns[c2b].flags & ~15u) |
                        inverse[f->insns[c2b].flags & 15]);
                vir::Op join = vir::Op::And;
                if (onfalse)
                    join = vir::Op::Or;
                j = ed.insert(
                    vir::Insn{
                        .op = join, .type = vir::Type::I32, .a = c1, .b = c2},
                    t);
            }
            vir::Insn brif{.op = vir::Op::Brif,
                           .type = vir::Type::Void,
                           .flags = static_cast<uint16_t>(hint),
                           .a = j};
            if (onfalse)
                brif.b = oe_value, brif.c = xe;
            else
                brif.b = xe, brif.c = oe_value;
            ed.insert(brif, t);
            touched[b] = touched[s] = 1;
            any = true;
            break;
        }
    }
    if (!any)
        return false;
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

} // namespace vir::condition_merge

namespace vir
{

bool condition_merge_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::condition_merge::blocks_save;
    using vir::condition_merge::Pass;
    bool any = false;

    if (!vir::cfg_build(f))
        return false;
    blocks_save(f);
    Pass pass{.f = f, .ctx = ctx};
    if (!pass.has_candidate())
        return false;
    vir::dominators_build(f);
    blocks_save(f);
    pass.count();
    while (pass.join_round()) {
        any = true;
        if (!vir::cfg_build(f))
            break;
        blocks_save(f);
        pass.count();
    }
    if (any)
        vir::parameters_trivial_remove(f, ctx);
    return any;
}

} // namespace vir
