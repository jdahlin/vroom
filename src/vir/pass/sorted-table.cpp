/*
 * sorted-table: a loop that walks a sorted constant table to the first element that ends it
 * becomes a binary search without branches.
 *
 *     static const unsigned short limits[48] = {3, 7, 12, ...};
 *     for (i = 0; i < 48; i++)
 *         if (v <= limits[i])
 *             break;
 *
 *     h(i:i32):
 *       x = ext.4u i
 *       c = icmp.uge i, 48
 *       brif c, out, body
 *     body:
 *       o = mul x, 2
 *       p = ptradd @limits, o
 *       e = load.2u p
 *       m = icmp.ugt v, e
 *       brif m, latch, out
 *     latch:
 *       i1 = add i, 1
 *       br h(i1)
 *
 * The loop goes on while `v REL element` holds.  When the elements the loop can reach are in
 * the order that makes that true for the first few of them and false from there on, whatever v
 * is (not falling for > and >=, not rising for < and <=, as unsigned or signed numbers by the
 * comparison), the index the loop ends with is the count of elements it holds for, and
 * ceil(log2 n) + 1 loads, compares and selects compute it:
 *
 *     base = k                                  (the index the loop starts at)
 *     for (len = n; len > 1; len -= half)       (n = N - k elements; unrolled: n is constant)
 *         half = len / 2
 *         base = v REL table[base + half - 1] ? base + half : base
 *     base = v REL table[base] ? base + 1 : base
 *
 * The loop is then entered at that index, where its own tests end it at once: at N, or at an
 * element the comparison fails for.  What follows the loop reads its values as before.  Its
 * latch is never reached again and ends in a trap, so that the passes after this one see no
 * loop.
 *
 * The table's elements come from the compiler (vir::SimplifyHost::constant_integers), which
 * answers only for an array the unit defines as constant; without a host (virtest) the pass
 * does nothing.  The loop: a header of the index i (i32 or i64; its extension to i64 may be
 * there too) and `icmp i, N`, N constant; the body, of the header alone, is the element's
 * address (the symbol plus the extended index times the element's size), its load (1, 2, 4 or
 * 8 bytes, not volatile), the icmp with a value from outside the loop and the brif; the latch
 * is `add i, 1`.  The block that enters passes a constant.
 *
 * A loop that usually ends within its first elements was faster as it was: 8 elements is the
 * least the pass takes.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t TABLE_EDITS = 8;
constexpr uint64_t TABLE_LEAST = 8, TABLE_MOST = 1024;

struct Table {
    uint32_t header, pre, body, latch;
    uint32_t index;            /* h's parameter */
    uint32_t symbol;           /* the symaddr */
    uint32_t load, test;       /* the element's load and its icmp */
    uint32_t width;            /* bytes of an element */
    uint64_t first, count;     /* k and n = N - k */
    bool goes_on_if_true;      /* the icmp's brif goes to the latch on true */
};

bool table_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    if (c->type == vir::Type::I32)
        *k &= 0xffffffffu;
    return true;
}

bool table_in_block(const vir::Function *f, uint32_t b, uint32_t v)
{
    const vir::Block *k = &f->blocks[b];

    return v >= k->first && v < k->first + k->insn_count;
}

bool table_plain_block(const vir::Function *f, uint32_t b)
{
    return !(f->blocks[b].flags &
             (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr));
}

/* v is the index i, or its extension to i64 */
bool table_index(const vir::Function *f, const Table *t, uint32_t v)
{
    const vir::Insn *in = &f->insns[v];

    if (v == t->index)
        return f->insns[v].type == vir::Type::I64;
    return in->op == vir::Op::Ext && in->type == vir::Type::I64 &&
           in->a == t->index && (in->flags & 3u) == 2 &&
           (table_in_block(f, t->header, v) || table_in_block(f, t->body, v));
}

/* The order of the comparison `v REL element` the loop goes on by, as the icmp has it
   (element_first: the element is its first operand; inverted: the loop goes on when it is
   false).  rising: the elements must not fall; is_signed: compared as signed numbers */
