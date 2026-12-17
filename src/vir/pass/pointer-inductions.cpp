/*
 * pointer-inductions: the pointers a loop advances by a constant each round are made from its
 * counter, so the counter is the loop's one induction (clang's induction variable
 * simplification and loop strength reduction do the same).
 *
 *     b1(i:i32, p:ptr, q:ptr):                 b1(i:i32, p:ptr, q:ptr):
 *       ...                                      pp = ptradd P0, (ext.4s i) * 4   (p and q
 *       x = load p; store q, x             =>    qq = ptradd Q0, (ext.4s i) * 4    are gone)
 *       p1 = ptradd p, 4; q1 = ptradd q, 4       x = load pp; store qq, x
 *       i1 = add i, 1; br b1(i1, p1, q1)         i1 = add i, 1; br b1(i1)
 *
 * (C's `*A = *B + *C; A++; B++; C++;` is TSVC's s1351.)  induction-offsets, which runs after, then
 * turns the counter into the byte offset every access reads.
 *
 * The loop: a header h with two predecessors, a preheader P (not dominated by h) and a latch L
 * (dominated by h), both ending in a br to h.  The counter: a parameter i of h, i32 or i64, that
 * is 0 from P and `add i, 1` from L (i32: nsw, so i is the round's number and its signed widening
 * the same).  A pointer: a parameter p whose argument from L is `ptradd p, K`, K a constant.  Its
 * value in round n is the argument from P plus n * K, which every read of p becomes; p then has no
 * reader but its own advance, and dead-params takes it out.  The new values follow the parameters
 * of h; at most PTR_PARAMETERS pointers a loop, PTR_EDITS loops a function.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t PTR_PARAMETERS = 64, PTR_EDITS = 16;

struct Loop {
    uint32_t header = 0, pre = 0, latch = 0, counter = 0;
    uint32_t pointer_count = 0;
    std::array<uint32_t, PTR_PARAMETERS> pointer = {}; /* parameter indices */
};

bool ptr_dominates(const vir::Function *f, uint32_t a, uint32_t b)
{
    const vir::Block *x = &f->blocks[a], *y = &f->blocks[b];

    return x->preorder <= y->preorder && y->preorder <= x->preorder_last;
}

bool ptr_constant(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn *c = &f->insns[v];

    if (v >= f->constant_count || c->op != vir::Op::Iconst)
        return false;
    *k = c->b | static_cast<uint64_t>(c->c) << 32;
    return true;
}

/* argument j of the br that ends block b */
uint32_t ptr_argument(const vir::Function *f, uint32_t b, uint32_t j)
{
    return f->extra[f->insns[vir::block_terminator(f, b)].c + j];
}

/* parameter j of h is the round counter: 0 from pre, add j, 1 from latch */
bool ptr_is_counter(const vir::Function *f, const Loop &loop, uint32_t j)
{
    uint32_t i = f->blocks[loop.header].first + j,
             init = ptr_argument(f, loop.pre, j),
             next = ptr_argument(f, loop.latch, j);
    const vir::Insn *a = &f->insns[next];
    uint64_t k = 0;

    if (f->insns[i].type != vir::Type::I32 &&
        f->insns[i].type != vir::Type::I64)
        return false;
    if (!ptr_constant(f, init, &k) || k)
        return false;
    if (a->op != vir::Op::Add || a->a != i || !ptr_constant(f, a->b, &k) ||
        (k & 0xffffffffu) != 1)
        return false;
    if (f->insns[i].type == vir::Type::I32)
        return a->flags & vir::VirInsnFlagNsw;
    return k == 1;
}

/* parameter j of h is a pointer advanced by a constant from the latch */
bool ptr_is_pointer(const vir::Function *f, const Loop &loop, uint32_t j)
{
    uint32_t p = f->blocks[loop.header].first + j,
             next = ptr_argument(f, loop.latch, j);
    const vir::Insn *a = &f->insns[next];
    uint64_t k = 0;

    return f->insns[p].type == vir::Type::Ptr && a->op == vir::Op::Ptradd &&
           a->a == p && ptr_constant(f, a->b, &k);
}

bool ptr_find(const vir::Function *f, Loop *loop)
{
    for (uint32_t h = 1; h < f->block_count; h++) {
        const vir::Block *hb = &f->blocks[h];

        if (hb->predecessor_count != 2 || !hb->parameter_count ||
            hb->parameter_count > PTR_PARAMETERS ||
            (hb->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr)))
            continue;
        uint32_t p0 = f->extra[hb->predecessor_first],
                 p1 = f->extra[hb->predecessor_first + 1];

        *loop = Loop{};
        loop->header = h;
        if (ptr_dominates(f, h, p0) && !ptr_dominates(f, h, p1)) {
            loop->latch = p0;
            loop->pre = p1;
        } else if (ptr_dominates(f, h, p1) && !ptr_dominates(f, h, p0)) {
            loop->latch = p1;
            loop->pre = p0;
        } else {
            continue;
        }
        uint32_t tp = vir::block_terminator(f, loop->pre),
                 tl = vir::block_terminator(f, loop->latch);

        if (!tp || !tl || f->insns[tp].op != vir::Op::Br ||
            f->insns[tl].op != vir::Op::Br ||
            (f->blocks[loop->pre].flags & vir::VirBlockFlagLpad))
            continue;
        bool counted = false;

        for (uint32_t j = 0; j < hb->parameter_count; j++) {
            if (!counted && ptr_is_counter(f, *loop, j)) {
                counted = true;
                loop->counter = j;
            } else if (ptr_is_pointer(f, *loop, j)) {
                loop->pointer[loop->pointer_count++] = j;
            }
        }
        if (counted && loop->pointer_count)
            return true;
    }
    return false;
}

