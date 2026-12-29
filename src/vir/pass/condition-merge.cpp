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
 * Before the joins, as the pre-IR did: a brif on a constant (or a slot's address) becomes a br,
 * and a jump is threaded where a block M only computes its condition from its parameter p, in up to
 * CHAIN_MAX steps with constants (p == K, p ^ K, p's low bytes: a bool that a call returned),
 * and a predecessor passes a constant for it: that predecessor goes to M's target directly.
 * The predecessor may be in front of a relay: a block that only hands its parameters on to M, or what it computes from them, as
 * the returns of functions inlined into each other are (`a.x == b.x && equal(a.y, b.y)`).
 * What M's parameters are read for must lie behind M's other target, and that target behind M
 * alone (`if (S *s = find()) use(s);`, find inlined and returning a null pointer).  The joins
 * then see the blocks as that left them.
 *
 * On VIR an edge with arguments goes through a block of its own (rule C4): "O" and "X" are the
 * blocks behind such edge blocks, and the edge blocks themselves are kept as the edges b now
 * takes.  After the edits, trivial parameters go (vir::parameters_trivial_remove: the pre-IR
 * row's ThenTrivial flag).
 *
 * Rounds on the editing layer (vir/edit.h): each joins what it can without two joins touching
 * one block, then canon, until none is left.
 */
#include <array>
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "port/reserve.h"
#include "block-snapshot.h"
#include "integer-fold.h"

namespace vir::condition_merge
{

namespace
{

constexpr uint32_t NONE = vir::BLOCK_NONE;

using vir::snapshot::block_body;
using vir::snapshot::blocks;
using vir::snapshot::blocks_save;
using vir::snapshot::br_argument;
using vir::snapshot::predecessor;
using vir::snapshot::terminator;

/* per value: its uses */
thread_local uint32_t *use_counts;

/* per parameter of a block that ends in a brif: where it is read, SideTrue, SideFalse, SideOther */
thread_local uint8_t *read_sides;
constexpr uint8_t SideTrue =
    1; /* behind the true target, which has no other predecessor */
constexpr uint8_t SideFalse = 2; /* behind the false target, the same */
constexpr uint8_t SideOther = 4;

void use_counts_reserve()
{
    if (!use_counts)
        use_counts = static_cast<uint32_t *>(
            port::vreserve(static_cast<size_t>(vir::MAX_INS) * sizeof(uint32_t),
                           "vir: condition-merge uses"));
    if (!read_sides)
        read_sides = static_cast<uint8_t *>(
            port::vreserve(vir::MAX_INS, "vir: condition-merge sides"));
}

bool integer_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                              static_cast<uint64_t>(in->c) << 32);
    if (in->type == vir::Type::I32)
        *k = static_cast<int32_t>(in->b);
    return true;
}

/* e is an edge block: a br alone, no parameters, one predecessor that does not end in br */
bool edge_block(const vir::Function *f, uint32_t e)
{
    const vir::Block *k = &blocks[e];
    uint32_t t = terminator(f, e);

    if (k->parameter_count || k->insn_count != 1 || k->predecessor_count != 1 ||
        (k->flags & vir::VirBlockFlagAddr) || !t ||
        f->insns[t].op != vir::Op::Br)
        return false; /* (an address-taken block is never bypassed: a labeladdr names it) */
    uint32_t pt = terminator(f, predecessor(f, e, 0));
    return pt && f->insns[pt].op != vir::Op::Br;
}

/* the block an edge to x reaches: behind x when x is an edge block */
uint32_t behind(const vir::Function *f, uint32_t x)
{
    if (edge_block(f, x))
        return f->insns[terminator(f, x)].a;
    return x;
}

/* the operations between a parameter and the branch on it, or the block it is handed to */
constexpr uint32_t CHAIN_MAX = 4;

struct Pass {
    vir::Function *f;
    vir::PassContext *ctx;
    uint32_t *block_of; /* per value: its block, NONE a constant */
    uint32_t *uses;     /* per value: its uses */

    void count()
    {
        for (uint32_t v = 0; v < f->insn_count; v++)
            uses[v] = 0, block_of[v] = NONE;
        for (uint32_t b = 0; b < f->block_count; b++)
            for (uint32_t i = blocks[b].first;
                 i < blocks[b].first + blocks[b].insn_count; i++) {
                const uint32_t *o = nullptr;

                block_of[i] = b;
                vir::OperandIterator it =
                    vir::operand_iterator(f, &f->insns[i], false);
                while ((o = vir::operand_iterator_next(&it)))
                    if (*o < f->insn_count)
                        uses[*o]++;
            }
    }

    /* block b is x or behind it, x entered from one block only */
    bool is_behind(uint32_t b, uint32_t x) const
    {
        return blocks[x].predecessor_count == 1 &&
               blocks[b].preorder >= blocks[x].preorder &&
               blocks[b].preorder <= blocks[x].preorder_last;
    }

    /* read_sides of every parameter of a block that ends in a brif; the reads of that block's own
       do not count: threading looks at them itself */
    void read_sides_find() const
    {
        for (uint32_t v = 0; v < f->insn_count; v++)
            read_sides[v] = 0;
        for (uint32_t b = 0; b < f->block_count; b++)
            for (uint32_t i = blocks[b].first;
                 i < blocks[b].first + blocks[b].insn_count; i++) {
                const uint32_t *o = nullptr;

                vir::OperandIterator it =
                    vir::operand_iterator(f, &f->insns[i], false);
                while ((o = vir::operand_iterator_next(&it))) {
                    if (*o >= f->insn_count ||
                        f->insns[*o].op != vir::Op::Bparam)
                        continue;
                    const uint32_t m = block_of[*o], t = terminator(f, m);

                    if (m == b || !t || f->insns[t].op != vir::Op::Brif)
                        continue;
                    if (is_behind(b, f->insns[t].b))
                        read_sides[*o] |= SideTrue;
                    else if (is_behind(b, f->insns[t].c))
                        read_sides[*o] |= SideFalse;
                    else
                        read_sides[*o] |= SideOther;
                }
            }
    }

    /* the sides of m where one of its parameters is read */
    uint8_t sides_read(uint32_t m) const
    {
        uint8_t sides = 0;

        for (uint32_t i = 0; i < blocks[m].parameter_count; i++)
            sides |= read_sides[blocks[m].first + i];
        return sides;
    }

    /* m is a loop's header that is entered from more than one block outside the loop: a jump
       past it would make another way into the loop */
    bool is_shared_loop_header(uint32_t m) const
    {
        uint32_t outside = 0;

        for (uint32_t j = 0; j < blocks[m].predecessor_count; j++) {
            const uint32_t p = predecessor(f, m, j);

            if (blocks[p].preorder < blocks[m].preorder ||
                blocks[p].preorder > blocks[m].preorder_last)
                outside++;
        }
        return outside > 1 && outside < blocks[m].predecessor_count;
    }

    /* a compare the lowering makes a cbz or tbz on its own (against 0 or -1) */
    bool is_zero_test(uint32_t c) const
    {
        const vir::Insn *in = &f->insns[c];
        int cc = in->flags & 15;
        int64_t k = 0;

        if (!integer_constant(f, in->b, &k))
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

    /* a brif that could fold, thread or join: on a constant, in a block that only tests a
       parameter, or into a block alone behind it that ends in a brif too */
    bool has_candidate() const
    {
        for (uint32_t b = 0; b < f->block_count; b++) {
            uint32_t t = terminator(f, b);

            if (!t || f->insns[t].op != vir::Op::Brif)
                continue;
            vir::Op c = f->insns[f->insns[t].a].op;
            if (c == vir::Op::Iconst || c == vir::Op::Slotaddr ||
                (blocks[b].parameter_count &&
                 blocks[b].insn_count <=
                     blocks[b].parameter_count + 1U + CHAIN_MAX))
                return true;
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
    /* the steps from a parameter of block m to a value: each an operation on the one before and constants */
    struct Chain {
        uint32_t parameter = 0; /* 0: the value is none such */
        uint32_t count = 0;
        std::array<uint32_t, CHAIN_MAX> step = {}; /* the last one first */
    };

    /* the operand of `in` that is no constant, when `in` is an operation chain_value knows; else 0 */
    uint32_t chain_operand(const vir::Insn &in) const
    {
        int64_t k = 0;

        if (vir::type_is_vector(in.type))
            return 0;
        if (in.op == vir::Op::Ext || in.op == vir::Op::Trunc)
            return in.a;
        if (in.op == vir::Op::Icmp) {
            if (integer_constant(f, in.b, &k))
                return in.a;
            return 0;
        }
        const uint32_t operands = vir::integer_operands(in);
        if (operands == 1 || (operands == 2 && integer_constant(f, in.b, &k)))
            return in.a;
        if (operands == 2 && integer_constant(f, in.a, &k))
            return in.b;
        return 0;
    }

    Chain chain_find(uint32_t v, uint32_t m) const
    {
        Chain chain;

        for (;;) {
            if (block_of[v] != m)
                return chain;
            if (f->insns[v].op == vir::Op::Bparam) {
                chain.parameter = v;
                return chain;
            }
            if (chain.count == CHAIN_MAX)
                return chain;
            chain.step[chain.count++] = v;
            v = chain_operand(f->insns[v]);
            if (!v)
                return chain;
        }
    }

    /* what the chain makes of the constant *value; false: it has no value (a trap) */
    bool chain_value(const Chain &chain, int64_t *value) const
    {
        for (uint32_t i = chain.count; i-- > 0;) {
            const vir::Insn &in = f->insns[chain.step[i]];
            int64_t a = *value, b = 0;

            if (in.op == vir::Op::Icmp) {
                integer_constant(f, in.b, &b);
                *value =
                    compare_constants(in.flags & 15, f->insns[in.a].type, a, b);
            } else if (in.op == vir::Op::Trunc) {
                *value = static_cast<int32_t>(a);
            } else if (in.op == vir::Op::Ext) {
                const uint32_t shift =
                    64 - (8U << vir::insn_width_log2(in.flags));
                const uint64_t high = static_cast<uint64_t>(a) << shift;

                *value = static_cast<int64_t>(high >> shift);
                if (in.flags & vir::VirInsnFlagMs)
                    *value = static_cast<int64_t>(high) >> shift;
            } else {
                if (integer_constant(f, in.a, &a))
                    b = *value;
                else if (vir::integer_operands(in) == 2)
                    integer_constant(f, in.b, &b);
                if (!vir::integer_fold(in, a, b, value))
                    return false;
            }
        }
        return true;
    }

    /* m does nothing but compute from its parameters what it hands on to another block, and nothing else
       reads any of it */
    bool is_relay(uint32_t m) const
    {
        const vir::Block &k = blocks[m];
        const uint32_t t = terminator(f, m);

        if (!k.parameter_count ||
            k.insn_count > k.parameter_count + 1U + CHAIN_MAX ||
            (k.flags & (vir::VirBlockFlagAddr | vir::VirBlockFlagLpad)) || !t ||
            f->insns[t].op != vir::Op::Br || f->insns[t].a == m)
            return false;
        uint32_t own = 0, reads = 0;
        for (uint32_t v = k.first; v < t; v++) {
            reads += uses[v];
            if (v < k.first + k.parameter_count)
                continue;
            const uint32_t operand = chain_operand(f->insns[v]);
            if (!operand)
                return false;
            own += block_of[operand] == m;
        }
        for (uint32_t i = 0; i < blocks[f->insns[t].a].parameter_count; i++)
            own += block_of[br_argument(f, t, i)] == m;
        return own == reads;
    }

    /* a parameter, and what becomes of it on the way to m's: `chain` makes the value that is passed for
       the parameter `next` stands for */
    struct Asked {
        uint32_t block, position, next;
        Chain chain;
    };

    /* what m's parameter is when the parameter asked[i] stands for is *value; false: it has no value */
    bool way_value(const Asked *asked, uint32_t i, int64_t *value) const
    {
        for (; i; i = asked[i].next)
            if (!chain_value(asked[i].chain, value))
                return false;
        return true;
    }

    /* v compares two scalars */
    bool is_compare(uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];

        return (in.op == vir::Op::Icmp || in.op == vir::Op::Fcmp) &&
               in.type == vir::Type::I32;
    }

    /* whether a condition of this value, computed by the chain in front of a branch, takes the branch;
       false: the chain has no value for it */
    bool chain_branches(const Chain &chain, vir::Type type, int64_t value,
                        bool *taken) const
    {
        if (!chain_value(chain, &value))
            return false;
        if (type == vir::Type::I32)
            value = static_cast<uint32_t>(value);
        *taken = value != 0;
        return true;
    }

    /* a block that jumps to the one asked about with a constant for its parameter, or a compare */
    struct Way {
        uint32_t block;
        uint32_t
            condition; /* a compare: `constant` where it holds, else `otherwise`.  0: none */
        int64_t constant, otherwise;
    };

    /* the constants that parameter `position` of m gets, each with the block that chooses it: a
       predecessor of m, or of a relay in front of m (an inlined function's result, handed from
       one return to the next), RELAYS of them at most */
    Way *ways_find(uint32_t m, uint32_t position, uint32_t *count) const;

    bool fold_and_thread();
    bool join_round();
};

/* the ways into one parameter: a block has one br, so there are no more than blocks */
thread_local Pass::Way *ways_found;
constexpr uint32_t RELAYS = 32;

Pass::Way *Pass::ways_find(uint32_t m, uint32_t position, uint32_t *count) const
{
    std::array<Asked, RELAYS> asked = {};
    uint32_t nasked = 1;

    if (!ways_found)
        ways_found = static_cast<Way *>(
            port::vreserve(static_cast<size_t>(vir::MAX_INS) * sizeof(Way),
                           "vir: condition-merge ways"));
    asked[0].block = m;
    asked[0].position = position;
    *count = 0;
    for (uint32_t i = 0; i < nasked; i++) {
        const Asked at = asked[i];
        for (uint32_t j = 0; j < blocks[at.block].predecessor_count; j++) {
            const uint32_t from = predecessor(f, at.block, j);
            const uint32_t t = terminator(f, from);
            int64_t constant = 0;

            if (!t || f->insns[t].op != vir::Op::Br)
                continue;
            const uint32_t v = br_argument(f, t, at.position);
            if (integer_constant(f, v, &constant)) {
                if (way_value(asked.data(), i, &constant))
                    ways_found[(*count)++] = {.block = from,
                                              .condition = 0,
                                              .constant = constant,
                                              .otherwise = constant};
                continue;
            }
            /* a compare made for this branch alone: the predecessor branches on it itself */
            if (int64_t holds = 1, fails = 0;
                is_compare(v) && block_of[v] == from && uses[v] == 1 &&
                way_value(asked.data(), i, &holds) &&
                way_value(asked.data(), i, &fails))
                ways_found[(*count)++] = {.block = from,
                                          .condition = v,
                                          .constant = holds,
                                          .otherwise = fails};
            const Chain chain = chain_find(v, from);
            /* (past a relay that heads a loop is into the loop, as past m) */
            bool seen = nasked == RELAYS || !chain.parameter ||
                        !is_relay(from) || is_shared_loop_header(from);
            for (uint32_t k = 0; k < nasked && !seen; k++)
                seen = asked[k].block == from;
            if (!seen)
                asked[nasked++] = {.block = from,
                                   .position =
                                       chain.parameter - blocks[from].first,
                                   .next = i,
                                   .chain = chain};
        }
    }
    return ways_found;
}

/* brifs on constants become brs; jumps through a block that only tests its parameter are
   threaded */
bool Pass::fold_and_thread()
{
    uint32_t n = f->block_count;
    /* per block: its new terminator (an index into f->insns past the end), 0 none */
    uint32_t *redirect = vir::context_get()->bs[0];
    /* per redirected block: 0 a jump, else the condition of its new branch, and where that goes when the
       condition is false */
    uint32_t *made_condition = vir::context_get()->bs[1],
             *made_other = vir::context_get()->bs[2];
    bool any = false;

    vir::Editor ed(f);
    for (uint32_t b = 0; b < n; b++)
        redirect[b] = 0;
    /* per redirected block: its new br's target, and the edge block whose br (arguments
       too) it takes, 0 none */
    uint32_t *made_target = vir::context_get()->bs[3],
             *made_like = vir::context_get()->bs[4];
    for (uint32_t b = 0; b < n; b++) {
        uint32_t t = terminator(f, b);
        int64_t k = 0;

        if (!t || f->insns[t].op != vir::Op::Brif)
            continue;
        uint32_t cond = f->insns[t].a;
        bool known = false, nonzero = false;
        if (f->insns[cond].op == vir::Op::Slotaddr) {
            known = nonzero = true;
        } else if (integer_constant(f, cond, &k)) {
            known = true;
            nonzero = k != 0;
            if (f->insns[cond].type == vir::Type::I32)
                nonzero = static_cast<uint32_t>(k) != 0;
        }
        if (!known)
            continue;
        uint32_t target = f->insns[t].c;
        if (nonzero)
            target = f->insns[t].b;
        /* (the pre-IR's brif went to the block behind an edge block, with its arguments) */
        made_target[b] = target, made_like[b] = 0, made_condition[b] = 0;
        if (behind(f, target) != target)
            made_like[b] = target;
        redirect[b] = 1;
        any = true;
    }
    for (uint32_t m = 0; m < n; m++) {
        const vir::Block *km = &blocks[m];
        uint32_t tm = terminator(f, m);

        if (!km->parameter_count || !km->predecessor_count || !tm ||
            f->insns[tm].op != vir::Op::Brif || redirect[m])
            continue;
        uint32_t t_value = f->insns[tm].b, f_value = f->insns[tm].c;
        if (t_value == m || f_value == m || t_value == f_value)
            continue;
        /* the condition is a parameter, or computed from one */
        const Chain chain = chain_find(f->insns[tm].a, m);
        if (!chain.parameter)
            continue;
        const uint32_t p = chain.parameter;
        const uint32_t position = p - km->first;
        const uint8_t sides = sides_read(m);
        if (sides & SideOther)
            continue;
        uint32_t begin = 0, end = 0;
        bool only = true;
        block_body(f, m, &begin, &end);
        for (uint32_t q = begin; q < end; q++)
            only &= uses[q] == 1;
        only &= end - begin == chain.count;
        if (!only || is_shared_loop_header(m))
            continue;
        uint32_t nways = 0;
        Way *ways = ways_find(m, position, &nways);
        for (uint32_t j = 0; j < nways; j++) {
            const uint32_t p_value = ways[j].block;
            const vir::Type type = f->insns[f->insns[tm].a].type;
            bool taken = false, otherwise = false;

            if (p_value == m || redirect[p_value] ||
                !chain_branches(chain, type, ways[j].constant, &taken) ||
                !chain_branches(chain, type, ways[j].otherwise, &otherwise))
                continue;
            if (taken != otherwise) {
                /* (M's own targets, neither with a parameter: the edge blocks are shared) */
                if (sides)
                    continue;
                made_target[p_value] = f_value, made_other[p_value] = t_value;
                if (taken)
                    std::swap(made_target[p_value], made_other[p_value]);
                made_condition[p_value] = ways[j].condition;
                redirect[p_value] = 1;
                any = true;
                continue;
            }
            uint32_t target = f_value;
            uint8_t side = SideFalse;
            if (taken)
                target = t_value, side = SideTrue;
            if (sides & side)
                continue;
            /* M's edge to target: target itself, an edge block that passes arguments (they read no
               parameter of M: no read is on this side), or the block behind one without */
            uint32_t like = 0;
            if (const uint32_t reached = behind(f, target);
                reached != target && !blocks[reached].parameter_count)
                like = target;
            made_condition[p_value] = 0;
            made_target[p_value] = target, made_like[p_value] = like;
            redirect[p_value] = 1;
            any = true;
        }
    }
    if (!any)
        return false;
    for (uint32_t b = 0; b < n; b++) {
        uint32_t first = blocks[b].first, t = terminator(f, b);

        if (!redirect[b])
            continue;
        ed.block_restart(b);
        for (uint32_t q = first; q < t; q++)
            ed.copy(q);
        /* (D5b: the block the jump went through is bypassed: what it assigned has no value) */
        if (f->insns[t].op == vir::Op::Br)
            ed.debug_values_none(f->insns[t].a, false);
        vir::Insn br{
            .op = vir::Op::Br, .type = vir::Type::Void, .a = made_target[b]};
        if (made_condition[b]) {
            br.op = vir::Op::Brif;
            br.a = made_condition[b];
            br.b = made_target[b];
            br.c = made_other[b];
        } else if (made_like[b]) {
            /* (an operand list of its own: canon renames each list once) */
            uint32_t lt = terminator(f, made_like[b]);
            const vir::Block *x = &blocks[f->insns[lt].a];

            br = f->insns[lt];
            if (x->parameter_count)
                br.c = vir::extra_add(f, &f->extra[f->insns[lt].c],
                                      x->parameter_count);
        }
        ed.insert(br, t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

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

bool Pass::join_round()
{
    static constexpr std::array<uint8_t, 10> inverse = {1, 0, 5, 4, 3,
                                                        2, 9, 8, 7, 6};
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
            if (ctx->ccmp == 2 && !magnitude.value)
                continue;
            if (ctx->ccmp == 0 && !magnitude.value) {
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
            if (!magnitude.value && (f->insns[c2].op != vir::Op::Icmp ||
                                     is_zero_test(c2) || !is_chainable(c1, b)))
                continue;
            /* c1 is b's last instruction, or a compare that can move there */
            uint32_t bb = 0, be = 0;
            block_body(f, b, &bb, &be);
            if (!magnitude.value && (be == bb || be - 1 != c1) &&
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
            vir::Insn brif{
                .op = vir::Op::Brif, .type = vir::Type::Void, .a = j};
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
    using vir::condition_merge::block_body;
    using vir::condition_merge::blocks;
    using vir::condition_merge::blocks_save;
    using vir::condition_merge::br_argument;
    using vir::condition_merge::Pass;
    using vir::condition_merge::predecessor;
    using vir::condition_merge::terminator;
    using vir::condition_merge::use_counts;
    using vir::condition_merge::use_counts_reserve;
    bool any = false;

    if (!vir::cfg_build(f))
        return false;
    blocks_save(f);
    use_counts_reserve();
    Pass pass{.f = f, .ctx = ctx, .block_of = f->scratch, .uses = use_counts};
    if (!pass.has_candidate())
        return false;
    vir::dominators_build(f);
    blocks_save(f);
    pass.count();
    pass.read_sides_find();
    if (pass.fold_and_thread()) {
        /* (the pre-IR ordered its blocks again after threading) */
        vir::blocks_reverse_postorder(f);
        vir::parameters_trivial_remove(f, ctx);
        any = true;
        if (!vir::cfg_build(f))
            return true;
        blocks_save(f);
        pass.count();
    }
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
