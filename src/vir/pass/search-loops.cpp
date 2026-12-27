/*
 * search-loops: a loop that looks for the first element equal to a key reads two vectors a
 * round.
 *
 *     h(i:i64):                      for (i = k; i < n; i++)
 *       c = icmp.sge i, n                if (a[i] == key)
 *       brif c, out, body                    break;
 *     body:
 *       o = mul i, 4
 *       p = ptradd a, o
 *       x = load.4 p
 *       m = icmp.ne x, key
 *       brif m, latch, found
 *     latch:
 *       i1 = add i, 1
 *       br h(i1)
 *
 * The loop stops at the first match, so it reads no element after it, and one may not be there
 * to read (the bound can be larger than the array when the caller knows the key is in it).  A
 * vector load that is aligned to its own size lies in one page: when the loop is about to read
 * its first element, reading the rest of it cannot fault.  So the new code is three loops:
 *
 *     P: the loop itself, one element a round, until the element's address is a multiple of 32
 *     V: while at least 32 bytes of elements are left: two aligned 16-byte loads, compared with
 *        the key in every lane; the lanes' sum is 0 when none is equal
 *     h: the loop as it was, from the index P or V stopped at
 *
 * P and V leave through h with the index of the element they stopped at, and h does that round
 * again: a match V saw is found by h within eight rounds, and what follows the loop reads h's
 * values as before.  Nothing of the old loop changes but the block that entered it, which now
 * enters P.
 *
 * The loop: a header h of one i64 parameter i and `icmp i, n` (signed, n from outside the loop),
 * whose brif goes on to the body while i < n; the body, of h alone, is the address `a + i*W`
 * (a mul or a shl; a from outside), a load of W bytes (W is 4; not volatile) and its `icmp`
 * with a key from outside (eq or ne), whose brif goes on to the latch; the latch, of the body
 * alone, is `add i, 1` and the br back.  The other predecessor of h ends in a br.
 *
 * In V the index q is at most n (it starts below n and a round adds what `n - q` has left), so
 * `n - q` is the count of elements left and its unsigned compare with the round's count is the
 * test.  An address that is no multiple of W never gets aligned: P then runs the whole loop.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t SEARCH_EDITS = 8;
constexpr uint32_t SEARCH_ALIGNMENT = 32; /* bytes a round of V reads */

struct Search {
    uint32_t header, pre, body, latch;
    uint32_t bound, base, key, load; /* values: n, a, the key; the load */
    uint32_t width;                  /* bytes of an element: 4 */
};

bool search_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    return true;
}

bool search_in_block(const vir::Function *f, uint32_t b, uint32_t v)
{
    const vir::Block *k = &f->blocks[b];

    return v >= k->first && v < k->first + k->insn_count;
}

/* v is made outside the loop */
bool search_invariant(const vir::Function *f, const Search *s, uint32_t v)
{
    return !search_in_block(f, s->header, v) &&
           !search_in_block(f, s->body, v) && !search_in_block(f, s->latch, v);
}

