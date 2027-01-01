/*
 * increment-sink (doc/PLAN-vir-passes.md, a pass of the pre-IR pipeline's successor): an addition of
 * a constant to a value moves behind the last use of that value in its block, when nothing reads
 * the sum before.
 *
 *     f1 = ptradd f, 3             x = load f
 *     x = load f            =>     y = load f+1 (folded)
 *     y = load f+1 (folded)        f1 = ptradd f, 3
 *     br loop(f1)                  br loop(f1)
 *
 * The walker makes a post-increment's new value before the access that reads the old one
 * (zlib's inflate_fast: `*out++ = *from++` three times a round), so the old value and the sum
 * are both live and need two registers.  Behind the old value's last use, the sum can take its
 * register (one add on x86-64 instead of an lea and a copy), and a loop's back edge carries no
 * copies, which also leaves it without a block of its own and a jump.
 *
 * Only add, sub and ptradd of a constant, and only within the block: the value moves later,
 * never past a use of itself, and has no effect.  Two refinements, both for the lowerings:
 *  - an address the next instruction alone reads (a ptradd, or the index * 2, 4 or 8 of one) stays
 *    in front of that reader, so the two remain neighbours and the lowering folds the address, which
 *    reads the base where the access is: `digits[n++] = x`;
 *  - behind an integer compare of a (not volatile) load, which the sum would otherwise stand
 *    between: the lowering folds the load into the compare as its memory operand.
 * Several sums that move behind one instruction keep their order.  -fno-sink-increments leaves the
 * pass out.
 *
 * Scratch: the context's auxiliary array holds, per value, the positions in the block being
 * looked at of its first and last use (16 bits each, 0: not used there; positions count the
 * block's instructions from 1, its terminator's uses at the position after the last one) and is
 * cleared again behind each block; f->scratch holds per instruction either the last of the sums
 * moved behind it (they make a ring, the first after the last), or, for a sum that moves,
 * SINK_MOVED and the next one behind the same instruction.  A block longer than SINK_BLOCK_MAX instructions is left alone.  The blocks whose order
 * changes are rebuilt on the editing layer (vir/edit.h).
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t SINK_MOVED = 0x80000000u, SINK_BLOCK_MAX = 0xfff0u;

/* per value: first use in the low half, last in the high half (positions from 1) */
uint32_t sink_first(uint32_t u)
{
    return u & 0xffffu;
}
uint32_t sink_last(uint32_t u)
{
    return u >> 16;
}

/* p adds a constant to a value (add, sub, ptradd): that value */
bool sink_increment_base(const vir::Function *f, uint32_t p, uint32_t *base)
{
    const vir::Insn *in = &f->insns[p];

    if ((in->op != vir::Op::Ptradd && in->op != vir::Op::Add &&
         in->op != vir::Op::Sub) ||
        (in->type != vir::Type::I32 && in->type != vir::Type::I64 &&
         in->type != vir::Type::Ptr) ||
        in->b >= f->constant_count || f->insns[in->b].op != vir::Op::Iconst)
        return false;
    *base = in->a;
    return true;
}

/* q is a part of an address that an access may have as its operand */
bool sink_is_address(const vir::Function *f, uint32_t q)
{
    const vir::Insn &in = f->insns[q];

    if (in.op == vir::Op::Ptradd)
        return true;
    if ((in.op != vir::Op::Mul && in.op != vir::Op::Shl) ||
        in.type != vir::Type::I64 || in.b >= f->constant_count ||
        f->insns[in.b].op != vir::Op::Iconst || f->insns[in.b].c)
        return false;
    const uint32_t k = f->insns[in.b].b;
    return in.op == vir::Op::Shl ? k >= 1 && k <= 3
                                 : k == 2 || k == 4 || k == 8;
}

/* q is an integer compare of a load (and not of the increment p), not volatile */
bool sink_before_compare(const vir::Function *f, uint32_t q, uint32_t p)
{
    const vir::Insn *cmp = &f->insns[q];

    if (cmp->op != vir::Op::Icmp || cmp->a == p || cmp->b == p)
        return false;
    for (uint32_t x : {cmp->a, cmp->b})
        if (f->insns[x].op == vir::Op::Load &&
            !(f->insns[x].flags & vir::VirInsnFlagVol))
            return true;
    return false;
}