/* block b's copy of the pointers' values: the counter widened, then each pointer's offset and
   address, in front of the block's other instructions (made[k], 0 for one the block does not read) */
bool ptr_reads(vir::Function *f, uint32_t b, uint32_t p)
{
    const vir::Block *k = &f->blocks[b];

    for (uint32_t v = k->first + k->parameter_count;
         v < k->first + k->insn_count; v++) {
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        for (uint32_t *w = vir::operand_iterator_next(&it); w;
             w = vir::operand_iterator_next(&it))
            if (*w == p)
                return true;
    }
    return false;
}

/* pointer q's value in the round whose number is wide (an i64): its start plus wide * step */
uint32_t ptr_make(vir::Editor &ed, const vir::Function *f, const Loop &loop,
                  uint32_t q, uint32_t wide, uint32_t next)
{
    uint64_t step = 0;
    uint32_t offset = wide;

    ptr_constant(f, f->insns[next].b, &step);
    if (step != 1) {
        uint32_t scale =
            ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                .type = vir::Type::I64,
                                .b = static_cast<uint32_t>(step),
                                .c = static_cast<uint32_t>(step >> 32)},
                      wide);

        offset = ed.insert(vir::Insn{.op = vir::Op::Mul,
                                     .type = vir::Type::I64,
                                     .a = wide,
                                     .b = scale},
                           wide);
    }
    return ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                               .type = vir::Type::Ptr,
                               .a = ptr_argument(f, loop.pre, loop.pointer[q]),
                               .b = offset},
                     wide);
}

bool ptr_apply(vir::Function *f, vir::PassContext *ctx, const Loop &loop)
{
    uint32_t h = loop.header, i = f->blocks[h].first + loop.counter;
    bool narrow = f->insns[i].type == vir::Type::I32;
    const vir::Block *hb = &f->blocks[h];
    std::array<uint32_t, PTR_PARAMETERS> next = {}, parameter = {};

    for (uint32_t k = 0; k < loop.pointer_count; k++) {
        parameter[k] = hb->first + loop.pointer[k];
        next[k] = ptr_argument(f, loop.latch, loop.pointer[k]);
    }
    vir::Editor ed(f);

    for (uint32_t b = h; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        std::array<uint32_t, PTR_PARAMETERS> made = {};
        bool any = false, widened = false;
        uint32_t wide = i;

        if (!ptr_dominates(f, h, b))
            continue;
        for (uint32_t q = 0; q < loop.pointer_count; q++)
            any = any || ptr_reads(f, b, parameter[q]);
        if (!any)
            continue;
        uint32_t first = k->first, np = k->parameter_count,
                 end = first + k->insn_count;

        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++)
            ed.copy(v);
        for (uint32_t v = first + np; v < end; v++) {
            vir::OperandIterator it = {};

            /* (each pointer's address right before its first reader: one operand for the access) */
            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            for (uint32_t *w = vir::operand_iterator_next(&it); w;
                 w = vir::operand_iterator_next(&it))
                for (uint32_t q = 0; q < loop.pointer_count; q++)
                    if (*w == parameter[q] && !made[q]) {
                        if (!widened) {
                            widened = true;
                            if (narrow)
                                wide =
                                    ed.insert(vir::Insn{.op = vir::Op::Ext,
                                                        .type = vir::Type::I64,
                                                        .flags = 6,
                                                        .a = i},
                                              first);
                        }
                        made[q] = ptr_make(ed, f, loop, q, wide, next[q]);
                    }
            uint32_t c = ed.copy(v);

            vir::operand_iterator_init(&it, f, &f->insns[c], false);
            for (uint32_t *w = vir::operand_iterator_next(&it); w;
                 w = vir::operand_iterator_next(&it))
                for (uint32_t q = 0; q < loop.pointer_count; q++)
                    if (*w == parameter[q] && made[q])
                        *w = made[q];
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool pointer_inductions_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    for (uint32_t e = 0; e < PTR_EDITS; e++) {
        Loop loop = {};

        if (!ptr_find(f, &loop))
            break;
        changed = true;
        if (!ptr_apply(f, ctx, loop))
            return true;
        if (!vir::cfg_build(f) || !vir::dominators_build(f))
            return true;
    }
    return changed;
}

} // namespace vir
