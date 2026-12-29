/*
 * Jumps past a block that only tests what it is passed (thread-branches' first half): the block M computes its
 * condition from its parameter p in up to CHAIN_MAX steps with constants (condition-chain.h), and a predecessor passes a
 * constant for it: that predecessor goes to M's target itself.  One that passes a compare made for M branches on it itself.
 *
 *     a: ...; br m(0)                     a: ...; br e
 *     b: k = icmp.lt x, y; br m(k)   =>   b: k = icmp.lt x, y; brif k, t, e
 *     m(p): brif p, t, e
 *
 * The predecessor may be in front of a relay: a block that only hands its parameters on to M, or what it computes from
 * them, as the returns of functions inlined into each other are (`a.x == b.x && equal(a.y, b.y)`).
 * What M's parameters are read for must lie behind M's other target, and that target behind M alone
 * (`if (S *s = find()) use(s);`, find inlined and returning a null pointer).  Where it does not, thread-branches makes a copy
 * of M.
 *
 * On VIR an edge with arguments goes through a block of its own (rule C4); M's are kept as the edges a now takes.
 */
#include "jump-past-tests.h"
#include "block-snapshot.h"
#include "condition-chain.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/edit.h"

namespace vir
{

namespace
{

using snapshot::behind;
using snapshot::block_body;
using snapshot::blocks;
using snapshot::blocks_save;
using snapshot::br_argument;
using snapshot::predecessor;
using snapshot::terminator;

/* per parameter of a block that ends in a brif: where it is read, SideTrue, SideFalse, SideOther */
thread_local uint8_t *read_sides;
constexpr uint8_t SideTrue =
    1; /* behind the true target, which has no other predecessor */
constexpr uint8_t SideFalse = 2; /* behind the false target, the same */
constexpr uint8_t SideOther = 4;

struct Jumps {
    vir::Function *f;
    vir::PassContext *ctx;
    uint32_t *block_of; /* per value: its block, vir::BLOCK_NONE a constant */
    uint32_t *uses;     /* per value: its uses */

    /* a brif on a constant, or in a block that only tests a parameter */
    bool has_candidate() const
    {
        for (uint32_t b = 0; b < f->block_count; b++) {
            const uint32_t t = terminator(f, b);

            if (!t || f->insns[t].op != vir::Op::Brif)
                continue;
            const vir::Op c = f->insns[f->insns[t].a].op;
            if (c == vir::Op::Iconst || c == vir::Op::Slotaddr ||
                (blocks[b].parameter_count &&
                 blocks[b].insn_count <=
                     blocks[b].parameter_count + 1U + CHAIN_MAX))
                return true;
        }
        return false;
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
            const uint32_t operand = chain_operand(f, f->insns[v]);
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
            if (!chain_value(f, asked[i].chain, value))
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

    bool make();
};

/* the ways into one parameter: a block has one br, so there are no more than blocks */
thread_local Jumps::Way *ways_found;
constexpr uint32_t RELAYS = 32;

Jumps::Way *Jumps::ways_find(uint32_t m, uint32_t position,
                             uint32_t *count) const
{
    std::array<Asked, RELAYS> asked = {};
    uint32_t nasked = 1;

    if (!ways_found)
        ways_found = static_cast<Way *>(
            port::vreserve(static_cast<size_t>(vir::MAX_INS) * sizeof(Way),
                           "vir: ways into a parameter"));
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
            if (vir::alias::signed_constant(f, v, &constant)) {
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
            const Chain chain = chain_find(f, v, blocks[from]);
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
bool Jumps::make()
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
        } else if (vir::alias::signed_constant(f, cond, &k)) {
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
        const Chain chain = chain_find(f, f->insns[tm].a, *km);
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
                !chain_branches(f, chain, type, ways[j].constant, &taken) ||
                !chain_branches(f, chain, type, ways[j].otherwise, &otherwise))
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

} // namespace

bool jumps_past_tests(vir::Function *f, vir::PassContext *ctx)
{
    blocks_save(f);
    Jumps jumps{.f = f, .ctx = ctx};
    if (!jumps.has_candidate())
        return false;
    const snapshot::ValueUses counted = snapshot::value_uses_count(f);
    jumps.block_of = counted.block_of;
    jumps.uses = counted.uses;
    if (!read_sides)
        read_sides = static_cast<uint8_t *>(
            port::vreserve(vir::MAX_INS, "vir: sides a parameter is read on"));
    jumps.read_sides_find();
    if (!jumps.make())
        return false;
    vir::blocks_reverse_postorder(f);
    vir::parameters_trivial_remove(f, ctx);
    return true;
}

} // namespace vir