bool table_order(vir::IntCondition code, bool element_first, bool inverted,
                 bool *rising, bool *is_signed)
{
    bool greater = false, known = true;

    switch (code) {
    case vir::IntCondition::Sgt:
    case vir::IntCondition::Sge:
        *is_signed = true;
        greater = true;
        break;
    case vir::IntCondition::Slt:
    case vir::IntCondition::Sle:
        *is_signed = true;
        break;
    case vir::IntCondition::Ugt:
    case vir::IntCondition::Uge:
        *is_signed = false;
        greater = true;
        break;
    case vir::IntCondition::Ult:
    case vir::IntCondition::Ule:
        *is_signed = false;
        break;
    case vir::IntCondition::Eq:
    case vir::IntCondition::Ne:
        known = false;
        break;
    }
    /* `v > element` holds for the first elements when they rise; with the operands the other
       way round, or the comparison inverted, it is the other order */
    *rising = greater != element_first != inverted;
    return known;
}

/* whether h heads a loop over a sorted table, into *t */
bool table_loop(const vir::Function *f, const vir::PassContext *ctx, uint32_t h,
                Table *t)
{
    const vir::Block *hb = &f->blocks[h];
    const vir::SimplifyHost *host = ctx->simplify_host;
    uint32_t ht = vir::block_terminator(f, h);
    uint64_t bound = 0, k = 0;

    if (hb->predecessor_count != 2 || hb->parameter_count != 1 || !ht ||
        (hb->insn_count != 3 && hb->insn_count != 4) ||
        f->insns[ht].op != vir::Op::Brif || f->insns[ht].a != ht - 1 ||
        f->insns[ht].b == f->insns[ht].c || !table_plain_block(f, h))
        return false;
    const vir::Insn *br = &f->insns[ht], *bound_test = &f->insns[ht - 1];

    t->header = h;
    t->index = hb->first;
    if (hb->insn_count == 4 && !table_index(f, t, hb->first + 1))
        return false;
    if (bound_test->op != vir::Op::Icmp || bound_test->a != t->index ||
        !table_constant(f, bound_test->b, &bound))
        return false;
    /* the loop goes on while i < N: the index starts below N and steps by 1, so `!=` and
       both `<` say the same */
    switch (vir::int_condition(bound_test)) {
    case vir::IntCondition::Slt:
    case vir::IntCondition::Ult:
    case vir::IntCondition::Ne:
        t->body = br->b;
        break;
    case vir::IntCondition::Sge:
    case vir::IntCondition::Uge:
    case vir::IntCondition::Eq:
        t->body = br->c;
        break;
    default:
        return false;
    }

    /* the body: [ext] [mul or shl] ptradd, load, icmp, brif */
    const vir::Block *bb = &f->blocks[t->body];
    uint32_t bt = vir::block_terminator(f, t->body);

    if (t->body == h || bb->predecessor_count != 1 || bb->parameter_count ||
        !bt || bb->insn_count < 4 || bb->insn_count > 6 ||
        f->insns[bt].op != vir::Op::Brif || f->insns[bt].a != bt - 1 ||
        f->insns[bt].b == f->insns[bt].c || !table_plain_block(f, t->body))
        return false;
    const vir::Insn *bbr = &f->insns[bt], *test = &f->insns[bt - 1];
    uint32_t value = 0, used = 3; /* instructions of the body accounted for */

    t->test = bt - 1;
    t->load = bt - 2;
    if (test->op != vir::Op::Icmp)
        return false;
    if (test->a == t->load) {
        value = test->b;
    } else if (test->b == t->load) {
        value = test->a;
    } else {
        return false;
    }
    const vir::Insn *load = &f->insns[t->load];

    if (load->op != vir::Op::Load || (load->flags & vir::VirInsnFlagVol) ||
        (load->type != vir::Type::I32 && load->type != vir::Type::I64) ||
        !table_in_block(f, t->body, load->a))
        return false;
    t->width = 1u << (load->flags & 3u);
    const vir::Insn *address = &f->insns[load->a];
    uint32_t index = address->b;

    used++;
    if (address->op != vir::Op::Ptradd || address->a >= f->constant_count ||
        f->insns[address->a].op != vir::Op::Symaddr)
        return false;
    t->symbol = address->a;
    if (t->width != 1) {
        const vir::Insn *scale = &f->insns[index];

        if (!table_in_block(f, t->body, index) ||
            !table_constant(f, scale->b, &k) ||
            !((scale->op == vir::Op::Mul && k == t->width) ||
              (scale->op == vir::Op::Shl && k < 4 && (1ull << k) == t->width)))
            return false;
        index = scale->a;
        used++;
    }
    if (!table_index(f, t, index))
        return false;
    if (table_in_block(f, t->body, index))
        used++;
    if (used != bb->insn_count)
        return false;

    /* the latch: the target that goes back to h */
    uint32_t lt = vir::block_terminator(f, bbr->b);

    t->goes_on_if_true = bbr->b != h && lt && f->insns[lt].op == vir::Op::Br &&
                         f->insns[lt].a == h &&
                         f->blocks[bbr->b].predecessor_count == 1;
    t->latch = bbr->c;
    if (t->goes_on_if_true)
        t->latch = bbr->b;
    const vir::Block *lb = &f->blocks[t->latch];

    lt = vir::block_terminator(f, t->latch);
    if (t->latch == h || t->latch == t->body || lb->predecessor_count != 1 ||
        lb->parameter_count || lb->insn_count != 2 || !lt ||
        f->insns[lt].op != vir::Op::Br || f->insns[lt].a != h ||
        f->extra[f->insns[lt].c] != lb->first ||
        !table_plain_block(f, t->latch))
        return false;
    const vir::Insn *step = &f->insns[lb->first];

    if (step->op != vir::Op::Add || step->a != t->index ||
        !table_constant(f, step->b, &k) || k != 1)
        return false;
    if (table_in_block(f, h, value) || table_in_block(f, t->body, value) ||
        table_in_block(f, t->latch, value))
        return false;

    /* the block that enters, with a constant below N */
    uint32_t p0 = f->extra[hb->predecessor_first],
             p1 = f->extra[hb->predecessor_first + 1];

    if (p0 == t->latch) {
        t->pre = p1;
    } else if (p1 == t->latch) {
        t->pre = p0;
    } else {
        return false;
    }
    uint32_t pt = vir::block_terminator(f, t->pre);

    if (t->pre == h || t->pre == t->body || t->pre == t->latch || !pt ||
        f->insns[pt].op != vir::Op::Br || f->insns[pt].a != h ||
        (f->blocks[t->pre].flags & vir::VirBlockFlagLpad) ||
        !table_constant(f, f->extra[f->insns[pt].c], &t->first))
        return false;
    if (bound > INT32_MAX || t->first >= bound)
        return false;
    t->count = bound - t->first;
    if (t->count < TABLE_LEAST || t->count > TABLE_MOST)
        return false;

    /* the elements, in the order the comparison needs */
    const vir::Insn *symbol = &f->insns[t->symbol];
    auto addend = static_cast<int64_t>(symbol->b |
                                       static_cast<uint64_t>(symbol->c) << 32);
    std::array<uint64_t, TABLE_MOST> elements;
    bool rising = false, is_signed = false;

    if (!table_order(vir::int_condition(test), test->a == t->load,
                     !t->goes_on_if_true, &rising, &is_signed))
        return false;
    if (addend < 0 || addend % t->width ||
        !host->constant_integers(host->host, symbol->a,
                                 static_cast<uint64_t>(addend) / t->width +
                                     t->first,
                                 t->count, t->width, elements.data()))
        return false;
    /* as the icmp sees them: extended by the load to its type, then as signed or unsigned
       numbers of that type (the sign bit flipped puts signed ones in unsigned order) */
    uint32_t bits = 8 * t->width, type_bits = 64;
    uint64_t previous = 0;

    if (load->type == vir::Type::I32)
        type_bits = 32;
    for (uint64_t j = 0; j < t->count; j++) {
        uint64_t e = elements[j];

        if ((load->flags & vir::VirInsnFlagMs) && bits < 64 &&
            (e >> (bits - 1) & 1))
            e |= ~0ull << bits;
        if (type_bits == 32)
            e &= 0xffffffffu;
        if (is_signed)
            e ^= 1ull << (type_bits - 1);
        if (j && ((rising && e < previous) || (!rising && e > previous)))
            return false;
        previous = e;
    }
    return true;
}

