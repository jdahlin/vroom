/*
 * search-loops: a loop that looks for the first element that compares some way with a key reads
 * two vectors a round.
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
 *        the key in every lane; the lanes' sum is 0 when none matches
 *     h: the loop as it was, from the index P or V stopped at
 *
 * P and V leave through h with the index of the element they stopped at, and h does that round
 * again: a match V saw is found by h within a round's elements, and what follows the loop reads
 * h's values as before.  Nothing of the old loop changes but the block that entered it, which
 * now enters P.  So V need not be exact where it says "a lane matches": it must only never pass
 * over an element the loop stops at.
 *
 * The loop is a header h with one parameter, the induction, and two predecessors, the block
 * that enters (it ends in a br) and the latch; then
 *   - bounded: h is `icmp induction, n` and a brif that goes on to the work block (of h alone)
 *     while induction < n, signed or unsigned, or induction != n; or not bounded
 *     (`while (*p != key) p++`): h is the work block itself;
 *   - the work block: the element's address, a load of W bytes as an i32 (W 4, 2 or 1, not
 *     volatile), its icmp with the key and a brif that goes on to the latch (of the work block
 *     alone).  W 4: any condition.  W 2 and 1: equality alone, since V compares the element's
 *     bits with the key's low ones (equal elements are equal there; an unequal one may be
 *     too).  W 1 has no lanes of its own: a 32-bit lane is four elements (see search_apply);
 *   - the latch: the step and the br back.
 * The induction is an index (i64, or i32 extended to i64 the way the bound compares it: only
 * then are a round's elements one after the other; with no bound, sign-extended with a step
 * that may not wrap), the address `a + index * W` (a mul or a shl) and the step `add index, 1`;
 * or a pointer, the address itself, with the step `ptradd pointer, W`.  n, a and the key come
 * from outside the loop.
 *
 * P is the loop's own instructions made again.  V carries the induction and, when bounded, the
 * count of elements left: `n - index` (zero-extended: the index is below n), or the byte
 * difference of the pointers shifted right (when that is not what is left, the loop itself
 * runs past n, and so may V).  A round goes on while the count is at least its elements.  An
 * address that is no multiple of W never gets aligned: P then runs the whole loop.
 *
 * A second shape, a loop of rounds of several elements (std::find as libstdc++ writes it), is
 * described at rounds_loop below.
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
constexpr uint32_t SEARCH_CHAIN =
    3; /* an address is at most ext, mul, ptradd */

struct Search {
    uint32_t header, pre, work, latch;
    bool bounded;
    vir::IntCondition
        more; /* bounded: induction `more` n while the loop goes on */
    vir::IntCondition
        match; /* the loop stops when load `match` key (operands as the icmp's) */
    uint32_t induction, bound, key, load, test, step; /* values */
    uint32_t width;       /* bytes of an element: 4, 2 or 1 */
    uint32_t chain_count; /* the address's instructions, in front of the load */
};

struct Renaming {
    std::array<uint32_t, SEARCH_CHAIN + 4> from{}, to{};
    uint32_t count = 0;

    void add(uint32_t old, uint32_t made)
    {
        from[count] = old;
        to[count++] = made;
    }
    uint32_t of(uint32_t v) const
    {
        for (uint32_t k = 0; k < count; k++)
            if (from[k] == v)
                return to[k];
        return v;
    }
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
           !search_in_block(f, s->work, v) && !search_in_block(f, s->latch, v);
}

bool search_inverse(vir::IntCondition code, vir::IntCondition *inverse)
{
    switch (code) {
    case vir::IntCondition::Eq:
        *inverse = vir::IntCondition::Ne;
        return true;
    case vir::IntCondition::Ne:
        *inverse = vir::IntCondition::Eq;
        return true;
    case vir::IntCondition::Slt:
        *inverse = vir::IntCondition::Sge;
        return true;
    case vir::IntCondition::Sge:
        *inverse = vir::IntCondition::Slt;
        return true;
    case vir::IntCondition::Sle:
        *inverse = vir::IntCondition::Sgt;
        return true;
    case vir::IntCondition::Sgt:
        *inverse = vir::IntCondition::Sle;
        return true;
    case vir::IntCondition::Ult:
        *inverse = vir::IntCondition::Uge;
        return true;
    case vir::IntCondition::Uge:
        *inverse = vir::IntCondition::Ult;
        return true;
    case vir::IntCondition::Ule:
        *inverse = vir::IntCondition::Ugt;
        return true;
    case vir::IntCondition::Ugt:
        *inverse = vir::IntCondition::Ule;
        return true;
    }
    return false;
}

bool search_plain_block(const vir::Function *f, uint32_t b)
{
    return !(f->blocks[b].flags &
             (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr));
}

/* the element's address and the step: the induction is an index or a pointer whose elements
   lie one after the other.  The chain's instructions are the ones in front of the load */