/* the uses of the block's instructions [s, t] (t the terminator), into use[] */
void sink_uses_record(vir::Function *f, uint32_t *use, uint32_t s, uint32_t t)
{
    for (uint32_t i = s; i <= t; i++) {
        const uint32_t *o = nullptr;
        uint32_t pos = i - s + 1;

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        while ((o = vir::operand_iterator_next(&it))) {
            if (*o >= f->insn_count)
                continue;
            if (!use[*o]) {
                use[*o] = pos | pos << 16;
            } else {
                use[*o] = (use[*o] & 0xffffu) | pos << 16;
            }
        }
    }
}

void sink_uses_clear(vir::Function *f, uint32_t *use, uint32_t s, uint32_t t)
{
    for (uint32_t i = s; i <= t; i++) {
        const uint32_t *o = nullptr;

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        while ((o = vir::operand_iterator_next(&it)))
            if (*o < f->insn_count)
                use[*o] = 0;
    }
}

/* block b: its increments attached behind their bases' last uses in link[]; whether any */
bool sink_block(vir::Function *f, uint32_t b, uint32_t *use, uint32_t *link)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t s = k->first + k->parameter_count, t = vir::block_terminator(f, b),
             moved = 0;

    if (!t || t < s || t - s < 2 || t - s > SINK_BLOCK_MAX)
        return false;
    uint32_t n = t - s; /* the body's instructions, positions 1 .. n */
    bool candidate = false;

    for (uint32_t p = s; p < t && !candidate; p++) {
        uint32_t x = 0;

        candidate = sink_increment_base(f, p, &x);
    }
    if (!candidate)
        return false;
    sink_uses_record(f, use, s, t);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p = s + i, x = 0;

        if (!sink_increment_base(f, p, &x) || !use[x])
            continue;
        uint32_t last = sink_last(use[x]);
        bool read = use[p] != 0;
        uint32_t first_read = sink_first(use[p]);

        if (last <= i + 1 || last > n)
            continue;
        if (read && first_read <= last)
            continue; /* read before the base's last use */
        if (link[p])
            continue; /* others follow it */
        uint32_t at = last, target = s + at - 1;

        if (link[target] & SINK_MOVED)
            continue; /* the base's last use moved itself: a follower has none */
        /* an address the next instruction alone reads: behind that one */
        while (at < n && sink_is_address(f, target) && use[target] &&
               sink_first(use[target]) == at + 1 &&
               sink_last(use[target]) == at + 1 &&
               !(link[s + at] & SINK_MOVED) &&
               !(read && first_read <= at + 1)) {
            target = s + at;
            at++;
        }
        /* a call's projections stay right behind it: behind the last one */
        uint32_t end = target;
        while (end + 1 < t && f->insns[end + 1].op == vir::Op::Proj)
            end++;
        if (end != target) {
            if (read && first_read <= end - s + 1)
                continue;
            target = end;
            at = end - s + 1;
        }
        /* behind a compare of a load that the sum would stand between */
        uint32_t j = at;
        while (j < n && (link[s + j] & SINK_MOVED))
            j++;
        if (j < n && sink_before_compare(f, s + j, p) &&
            !(read && first_read <= j + 1))
            target = s + j;
        /* behind target, after the ones already there */
        if (!link[target]) {
            link[p] = SINK_MOVED | p; /* a ring of one */
        } else {
            uint32_t tail = link[target];

            link[p] = link[tail]; /* the head follows the new tail */
            link[tail] = SINK_MOVED | p;
        }
        link[target] =
            p; /* the tail: the sums behind target make a ring, the head after it */
        moved++;
    }
    sink_uses_clear(f, use, s, t);
    return moved != 0;
}

} // namespace

bool increment_sink_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *use = vir::context_get()->auxiliary, *link = f->scratch;
    bool any = false;

    for (uint32_t v = 0; v < f->insn_count; v++)
        use[v] = link[v] = 0;
    /* a block whose order changes is marked in its terminator's word, which nothing else uses */
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t t = vir::block_terminator(f, b);

        if (t && sink_block(f, b, use, link)) {
            link[t] = 1;
            any = true;
        }
    }
    if (!any)
        return false;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);

        if (!t || !link[t])
            continue;
        ed.block_restart(b);
        for (uint32_t i = first; i < first + np; i++)
            ed.copy(i);
        for (uint32_t i = first + np; i < t; i++) {
            if (link[i] & SINK_MOVED)
                continue;
            ed.copy(i);
            uint32_t tail = link[i], z = tail;

            while (z) {
                z = link[z] & ~SINK_MOVED;
                ed.copy(z);
                if (z == tail)
                    break;
            }
        }
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
