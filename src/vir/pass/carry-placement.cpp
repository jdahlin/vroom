/*
 * carry-placement (doc/PLAN-vir-passes.md, the port of codegen/vir/carry-placement.cpp): the
 * compare that asks whether an unsigned addition wrapped, or an unsigned subtraction borrowed,
 * moves to right behind that addition or subtraction.
 *
 *     s = add x, y                 s = add x, y
 *     t = add s, c                 k = icmp ult s, x     ; the carry of s
 *     k = icmp ult s, x       =>   t = add s, c
 *     l = icmp ult t, s            l = icmp ult t, s     ; the carry of t
 *
 * The lowerings read such a compare from the flags of the instruction in front of it (adds and
 * cset on arm64, add and setb on x86-64: arch/<cpu>/vir), which takes the two to be neighbours.
 * A multi-word addition written in C, and the C bodies of __builtin_addc and __builtin_subc
 * (frontend/cplusplus/c/builtin-body.cpp), compute the sums first and the carries after.
 *
 * The carry of s = add x, y is `s <u x` or `s <u y` (and the same turned around or negated);
 * the borrow of d = sub x, y is `x <u y` (vir::carry_compare_kind, which the lowerings use too).
 * Moving the compare up is always possible: it reads the addition and one of its operands, or
 * the subtraction's two operands, and has no effect.  It stays where it is when the instruction
 * behind it already reads it from the flags (a branch, a select, the and/or of a chain of
 * compares): moving it would trade one fusion for another.  The search looks at most
 * CARRY_WINDOW instructions behind the addition.
 *
 * As on the pre-IR, a block's instructions but its parameters and terminator are walked as a
 * list (f->scratch: the next of each, 0 at the end) and a compare is unlinked and linked in
 * behind its addition; a block whose list changed is rebuilt in that order on the editing layer
 * (vir/edit.h).  -fno-carry-flags turns the row off, and the lowerings then compare.
 */
#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr int CARRY_WINDOW = 8;

/* the instruction after q in the list reads q as its condition (the terminator after the last) */
bool carry_compare_feeds_next(const vir::Function *f, const uint32_t *next,
                              uint32_t q, uint32_t terminator)
{
    uint32_t n = next[q];

    if (!n)
        n = terminator;
    if (!n)
        return false;
    const vir::Insn *in = &f->insns[n];
    switch (in->op) {
    case vir::Op::Brif:
    case vir::Op::Select:
        return in->a == q;
    case vir::Op::And:
    case vir::Op::Or:
        /* (condition-merge's chains: icmp, icmp, and/or ...) */
        return in->type == vir::Type::I32 && in->b == q &&
               f->insns[in->a].op == vir::Op::Icmp;
    default:
        return false;
    }
}

/* q, an icmp, is the carry of the addition p or the borrow of the subtraction p */
bool carry_compare_is_carry_of(const vir::Function *f, uint32_t q, uint32_t p)
{
    const vir::Insn *k = &f->insns[q], *m = &f->insns[p];

    return vir::carry_compare_kind(m->op, p, m->a, m->b, k->flags & 15, k->a,
                                   k->b) != vir::Carry::None;
}

/* b's list walked as the pre-IR walks it; whether a compare moved.  *head is the list's first
   (it never changes: a compare moves only to behind an addition) */
bool carry_block_place(const vir::Function *f, uint32_t b, uint32_t *next,
                       uint32_t *head)
{
    const vir::Block *k = &f->blocks[b];
    uint32_t first = k->first + k->parameter_count,
             end = k->first + k->insn_count,
             terminator = vir::block_terminator(f, b);
    bool moved = false;

    if (terminator)
        end = terminator;
    *head = 0;
    if (first == end)
        return false;
    *head = first;
    for (uint32_t i = first; i < end; i++) {
        if (i + 1 < end) {
            next[i] = i + 1;
        } else {
            next[i] = 0;
        }
    }
    for (uint32_t p = *head; p; p = next[p]) {
        const vir::Insn *m = &f->insns[p];
        uint32_t prev = p, q = next[p];

        if ((m->op != vir::Op::Add && m->op != vir::Op::Sub) ||
            (m->type != vir::Type::I32 && m->type != vir::Type::I64))
            continue;
        for (int n = 0; q && n < CARRY_WINDOW; n++, prev = q, q = next[q]) {
            if (f->insns[q].op != vir::Op::Icmp ||
                !carry_compare_is_carry_of(f, q, p))
                continue;
            if (prev != p &&
                !carry_compare_feeds_next(f, next, q, terminator)) {
                /* out of its place, in behind p */
                next[prev] = next[q];
                next[q] = next[p];
                next[p] = q;
                moved = true;
            }
            break;
        }
    }
    return moved;
}

} // namespace

bool carry_placement_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *next = f->scratch;
    bool any = false;

    /* every block's list at once (each block's values are its own); a block whose list changed
       is marked in its terminator's word, which no list uses */
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t head = 0, last = vir::block_terminator(f, b);
        bool moved = carry_block_place(f, b, next, &head);

        if (last)
            next[last] = moved;
        any = any || moved;
    }
    if (!any)
        return false;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 last = vir::block_terminator(f, b);

        if (!last || !next[last])
            continue;
        ed.block_restart(b);
        for (uint32_t i = first; i < first + np; i++)
            ed.copy(i);
        if (first + np < last)
            for (uint32_t q = first + np; q; q = next[q])
                ed.copy(q);
        ed.copy(last);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