bool search_address(const vir::Function *f, Search *s, uint32_t chain_first)
{
    const vir::Insn *load = &f->insns[s->load], *step = &f->insns[s->step];
    vir::Type type = f->insns[s->induction].type;
    uint64_t k = 0;

    if (type == vir::Type::Ptr) {
        s->chain_count = 0;
        return load->a == s->induction && step->op == vir::Op::Ptradd &&
               step->a == s->induction && search_constant(f, step->b, &k) &&
               k == s->width;
    }
    if (type != vir::Type::I64 && type != vir::Type::I32)
        return false;
    if (step->op != vir::Op::Add || step->a != s->induction ||
        !search_constant(f, step->b, &k) || k != 1)
        return false;
    /* ptradd a, (mul or shl of the index; the index itself when W is 1), right in front of
       the load */
    uint32_t scaled = s->width != 1;

    if (load->a != s->load - 1 || s->load < chain_first + 1 + scaled)
        return false;
    const vir::Insn *address = &f->insns[s->load - 1];
    uint32_t index = address->b;

    if (address->op != vir::Op::Ptradd || !search_invariant(f, s, address->a))
        return false;
    if (scaled) {
        const vir::Insn *scale = &f->insns[s->load - 2];

        if (address->b != s->load - 2 || !search_constant(f, scale->b, &k))
            return false;
        if (!((scale->op == vir::Op::Mul && k == s->width) ||
              (scale->op == vir::Op::Shl && k < 4 && (1ull << k) == s->width)))
            return false;
        index = scale->a;
    }
    if (type == vir::Type::I64) {
        s->chain_count = 1 + scaled;
        return index == s->induction;
    }
    /* an i32 index, extended as the bound compares it */
    if (s->load < chain_first + 2 + scaled || index != s->load - 2 - scaled)
        return false;
    const vir::Insn *extension = &f->insns[index];
    bool is_signed = extension->flags & vir::VirInsnFlagMs;

    s->chain_count = 2 + scaled;
    if (extension->op != vir::Op::Ext || extension->type != vir::Type::I64 ||
        extension->a != s->induction || (extension->flags & 3u) != 2)
        return false;
    if (!s->bounded)
        return is_signed && (step->flags & vir::VirInsnFlagNsw);
    if (s->more == vir::IntCondition::Slt)
        return is_signed;
    return s->more == vir::IntCondition::Ult && !is_signed;
}