/* whether h heads a search loop, into *s */
bool search_loop(const vir::Function *f, uint32_t h, Search *s)
{
    const vir::Block *hb = &f->blocks[h];
    uint32_t ht = vir::block_terminator(f, h);

    if (hb->predecessor_count != 2 || hb->parameter_count != 1 ||
        hb->insn_count != 3 || !ht || f->insns[ht].op != vir::Op::Brif ||
        (hb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    uint32_t i = hb->first;
    const vir::Insn *br = &f->insns[ht], *test = &f->insns[br->a];

    if (f->insns[i].type != vir::Type::I64 || br->a != i + 1 ||
        test->op != vir::Op::Icmp || test->a != i || br->b == br->c)
        return false;
    /* the body is where the brif goes while i < n */
    if (vir::int_condition(test) == vir::IntCondition::Sge) {
        s->body = br->c;
    } else if (vir::int_condition(test) == vir::IntCondition::Slt) {
        s->body = br->b;
    } else {
        return false;
    }
    s->header = h;
    s->bound = test->b;

    /* the body: mul or shl, ptradd, load, icmp, brif */
    const vir::Block *bb = &f->blocks[s->body];
    uint32_t bt = vir::block_terminator(f, s->body);

    if (s->body == h || bb->predecessor_count != 1 || bb->parameter_count ||
        bb->insn_count != 5 || !bt || f->insns[bt].op != vir::Op::Brif ||
        (bb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    const vir::Insn *scale = &f->insns[bb->first],
                    *address = &f->insns[bb->first + 1],
                    *load = &f->insns[bb->first + 2],
                    *match = &f->insns[bb->first + 3], *bbr = &f->insns[bt];
    uint64_t k = 0;

    s->load = bb->first + 2;
    if (load->op != vir::Op::Load || (load->flags & vir::VirInsnFlagVol) ||
        load->a != bb->first + 1)
        return false;
    s->width = 1u << (load->flags & 3u);
    /* (8-byte elements wait for a lowering of vicmp on i64x2) */
    if (s->width != 4 || load->type != vir::Type::I32)
        return false;
    if (scale->a != i || !search_constant(f, scale->b, &k) ||
        !((scale->op == vir::Op::Mul && k == s->width) ||
          (scale->op == vir::Op::Shl && (1ull << (k & 63)) == s->width &&
           k < 4)))
        return false;
    if (address->op != vir::Op::Ptradd || address->b != bb->first)
        return false;
    s->base = address->a;
    if (match->op != vir::Op::Icmp || bbr->a != bb->first + 3 ||
        bbr->b == bbr->c)
        return false;
    if (match->a == s->load) {
        s->key = match->b;
    } else if (match->b == s->load) {
        s->key = match->a;
    } else {
        return false;
    }
    /* the latch is where the brif goes when the element is not the key */
    if (vir::int_condition(match) == vir::IntCondition::Ne) {
        s->latch = bbr->b;
    } else if (vir::int_condition(match) == vir::IntCondition::Eq) {
        s->latch = bbr->c;
    } else {
        return false;
    }

    /* the latch: add i, 1 and the br back */
    const vir::Block *lb = &f->blocks[s->latch];
    uint32_t lt = vir::block_terminator(f, s->latch);

    if (s->latch == h || s->latch == s->body || lb->predecessor_count != 1 ||
        lb->parameter_count || lb->insn_count != 2 || !lt ||
        f->insns[lt].op != vir::Op::Br || f->insns[lt].a != h ||
        (lb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
        return false;
    const vir::Insn *step = &f->insns[lb->first];

    if (f->extra[f->insns[lt].c] != lb->first || step->op != vir::Op::Add ||
        step->a != i || !search_constant(f, step->b, &k) || k != 1)
        return false;
    if (!search_invariant(f, s, s->bound) || !search_invariant(f, s, s->base) ||
        !search_invariant(f, s, s->key))
        return false;

    /* the block that enters the loop */
    uint32_t p0 = f->extra[hb->predecessor_first],
             p1 = f->extra[hb->predecessor_first + 1];

    if (p0 == s->latch) {
        s->pre = p1;
    } else if (p1 == s->latch) {
        s->pre = p0;
    } else {
        return false;
    }
    uint32_t pt = vir::block_terminator(f, s->pre);

    return s->pre != h && s->pre != s->body && s->pre != s->latch && pt &&
           f->insns[pt].op == vir::Op::Br && f->insns[pt].a == h &&
           !(f->blocks[s->pre].flags & vir::VirBlockFlagLpad);
}

struct Builder {
    vir::Editor &ed;
    vir::Function *f;
    uint32_t at; /* the value whose source location the new instructions take */

    uint32_t insn(vir::Op op, vir::Type type, uint16_t flags, uint32_t a,
                  uint32_t b, uint32_t c) const
    {
        return ed.insert(vir::Insn{.op = op,
                                   .type = type,
                                   .flags = flags,
                                   .a = a,
                                   .b = b,
                                   .c = c},
                         at);
    }
    uint32_t constant(uint64_t k) const
    {
        return insn(vir::Op::Iconst, vir::Type::I64, 0, 0,
                    static_cast<uint32_t>(k), static_cast<uint32_t>(k >> 32));
    }
    uint32_t compare(vir::IntCondition code, uint32_t a, uint32_t b) const
    {
        return insn(vir::Op::Icmp, vir::Type::I32,
                    static_cast<uint16_t>(code), a, b, 0);
    }
    /* br to block to with argument x (0: none) */
    void jump(uint32_t to, uint32_t x) const
    {
        uint32_t list = 0;

        if (x) {
            list = vir::extra_add(f, &x, 1);
            if (!list)
                ed.failed = true;
        }
        insn(vir::Op::Br, vir::Type::Void, 0, to, 0, list);
    }
    void branch(uint32_t condition, uint32_t yes, uint32_t no) const
    {
        insn(vir::Op::Brif, vir::Type::Void, 0, condition, yes, no);
    }
    /* the address of element i */
    uint32_t element(const Search *s, uint32_t i) const
    {
        uint32_t offset = insn(vir::Op::Mul, vir::Type::I64, 0, i,
                               constant(s->width), 0);

        return insn(vir::Op::Ptradd, vir::Type::Ptr, 0, s->base, offset, 0);
    }
};

void search_apply(vir::Editor &ed, vir::Function *f, const Search *s)
{
    Builder b{.ed = ed, .f = f, .at = s->load};
    vir::Insn load = f->insns[s->load];
    uint32_t pre_first = f->blocks[s->pre].first,
             pre_t = vir::block_terminator(f, s->pre);
    vir::Insn enter = f->insns[pre_t];
    uint32_t first = f->extra[enter.c];
    uint32_t lanes_in_round = SEARCH_ALIGNMENT / s->width;
    vir::Type vector = vir::Type::I32x4;
    /* the blocks, empty: P's four, the two that leave to h, V's entry and V's three */
    uint32_t peel = ed.block_add(0), peel_address = ed.block_add(0),
             peel_test = ed.block_add(0), peel_step = ed.block_add(0),
             peel_out = ed.block_add(0), enter_vector = ed.block_add(0),
             round = ed.block_add(0), round_body = ed.block_add(0),
             round_step = ed.block_add(0), round_out = ed.block_add(0);

    if (ed.failed)
        return;

    /* the entering block goes to P */
    ed.block_restart(s->pre);
    for (uint32_t v = pre_first; v < pre_t; v++)
        ed.copy(v);
    b.insn(vir::Op::Br, vir::Type::Void, enter.flags, peel, 0,
           vir::extra_add(f, &first, 1));

    /* P */
    ed.block_restart(peel);
    uint32_t i = b.insn(vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0);

    b.branch(b.compare(vir::IntCondition::Sge, i, s->bound), peel_out,
             peel_address);
    ed.block_restart(peel_address);
    uint32_t address = b.element(s, i);
    uint32_t low =
        b.insn(vir::Op::And, vir::Type::I64, 0,
               b.insn(vir::Op::P2i, vir::Type::I64, 0, address, 0, 0),
               b.constant(SEARCH_ALIGNMENT - 1), 0);

    b.branch(b.compare(vir::IntCondition::Eq, low, b.constant(0)),
             enter_vector, peel_test);
    ed.block_restart(peel_test);
    vir::Insn one = load;

    one.a = address;
    b.branch(b.compare(vir::IntCondition::Eq, ed.insert(one, s->load), s->key),
             peel_out, peel_step);
    ed.block_restart(peel_step);
    b.jump(peel, b.insn(vir::Op::Add, vir::Type::I64, vir::VirInsnFlagNsw, i,
                        b.constant(1), 0));
    ed.block_restart(peel_out);
    b.jump(s->header, i);

    /* V */
    ed.block_restart(enter_vector);
    uint32_t keys = b.insn(vir::Op::Vsplat, vector, 0, s->key, 0, 0);

    b.jump(round, i);
    ed.block_restart(round);
    uint32_t q = b.insn(vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0);
    uint32_t left = b.insn(vir::Op::Sub, vir::Type::I64, 0, s->bound, q, 0);

    b.branch(b.compare(vir::IntCondition::Ult, left, b.constant(lanes_in_round)),
             round_out, round_body);
    ed.block_restart(round_body);
    vir::Insn wide = load;
    uint32_t low_address = b.element(s, q);

    wide.type = vector;
    wide.a = low_address;
    wide.b = 0; /* a vector access has no alias tag */
    uint32_t low_lanes = ed.insert(wide, s->load);

    wide.a = b.insn(vir::Op::Ptradd, vir::Type::Ptr, 0, low_address,
                    b.constant(SEARCH_ALIGNMENT / 2), 0);
    uint32_t high_lanes = ed.insert(wide, s->load);
    auto equal = static_cast<uint16_t>(vir::IntCondition::Eq);
    uint32_t any = b.insn(vir::Op::Or, vector, 0,
                          b.insn(vir::Op::Vicmp, vector, equal, low_lanes, keys, 0),
                          b.insn(vir::Op::Vicmp, vector, equal, high_lanes, keys, 0),
                          0);
    uint32_t count = b.insn(vir::Op::Vreduce, vir::Type::I32, 0, any, 0, 0);
    uint32_t zero = b.insn(vir::Op::Iconst, vir::Type::I32, 0, 0, 0, 0);
    b.branch(b.compare(vir::IntCondition::Ne, count, zero), round_out,
             round_step);
    ed.block_restart(round_step);
    b.jump(round, b.insn(vir::Op::Add, vir::Type::I64, vir::VirInsnFlagNsw, q,
                         b.constant(lanes_in_round), 0));
    ed.block_restart(round_out);
    b.jump(s->header, q);
}

} // namespace

bool search_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    std::array<Search, SEARCH_EDITS> loops;
    uint32_t n = 0;

    if (ctx->no_vectorize || !vir::cfg_build(f))
        return false;
    for (uint32_t h = 1; h < f->block_count && n < loops.size(); h++)
        if (search_loop(f, h, &loops[n]))
            n++;
    if (!n)
        return false;
    vir::Editor ed(f);

    for (uint32_t k = 0; k < n; k++) {
        /* two loops that one block enters: the second waits for another run */
        bool shared = false;

        for (uint32_t j = 0; j < k; j++)
            shared = shared || loops[j].pre == loops[k].pre;
        if (!shared)
            search_apply(ed, f, &loops[k]);
    }
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