void table_apply(vir::Editor &ed, vir::Function *f, const Table *t)
{
    auto i64 = vir::Type::I64;
    auto insn = [&](vir::Op op, vir::Type type, uint32_t a, uint32_t b,
                    uint32_t c) {
        return ed.insert(
            vir::Insn{.op = op, .type = type, .flags = 0, .a = a, .b = b, .c = c},
            t->load);
    };
    auto constant = [&](uint64_t k) {
        return insn(vir::Op::Iconst, i64, 0, static_cast<uint32_t>(k),
                    static_cast<uint32_t>(k >> 32));
    };
    uint32_t pre_first = f->blocks[t->pre].first,
             pre_t = vir::block_terminator(f, t->pre),
             latch_first = f->blocks[t->latch].first;
    vir::Insn enter = f->insns[pre_t], load = f->insns[t->load],
              test = f->insns[t->test];

    /* the entering block computes the index */
    ed.block_restart(t->pre);
    for (uint32_t v = pre_first; v < pre_t; v++)
        ed.copy(v);
    uint32_t base = constant(t->first);
    /* base + more when the loop goes on at element base + probe, else base */
    auto step = [&](uint64_t probe, uint64_t more) {
        uint32_t at = base;

        if (probe)
            at = insn(vir::Op::Add, i64, base, constant(probe), 0);
        if (t->width != 1)
            at = insn(vir::Op::Mul, i64, at, constant(t->width), 0);
        vir::Insn element = load, compare = test;

        element.a = insn(vir::Op::Ptradd, vir::Type::Ptr, t->symbol, at, 0);
        uint32_t loaded = ed.insert(element, t->load);

        if (compare.a == t->load) {
            compare.a = loaded;
        } else {
            compare.b = loaded;
        }
        uint32_t holds = ed.insert(compare, t->test),
                 further = insn(vir::Op::Add, i64, base, constant(more), 0);

        if (t->goes_on_if_true) {
            base = insn(vir::Op::Select, i64, holds, further, base);
        } else {
            base = insn(vir::Op::Select, i64, holds, base, further);
        }
    };

    for (uint64_t length = t->count; length > 1;) {
        uint64_t half = length / 2;

        step(half - 1, half);
        length -= half;
    }
    step(0, 1);
    if (f->insns[t->index].type == vir::Type::I32)
        base = insn(vir::Op::Trunc, vir::Type::I32, base, 0, 0);
    uint32_t list = vir::extra_add(f, &base, 1);

    if (!list)
        ed.failed = true;
    ed.insert(vir::Insn{.op = vir::Op::Br,
                        .type = vir::Type::Void,
                        .flags = enter.flags,
                        .a = t->header,
                        .b = 0,
                        .c = list},
              pre_t);

    /* the loop ends in the round it is entered at */
    ed.block_restart(t->latch);
    ed.copy(latch_first);
    ed.insert(vir::Insn{.op = vir::Op::Trap,
                        .type = vir::Type::Void,
                        .flags = 0,
                        .a = 0,
                        .b = 0,
                        .c = 0},
              latch_first);
}

} // namespace

bool sorted_table_run(vir::Function *f, vir::PassContext *ctx)
{
    std::array<Table, TABLE_EDITS> loops;
    uint32_t n = 0;

    if (!ctx->simplify_host || !ctx->simplify_host->constant_integers ||
        !vir::cfg_build(f))
        return false;
    for (uint32_t h = 1; h < f->block_count && n < loops.size(); h++)
        if (table_loop(f, ctx, h, &loops[n]))
            n++;
    if (!n)
        return false;
    vir::Editor ed(f);

    for (uint32_t k = 0; k < n; k++) {
        /* one edit a block: a latch that enters another loop, or a block that enters two,
           waits for another run */
        bool shared = false;

        for (uint32_t j = 0; j < k; j++)
            shared = shared || loops[j].pre == loops[k].pre ||
                     loops[j].latch == loops[k].pre ||
                     loops[j].pre == loops[k].latch;
        if (!shared)
            table_apply(ed, f, &loops[k]);
    }
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