/* whether h heads a search loop, into *s */
bool search_loop(const vir::Function *f, uint32_t h, Search *s)
{
    const vir::Block *hb = &f->blocks[h];
    uint32_t ht = vir::block_terminator(f, h);

    if (hb->predecessor_count != 2 || hb->parameter_count != 1 || !ht ||
        hb->insn_count < 3 || f->insns[ht].op != vir::Op::Brif ||
        f->insns[ht].b == f->insns[ht].c || !search_plain_block(f, h))
        return false;
    const vir::Insn *br = &f->insns[ht];

    s->header = h;
    s->induction = hb->first;
    s->bounded = hb->insn_count == 3 && br->a == hb->first + 1 &&
                 f->insns[br->a].op == vir::Op::Icmp &&
                 f->insns[br->a].a == s->induction;
    s->work = h;
    if (s->bounded) {
        const vir::Insn *test = &f->insns[br->a];
        vir::IntCondition code = vir::int_condition(test), inverse = code;

        if (!search_inverse(code, &inverse))
            return false;
        /* the true target is the work block when the code is the one that goes on */
        if (code == vir::IntCondition::Slt || code == vir::IntCondition::Ult ||
            code == vir::IntCondition::Ne) {
            s->more = code;
            s->work = br->b;
        } else {
            s->more = inverse;
            s->work = br->c;
        }
        if (s->more != vir::IntCondition::Slt &&
            s->more != vir::IntCondition::Ult &&
            s->more != vir::IntCondition::Ne)
            return false;
        s->bound = test->b;
        s->test = br->a;
        if (s->work == h || f->blocks[s->work].predecessor_count != 1 ||
            f->blocks[s->work].parameter_count ||
            !search_plain_block(f, s->work))
            return false;
    }

    /* the work block: the address, the load, its icmp, the brif */
    const vir::Block *wb = &f->blocks[s->work];
    uint32_t wt = vir::block_terminator(f, s->work),
             chain_first = wb->first + wb->parameter_count;

    if (!wt || wt < chain_first + 2 || f->insns[wt].op != vir::Op::Brif ||
        f->insns[wt].b == f->insns[wt].c || f->insns[wt].a != wt - 1)
        return false;
    const vir::Insn *wbr = &f->insns[wt], *match = &f->insns[wt - 1],
                    *load = &f->insns[wt - 2];
    vir::IntCondition code = vir::int_condition(match), inverse = code;

    s->load = wt - 2;
    if (load->op != vir::Op::Load || (load->flags & vir::VirInsnFlagVol) ||
        load->type != vir::Type::I32 || match->op != vir::Op::Icmp ||
        !search_inverse(code, &inverse))
        return false;
    s->width = 1u << (load->flags & 3u);
    if (s->width > 4)
        return false;
    if (match->a == s->load) {
        s->key = match->b;
    } else if (match->b == s->load) {
        s->key = match->a;
    } else {
        return false;
    }
    if (s->key == s->load)
        return false;

    /* the latch is the target that is not where the loop stops: it goes back to h */
    uint32_t latch_true = wbr->b;
    uint32_t lt = vir::block_terminator(f, latch_true);

    if (latch_true != h && lt && f->insns[lt].op == vir::Op::Br &&
        f->insns[lt].a == h && f->blocks[latch_true].predecessor_count == 1) {
        s->latch = wbr->b;
        s->match = inverse;
    } else {
        s->latch = wbr->c;
        s->match = code;
    }
    if (s->width != 4 && s->match != vir::IntCondition::Eq)
        return false;
    const vir::Block *lb = &f->blocks[s->latch];

    lt = vir::block_terminator(f, s->latch);
    if (s->latch == h || s->latch == s->work || lb->predecessor_count != 1 ||
        lb->parameter_count || lb->insn_count != 2 || !lt ||
        f->insns[lt].op != vir::Op::Br || f->insns[lt].a != h ||
        f->extra[f->insns[lt].c] != lb->first ||
        !search_plain_block(f, s->latch))
        return false;
    s->step = lb->first;
    if (!search_invariant(f, s, s->key) ||
        (s->bounded && !search_invariant(f, s, s->bound)))
        return false;
    if (!search_address(f, s, chain_first) ||
        s->load != chain_first + s->chain_count)
        return false;
    /* i32 != n: the index may wrap on its way, and then a round's elements are apart */
    if (s->bounded && s->more == vir::IntCondition::Ne &&
        f->insns[s->induction].type == vir::Type::I32)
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

    return s->pre != h && s->pre != s->work && s->pre != s->latch && pt &&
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
        return ed.insert(
            vir::Insn{
                .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    uint32_t constant(vir::Type type, uint64_t k) const
    {
        return insn(vir::Op::Iconst, type, 0, 0, static_cast<uint32_t>(k),
                    static_cast<uint32_t>(k >> 32));
    }
    uint32_t compare(vir::IntCondition code, uint32_t a, uint32_t b) const
    {
        return insn(vir::Op::Icmp, vir::Type::I32, static_cast<uint16_t>(code),
                    a, b, 0);
    }
    /* br to block to with arguments x and, when it is not 0, y */
    void jump(uint32_t to, uint32_t x, uint32_t y) const
    {
        std::array<uint32_t, 2> arguments = {x, y};
        uint32_t list = vir::extra_add(f, arguments.data(), 1 + (y != 0));

        if (!list)
            ed.failed = true;
        insn(vir::Op::Br, vir::Type::Void, 0, to, 0, list);
    }
    void branch(uint32_t condition, uint32_t yes, uint32_t no) const
    {
        insn(vir::Op::Brif, vir::Type::Void, 0, condition, yes, no);
    }
    /* instruction v again, its operands through renaming; v then reads as the new one */
    uint32_t again(uint32_t v, Renaming *renaming) const
    {
        vir::Insn y = f->insns[v];

        vir::OperandIterator it = vir::operand_iterator(f, &y, false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            *o = renaming->of(*o);
        uint32_t made = ed.insert(y, v);

        renaming->add(v, made);
        return made;
    }
    /* the element's address with the induction as renaming has it */
    uint32_t address(const Search *s, Renaming *renaming) const
    {
        for (uint32_t v = s->load - s->chain_count; v < s->load; v++)
            again(v, renaming);
        return renaming->of(f->insns[s->load].a);
    }
};

/* the test of a round: whether one of the 32 bytes at an address is an element the loop stops
   at (or looks like one: see the head of the file) */
struct VectorTest {
    uint32_t width = 0;
    vir::Type lanes = vir::Type::I32x4;
    uint32_t keys = 0, byte_ones = 0, byte_highs = 0, all_ones = 0, zeros = 0;

    /* the vectors of constants and of the key, in the block that enters the rounds */
    void prepare(const Builder &b, uint32_t element_width, uint32_t key)
    {
        width = element_width;
        if (width == 2)
            lanes = vir::Type::I16x8;
        if (width != 1) {
            keys = b.insn(vir::Op::Vsplat, lanes, 0, key, 0, 0);
            return;
        }
        auto splat = [&b](uint32_t scalar) {
            return b.insn(vir::Op::Vsplat, vir::Type::I32x4, 0, scalar, 0, 0);
        };
        uint32_t byte = b.insn(vir::Op::And, vir::Type::I32, 0, key,
                               b.constant(vir::Type::I32, 0xff), 0);

        keys = splat(b.insn(vir::Op::Mul, vir::Type::I32, 0, byte,
                            b.constant(vir::Type::I32, 0x01010101u), 0));
        byte_ones = splat(b.constant(vir::Type::I32, 0x01010101u));
        byte_highs = splat(b.constant(vir::Type::I32, 0x80808080u));
        all_ones = splat(b.constant(vir::Type::I32, 0xffffffffu));
        zeros = splat(b.constant(vir::Type::I32, 0));
    }

    /* an i32 that is not 0 when the round stops.  load is the loop's load of an element (its
       instruction `at`), match the condition the loop stops on, key_first when the key is the
       icmp's first operand */
    uint32_t stops(const Builder &b, vir::Insn load, uint32_t at,
                   uint32_t address, vir::IntCondition match,
                   bool key_first) const
    {
        vir::Insn wide = load;

        wide.type = lanes;
        wide.flags &= static_cast<uint16_t>(~vir::VirInsnFlagMs);
        if (width == 1) /* an access of 4-byte lanes */
            wide.flags = static_cast<uint16_t>((wide.flags & ~3u) | 2u);
        wide.a = address;
        wide.b = 0; /* a vector access has no alias tag */
        uint32_t low_lanes = b.ed.insert(wide, at);

        wide.a = b.insn(vir::Op::Ptradd, vir::Type::Ptr, 0, address,
                        b.constant(vir::Type::I64, SEARCH_ALIGNMENT / 2), 0);
        uint32_t high_lanes = b.ed.insert(wide, at);

        if (width == 1) {
            /* a lane is four elements: one of them is the key when `x - 0x01010101 & ~x &
               0x80808080` is not 0, x the lane with the key's byte taken out of each byte.  The
               lanes that are 0 are -1 after the vicmp: four of them add up to -4 */
            uint32_t clean = 0;

            for (uint32_t loaded : {low_lanes, high_lanes}) {
                uint32_t x = b.insn(vir::Op::Xor, lanes, 0, loaded, keys, 0);
                uint32_t borrows =
                    b.insn(vir::Op::Sub, lanes, 0, x, byte_ones, 0);
                uint32_t inverse =
                    b.insn(vir::Op::Xor, lanes, 0, x, all_ones, 0);
                uint32_t found =
                    b.insn(vir::Op::And, lanes, 0,
                           b.insn(vir::Op::And, lanes, 0, borrows, inverse, 0),
                           byte_highs, 0);

                if (clean)
                    found = b.insn(vir::Op::Or, lanes, 0, clean, found, 0);
                clean = found;
            }
            uint32_t zero_lanes = b.insn(
                vir::Op::Vicmp, lanes,
                static_cast<uint16_t>(vir::IntCondition::Eq), clean, zeros, 0);

            /* (arguments that each make an instruction would have no order: here and below) */
            const uint32_t sum =
                b.insn(vir::Op::Vreduce, vir::Type::I32, 0, zero_lanes, 0, 0);
            const uint32_t all =
                b.constant(vir::Type::I32, static_cast<uint32_t>(-4));
            return b.compare(vir::IntCondition::Ne, sum, all);
        }
        auto code = static_cast<uint16_t>(match);
        uint32_t low_match = 0, high_match = 0;

        if (key_first) {
            low_match = b.insn(vir::Op::Vicmp, lanes, code, keys, low_lanes, 0);
            high_match =
                b.insn(vir::Op::Vicmp, lanes, code, keys, high_lanes, 0);
        } else {
            low_match = b.insn(vir::Op::Vicmp, lanes, code, low_lanes, keys, 0);
            high_match =
                b.insn(vir::Op::Vicmp, lanes, code, high_lanes, keys, 0);
        }
        uint32_t any = b.insn(vir::Op::Or, lanes, 0, low_match, high_match, 0);

        /* (16-bit lanes: a 32-bit lane of the mask is 0, 0xffff, 0xffff0000 or -1, and no four
           of those add up to 0 unless all are 0) */
        if (lanes != vir::Type::I32x4)
            any = b.insn(vir::Op::Bitcast, vir::Type::I32x4, 0, any, 0, 0);
        const uint32_t sum =
            b.insn(vir::Op::Vreduce, vir::Type::I32, 0, any, 0, 0);
        const uint32_t none = b.constant(vir::Type::I32, 0);
        return b.compare(vir::IntCondition::Ne, sum, none);
    }
};

void search_apply(vir::Editor &ed, vir::Function *f, const Search *s)
{
    Builder b{.ed = ed, .f = f, .at = s->load};
    vir::Insn load = f->insns[s->load], match = f->insns[s->load + 1];
    uint32_t pre_first = f->blocks[s->pre].first,
             pre_t = vir::block_terminator(f, s->pre);
    vir::Insn enter = f->insns[pre_t];
    uint32_t first = f->extra[enter.c];
    uint32_t elements = SEARCH_ALIGNMENT / s->width;
    vir::Type type = f->insns[s->induction].type;

    /* the blocks, empty: P's, the two that leave to h, V's entry and V's */
    uint32_t peel = ed.block_add(0), peel_address = peel,
             peel_test = ed.block_add(0), peel_step = ed.block_add(0),
             peel_out = ed.block_add(0), enter_vector = ed.block_add(0),
             round = ed.block_add(0), round_body = round,
             round_step = ed.block_add(0), round_out = ed.block_add(0);

    if (s->bounded) {
        peel_address = ed.block_add(0);
        round_body = ed.block_add(0);
    }
    if (ed.failed)
        return;

    /* the entering block goes to P */
    ed.block_restart(s->pre);
    for (uint32_t v = pre_first; v < pre_t; v++)
        ed.copy(v);
    b.insn(vir::Op::Br, vir::Type::Void, enter.flags, peel, 0,
           vir::extra_add(f, &first, 1));

    /* P */
    Renaming renaming;

    ed.block_restart(peel);
    uint32_t i = b.insn(vir::Op::Bparam, type, 0, 0, 0, 0);

    renaming.add(s->induction, i);
    if (s->bounded) {
        b.branch(b.compare(s->more, i, s->bound), peel_address, peel_out);
        ed.block_restart(peel_address);
    }
    uint32_t address = b.address(s, &renaming);
    const uint32_t bits =
        b.insn(vir::Op::P2i, vir::Type::I64, 0, address, 0, 0);
    const uint32_t mask = b.constant(vir::Type::I64, SEARCH_ALIGNMENT - 1);
    uint32_t low = b.insn(vir::Op::And, vir::Type::I64, 0, bits, mask, 0);

    b.branch(
        b.compare(vir::IntCondition::Eq, low, b.constant(vir::Type::I64, 0)),
        enter_vector, peel_test);
    ed.block_restart(peel_test);
    b.again(s->load, &renaming);
    uint32_t stop = b.again(s->load + 1, &renaming);

    if (vir::int_condition(&match) == s->match) {
        b.branch(stop, peel_out, peel_step);
    } else {
        b.branch(stop, peel_step, peel_out);
    }
    ed.block_restart(peel_step);
    b.jump(peel, b.again(s->step, &renaming), 0);
    ed.block_restart(peel_out);
    b.jump(s->header, i, 0);

    /* V */
    ed.block_restart(enter_vector);
    VectorTest test;
    uint32_t left = 0;

    test.prepare(b, s->width, s->key);
    if (s->bounded && type == vir::Type::Ptr) {
        uint32_t shift = 2 - (s->width == 2) - 2 * (s->width == 1);

        const uint32_t bytes =
            b.insn(vir::Op::Psub, vir::Type::I64, 0, s->bound, i, 0);
        const uint32_t count = b.constant(vir::Type::I64, shift);
        left = b.insn(vir::Op::Lshr, vir::Type::I64, 0, bytes, count, 0);
    } else if (s->bounded) {
        left = b.insn(vir::Op::Sub, type, 0, s->bound, i, 0);
        if (type == vir::Type::I32)
            left = b.insn(vir::Op::Ext, vir::Type::I64, 2, left, 0, 0);
    }
    b.jump(round, i, left);
    ed.block_restart(round);
    Renaming in_round;
    uint32_t q = b.insn(vir::Op::Bparam, type, 0, 0, 0, 0), count = 0;

    in_round.add(s->induction, q);
    if (s->bounded) {
        count = b.insn(vir::Op::Bparam, vir::Type::I64, 0, 0, 0, 0);
        b.branch(b.compare(vir::IntCondition::Ult, count,
                           b.constant(vir::Type::I64, elements)),
                 round_out, round_body);
        ed.block_restart(round_body);
    }
    uint32_t leave = test.stops(b, load, s->load, b.address(s, &in_round),
                                s->match, match.a != s->load);

    b.branch(leave, round_out, round_step);
    ed.block_restart(round_step);
    uint32_t next = 0;

    if (type == vir::Type::Ptr) {
        next = b.insn(vir::Op::Ptradd, vir::Type::Ptr, 0, q,
                      b.constant(vir::Type::I64, SEARCH_ALIGNMENT), 0);
    } else {
        next = b.insn(vir::Op::Add, type, 0, q, b.constant(type, elements), 0);
    }
    if (s->bounded)
        count = b.insn(vir::Op::Sub, vir::Type::I64, 0, count,
                       b.constant(vir::Type::I64, elements), 0);
    b.jump(round, next, count);
    ed.block_restart(round_out);
    b.jump(s->header, q, 0);
}

/*
 * A loop of rounds: K elements a round, one after the other, each tested for the key, and a
 * count of rounds (libstdc++'s std::find: four a round).
 *
 *     h(p:ptr, c:i64):
 *       t = icmp.sgt c, 0
 *       brif t, first, out
 *     first: x0 = load p; brif (icmp.eq x0, key), found0, second
 *     second: x1 = load (ptradd p, W); brif (icmp.eq x1, key), found1, ...
 *     ...
 *     latch: p1 = ptradd p, K*W; c1 = sub c, 1; br h(p1, c1)
 *
 * The blocks of a round may be cut further (a br between a test and its brif), and the key may
 * be a load of a slot's address: the loop stores nothing and calls nothing, so the slot holds
 * one value through it, which the new code loads once in front.
 *
 * The new code walks the 32-byte chunks from the one the first element is in, by the offset d
 * of the chunk from p (-31..0 at first):
 *
 *     V(d): while d < c*K*W: no byte of the chunk at p + d looks like the key: d += 32
 *     out:  r = d / (K*W), at least 0 and at most c; h(p + r*K*W, c - r)
 *
 * Every element in front of a chunk that V reads was read and is not the key, and the chunk
 * starts below the end, so the loop reads the element at its start and the chunk's page is
 * there to read.  r rounds lie in front of the chunk V stopped at: h goes on as after r rounds
 * that found nothing.  A chunk may look like it has the key where no element is it (bytes in
 * front of p, or after the end): h decides.  Elements that are not aligned to their size do
 * not lie in lanes: the loop then runs as it was.
 */
constexpr uint32_t ROUND_BLOCKS = 24, ROUND_VALUES = 48, ROUND_ELEMENTS = 8;

struct Rounds {
    uint32_t header, pre;
    uint32_t pointer, count; /* h's parameters */
    uint32_t
        pointer_position; /* which of h's parameters the pointer is: 0 or 1 */
    uint32_t key,
        key_load; /* the key: a value from outside, or a load of a slot */
    bool key_slot;
    uint32_t load;            /* a load of an element */
    uint32_t width, elements; /* W, K */
};

/* what the matcher knows of a value of the round */
enum class RoundValue : uint8_t {
    Address,
    Element,
    Key,
    Test,
    CountLess
}; /* p + offset, its load, a load of the key's slot, element == key, c - 1 */

struct RoundValues {
    std::array<uint32_t, ROUND_VALUES> value{}, offset{};
    std::array<RoundValue, ROUND_VALUES> kind{};
    std::array<bool, ROUND_VALUES> stops_if_true{};
    uint32_t count = 0;

    bool add(uint32_t v, RoundValue k, uint32_t at, bool stops)
    {
        if (count == value.size())
            return false;
        value[count] = v;
        kind[count] = k;
        offset[count] = at;
        stops_if_true[count++] = stops;
        return true;
    }
    /* the entry of v as a k, or count */
    uint32_t find(uint32_t v, RoundValue k) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (value[i] == v && kind[i] == k)
                return i;
        return count;
    }
};

/* instruction v of a round's block, into known; false when a round has no such instruction */
bool round_instruction(const vir::Function *f, Rounds *r, RoundValues *known,
                       uint32_t v)
{
    const vir::Insn *in = &f->insns[v];
    uint64_t k = 0;
    uint32_t e = 0;

    switch (in->op) {
    case vir::Op::Ptradd:
        return in->a == r->pointer && search_constant(f, in->b, &k) &&
               k < 4096 &&
               known->add(v, RoundValue::Address, static_cast<uint32_t>(k),
                          false);
    case vir::Op::Sub:
        return in->a == r->count && search_constant(f, in->b, &k) && k == 1 &&
               known->add(v, RoundValue::CountLess, 0, false);
    case vir::Op::Add:
        return in->a == r->count && search_constant(f, in->b, &k) &&
               k == ~0ull && known->add(v, RoundValue::CountLess, 0, false);
    case vir::Op::Load: {
        if ((in->flags & vir::VirInsnFlagVol) || in->type != vir::Type::I32)
            return false;
        if (in->a < f->constant_count) {
            /* the key's slot: one slot, read one way */
            if (f->insns[in->a].op != vir::Op::Slotaddr)
                return false;
            if (r->key_load) {
                const vir::Insn *first = &f->insns[r->key_load];

                if (first->a != in->a || first->flags != in->flags)
                    return false;
            } else {
                r->key_load = v;
            }
            return known->add(v, RoundValue::Key, 0, false);
        }
        uint32_t at = 0, width = 1u << (in->flags & 3u);

        if (in->a != r->pointer) {
            e = known->find(in->a, RoundValue::Address);
            if (e == known->count)
                return false;
            at = known->offset[e];
        }
        if (r->width && r->width != width)
            return false;
        r->width = width;
        r->load = v;
        return known->add(v, RoundValue::Element, at, false);
    }
    case vir::Op::Icmp: {
        vir::IntCondition code = vir::int_condition(in);
        uint32_t element = in->a, key = in->b;

        if (code != vir::IntCondition::Eq && code != vir::IntCondition::Ne)
            return false;
        e = known->find(element, RoundValue::Element);
        if (e == known->count) {
            element = in->b;
            key = in->a;
            e = known->find(element, RoundValue::Element);
        }
        if (e == known->count)
            return false;
        /* the key: a load of the slot, or a value from outside the round (rounds_loop looks
           where it is from); the first test names it and the others agree */
        bool slot = known->find(key, RoundValue::Key) != known->count,
             first = true;

        for (uint32_t i = 0; i < known->count; i++) {
            first = first && known->kind[i] != RoundValue::Test;
            if (!slot && known->value[i] == key)
                return false;
        }
        if (!slot && (key == r->pointer || key == r->count))
            return false;
        if (slot)
            key = 0;
        if (first) {
            r->key = key;
            r->key_slot = slot;
        } else if (r->key != key || r->key_slot != slot) {
            return false;
        }
        return known->add(v, RoundValue::Test, known->offset[e],
                          code == vir::IntCondition::Eq);
    }
    default:
        return false;
    }
}

/* whether h heads a loop of rounds, into *r */
bool rounds_loop(const vir::Function *f, uint32_t h, Rounds *r)
{
    const vir::Block *hb = &f->blocks[h];
    uint32_t ht = vir::block_terminator(f, h);
    uint64_t k = 1;

    *r = Rounds{};
    if (hb->predecessor_count != 2 || hb->parameter_count != 2 ||
        hb->insn_count != 4 || !ht || f->insns[ht].op != vir::Op::Brif ||
        f->insns[ht].a != hb->first + 2 || f->insns[ht].b == f->insns[ht].c ||
        !search_plain_block(f, h))
        return false;
    const vir::Insn *test = &f->insns[hb->first + 2], *br = &f->insns[ht];

    r->header = h;
    r->pointer = hb->first;
    r->count = hb->first + 1;
    if (f->insns[r->pointer].type != vir::Type::Ptr) {
        r->pointer = hb->first + 1;
        r->count = hb->first;
        r->pointer_position = 1;
    }
    if (f->insns[r->pointer].type != vir::Type::Ptr ||
        f->insns[r->count].type != vir::Type::I64 ||
        test->op != vir::Op::Icmp || test->a != r->count ||
        !search_constant(f, test->b, &k) || k != 0)
        return false;
    uint32_t block = br->b;

    if (vir::int_condition(test) == vir::IntCondition::Sle)
        block = br->c;
    else if (vir::int_condition(test) != vir::IntCondition::Sgt)
        return false;

    /* the round's blocks, to the br back */
    std::array<uint32_t, ROUND_BLOCKS> blocks, exits;
    uint32_t block_count = 0, exit_count = 0, latch = 0;
    RoundValues known;

    for (;;) {
        const vir::Block *b = &f->blocks[block];
        uint32_t t = vir::block_terminator(f, block);

        if (block_count == blocks.size() || block == h || !t ||
            b->predecessor_count != 1 || b->parameter_count ||
            !search_plain_block(f, block))
            return false;
        blocks[block_count++] = block;
        for (uint32_t v = b->first; v < t; v++)
            if (!round_instruction(f, r, &known, v))
                return false;
        const vir::Insn *end = &f->insns[t];

        if (end->op == vir::Op::Br && end->a == h) {
            latch = block;
            uint32_t next_pointer = f->extra[end->c + r->pointer_position],
                     next_count = f->extra[end->c + 1 - r->pointer_position];
            uint32_t e = known.find(next_pointer, RoundValue::Address);

            if (e == known.count || !r->elements ||
                known.offset[e] != r->elements * r->width ||
                known.find(next_count, RoundValue::CountLess) == known.count)
                return false;
            break;
        }
        if (end->op == vir::Op::Br) {
            if (f->blocks[end->a].parameter_count)
                return false;
            block = end->a;
            continue;
        }
        if (end->op != vir::Op::Brif || end->b == end->c)
            return false;
        /* a test: the elements in their order */
        uint32_t e = known.find(end->a, RoundValue::Test);

        if (e == known.count || r->elements == ROUND_ELEMENTS ||
            known.offset[e] != r->elements * r->width)
            return false;
        r->elements++;
        if (known.stops_if_true[e]) {
            exits[exit_count++] = end->b;
            block = end->c;
        } else {
            exits[exit_count++] = end->c;
            block = end->b;
        }
    }
    /* an exit is no block of the loop */
    for (uint32_t i = 0; i < exit_count; i++) {
        if (exits[i] == h)
            return false;
        for (uint32_t j = 0; j < block_count; j++)
            if (exits[i] == blocks[j])
                return false;
    }
    uint32_t bytes = r->elements * r->width;

    if (r->width > 4 || bytes > SEARCH_ALIGNMENT || (bytes & (bytes - 1)))
        return false;
    if (!r->key_slot && r->key >= f->constant_count) {
        /* from outside: in no block of the loop */
        if (search_in_block(f, h, r->key))
            return false;
        for (uint32_t j = 0; j < block_count; j++)
            if (search_in_block(f, blocks[j], r->key))
                return false;
    }

    uint32_t p0 = f->extra[hb->predecessor_first],
             p1 = f->extra[hb->predecessor_first + 1];

    if (p0 == latch) {
        r->pre = p1;
    } else if (p1 == latch) {
        r->pre = p0;
    } else {
        return false;
    }
    uint32_t pt = vir::block_terminator(f, r->pre);

    if (r->pre == h || !pt || f->insns[pt].op != vir::Op::Br ||
        f->insns[pt].a != h ||
        (f->blocks[r->pre].flags & vir::VirBlockFlagLpad))
        return false;
    for (uint32_t j = 0; j < block_count; j++)
        if (blocks[j] == r->pre)
            return false;
    return true;
}

void rounds_apply(vir::Editor &ed, vir::Function *f, const Rounds *r)
{
    Builder b{.ed = ed, .f = f, .at = r->load};
    uint32_t pre_first = f->blocks[r->pre].first,
             pre_t = vir::block_terminator(f, r->pre);
    vir::Insn enter = f->insns[pre_t];
    uint32_t pointer = f->extra[enter.c + r->pointer_position],
             count = f->extra[enter.c + 1 - r->pointer_position];
    uint32_t bytes = r->elements * r->width, shift = 0;
    auto i64 = vir::Type::I64;

    while ((1u << shift) < bytes)
        shift++;
    uint32_t aligned = ed.block_add(0), prepare = ed.block_add(0),
             round = ed.block_add(0), round_body = ed.block_add(0),
             round_step = ed.block_add(0), round_out = ed.block_add(0),
             as_it_was = ed.block_add(0);

    if (ed.failed)
        return;
    auto to_header = [&](uint32_t p, uint32_t c) {
        if (r->pointer_position) {
            b.jump(r->header, c, p);
        } else {
            b.jump(r->header, p, c);
        }
    };

    /* the entering block: no round, no vectors */
    ed.block_restart(r->pre);
    for (uint32_t v = pre_first; v < pre_t; v++)
        ed.copy(v);
    b.branch(b.compare(vir::IntCondition::Sgt, count, b.constant(i64, 0)),
             aligned, as_it_was);
    ed.block_restart(as_it_was);
    to_header(pointer, count);

    /* elements that lie in lanes */
    ed.block_restart(aligned);
    uint32_t address = b.insn(vir::Op::P2i, i64, 0, pointer, 0, 0);
    uint32_t odd =
        b.insn(vir::Op::And, i64, 0, address, b.constant(i64, r->width - 1), 0);

    b.branch(b.compare(vir::IntCondition::Eq, odd, b.constant(i64, 0)), prepare,
             as_it_was);
    ed.block_restart(prepare);
    VectorTest test;
    uint32_t key = r->key;

    if (r->key_slot)
        key = ed.insert(f->insns[r->key_load], r->key_load);
    test.prepare(b, r->width, key);
    uint32_t total =
        b.insn(vir::Op::Mul, i64, 0, count, b.constant(i64, bytes), 0);
    uint32_t back = b.insn(vir::Op::And, i64, 0, address,
                           b.constant(i64, SEARCH_ALIGNMENT - 1), 0);

    b.jump(round, b.insn(vir::Op::Sub, i64, 0, b.constant(i64, 0), back, 0), 0);

    /* V */
    ed.block_restart(round);
    uint32_t d = b.insn(vir::Op::Bparam, i64, 0, 0, 0, 0);

    b.branch(b.compare(vir::IntCondition::Slt, d, total), round_body,
             round_out);
    ed.block_restart(round_body);
    uint32_t chunk = b.insn(vir::Op::Ptradd, vir::Type::Ptr, 0, pointer, d, 0);

    b.branch(test.stops(b, f->insns[r->load], r->load, chunk,
                        vir::IntCondition::Eq, false),
             round_out, round_step);
    ed.block_restart(round_step);
    b.jump(
        round,
        b.insn(vir::Op::Add, i64, 0, d, b.constant(i64, SEARCH_ALIGNMENT), 0),
        0);

    /* the rounds in front of the chunk */
    ed.block_restart(round_out);
    uint32_t done = b.insn(vir::Op::Ashr, i64, 0, d, b.constant(i64, shift), 0);

    const uint32_t negative =
        b.compare(vir::IntCondition::Slt, done, b.constant(i64, 0));
    const uint32_t zero = b.constant(i64, 0);
    done = b.insn(vir::Op::Select, i64, 0, negative, zero, done);
    done = b.insn(vir::Op::Select, i64, 0,
                  b.compare(vir::IntCondition::Sgt, done, count), count, done);
    const uint32_t passed =
        b.insn(vir::Op::Mul, i64, 0, done, b.constant(i64, bytes), 0);
    const uint32_t next =
        b.insn(vir::Op::Ptradd, vir::Type::Ptr, 0, pointer, passed, 0);
    const uint32_t remaining = b.insn(vir::Op::Sub, i64, 0, count, done, 0);
    to_header(next, remaining);
}

} // namespace

bool search_loops_run(vir::Function *f, vir::PassContext *ctx)
{
    std::array<Search, SEARCH_EDITS> loops;
    std::array<Rounds, SEARCH_EDITS> rounds;
    std::array<uint32_t, 2 * SEARCH_EDITS> entered;
    uint32_t n = 0, round_count = 0, entered_count = 0;

    if (ctx->no_vectorize || !vir::cfg_build(f))
        return false;
    for (uint32_t h = 1; h < f->block_count; h++) {
        if (n < loops.size() && search_loop(f, h, &loops[n]))
            n++;
        else if (round_count < rounds.size() &&
                 rounds_loop(f, h, &rounds[round_count]))
            round_count++;
    }
    if (!n && !round_count)
        return false;
    vir::Editor ed(f);
    /* two loops that one block enters: the second waits for another run */
    auto first_from = [&](uint32_t pre) {
        for (uint32_t j = 0; j < entered_count; j++)
            if (entered[j] == pre)
                return false;
        entered[entered_count++] = pre;
        return true;
    };

    for (uint32_t k = 0; k < n; k++)
        if (first_from(loops[k].pre))
            search_apply(ed, f, &loops[k]);
    for (uint32_t k = 0; k < round_count; k++)
        if (first_from(rounds[k].pre))
            rounds_apply(ed, f, &rounds[k]);
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
