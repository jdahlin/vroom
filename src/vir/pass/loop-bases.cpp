/*
 * loop-bases: what does not change in a loop's index belongs to the address's base.
 *
 *     P: br h                                P: y = ext.4s x;  z = mul y, 4;  b1 = ptradd b, z
 *     h: ...                                    br h
 *        s = add i, x nsw                    h: ...
 *        e = ext.4s s;  k = mul e, 4    =>      e1 = ext.4s i;  k1 = mul e1, 4
 *        p = ptradd b, k                        p1 = ptradd b1, k1
 *
 * (`w[pad + i] * c[i]`, the kernel of a blur.)  The index left is the counter alone, which
 * induction-offsets makes a counter of 64 bits or of bytes.  b and x come from outside the loop,
 * an innermost one without calls (the new base holds a register round it); a 32-bit sum is nsw, so
 * that its extension is the sum of the extensions.  s may be i - x as well.  With a constant x the
 * base stays and p1 gets the displacement: p1 = ptradd (ptradd b, k1), 4 * x.  An index of several such
 * terms loses one a round, TERMS_MAX at most.
 *
 * At most BASES_MAX new bases to a loop that take one more register, as those do whose x something
 * else reads too; two accesses of one base, x and scale share it.  (Misc/himenobmtxpa's stencil has 34
 * accesses with a sum each, which are in memory as the bases are then.)
 */
#include <algorithm>
#include <array>
#include "common/scoped-cleanup.h"

#include "../vir-internal.h"
#include "natural-loop.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t BASES_MAX = 4;
constexpr uint32_t ACCESSES_MAX = 64;
constexpr uint32_t TERMS_MAX = 3;
constexpr uint16_t SignedWord = 2 | vir::VirInsnFlagMs;

/* p = ptradd base, (index + fixed) * scale */
struct Access {
    uint32_t address = 0, base = 0;
    uint32_t block = 0, preheader = 0;
    uint32_t index = 0, fixed = 0;
    int64_t scale = 1;     /* negative: ... (index - fixed) */
    int64_t step = 1;      /* the index's own scale: |scale| */
    bool narrow = false;   /* 32-bit index and fixed, sign-extended */
    bool constant = false; /* fixed is `offset` */
    int64_t offset = 0;
    uint32_t made = 0;    /* the new base, in the preheader */
    uint32_t indexed = 0; /* with a constant: the address in front of it */
};

struct Accesses {
    std::array<Access, ACCESSES_MAX> list = {};
    uint32_t count = 0;
};

bool integer_of(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Iconst)
        return false;
    *k = static_cast<int64_t>(static_cast<uint64_t>(in.b) |
                              static_cast<uint64_t>(in.c) << 32);
    if (in.type == vir::Type::I32)
        *k = static_cast<int32_t>(in.b);
    return true;
}

/* the block that holds value v (the blocks are in the order of their values) */
uint32_t holder(const vir::Function *f, uint32_t v)
{
    uint32_t low = 0, high = f->block_count;

    while (high - low > 1) {
        const uint32_t middle = low + (high - low) / 2;

        if (f->blocks[middle].first <= v)
            low = middle;
        else
            high = middle;
    }
    return low;
}

bool is_outside(const LoopFinder &finder, uint32_t v)
{
    return v < finder.f->constant_count ||
           finder.in_loop[holder(finder.f, v)] != finder.stamp;
}

/* everything that reads v, the scaled index of address p, is an address like it in p's block:
   `y[k + i] += a * x[k + i]`, whose two arrays each get a base, and v goes */
bool read_by_addresses(const LoopFinder &finder, const uint8_t *uses,
                       uint32_t v, uint32_t p)
{
    const vir::Function *f = finder.f;
    const vir::Block &k = f->blocks[holder(f, p)];
    uint32_t left = uses[v];

    for (uint32_t w = std::max(v + 1, k.first);
         left && w < k.first + k.insn_count; w++)
        if (f->insns[w].op == vir::Op::Ptradd && f->insns[w].b == v &&
            is_outside(finder, f->insns[w].a))
            left--;
    return !left;
}

/* ptradd p of the loop as an access; false when no part of its index is fixed */
bool access_of(const LoopFinder &finder, const uint8_t *uses, uint32_t p,
               Access *access)
{
    const vir::Function *f = finder.f;
    uint32_t v = f->insns[p].b;
    int64_t k = 0;

    *access = {.address = p, .base = f->insns[p].a};
    if ((f->insns[v].op == vir::Op::Mul || f->insns[v].op == vir::Op::Shl) &&
        integer_of(f, f->insns[v].b, &k)) {
        if (k <= 0 || k > INT32_MAX ||
            (f->insns[v].op == vir::Op::Shl && k > 30) ||
            (uses[v] != 1 && !read_by_addresses(finder, uses, v, p)))
            return false;
        access->step = k;
        if (f->insns[v].op == vir::Op::Shl)
            access->step = int64_t{1} << k;
        v = f->insns[v].a;
    }
    if (f->insns[v].op == vir::Op::Ext) {
        if ((f->insns[v].flags & 7) != SignedWord ||
            f->insns[f->insns[v].a].type != vir::Type::I32)
            return false;
        access->narrow = true;
        v = f->insns[v].a;
    }
    const vir::Insn &sum = f->insns[v];
    if ((sum.op != vir::Op::Add && sum.op != vir::Op::Sub) || uses[v] != 1 ||
        is_outside(finder, v) ||
        (access->narrow && !(sum.flags & vir::VirInsnFlagNsw)))
        return false;
    access->index = sum.a;
    access->fixed = sum.b;
    if (sum.op == vir::Op::Add && is_outside(finder, sum.a)) {
        access->index = sum.b;
        access->fixed = sum.a;
    }
    if (is_outside(finder, access->index) || !is_outside(finder, access->fixed))
        return false;
    access->scale = access->step;
    if (sum.op == vir::Op::Sub)
        access->scale = -access->step;
    if (integer_of(f, access->fixed, &access->offset)) {
        access->constant = true;
        access->offset *= access->scale;
        /* (address-offsets has the 64-bit ones) */
        return access->narrow &&
               access->offset == static_cast<int32_t>(access->offset);
    }
    return is_outside(finder, access->base);
}

bool same_base(const Access &a, const Access &b)
{
    return !a.constant && !b.constant && a.base == b.base &&
           a.fixed == b.fixed && a.scale == b.scale && a.narrow == b.narrow &&
           a.preheader == b.preheader;
}

/* leaves out the loop's accesses, from `first` on, whose new bases are too many: a base takes a
   register, but where nothing else reads x it takes that one's */
void bases_limit(const uint8_t *uses, uint32_t first, Accesses *accesses)
{
    uint32_t kept = first, bases = 0;

    for (uint32_t i = first; i < accesses->count; i++) {
        const Access access = accesses->list[i];
        bool shared = false;
        uint32_t readers = 0;

        for (uint32_t j = first; j < kept; j++)
            shared = shared || same_base(accesses->list[j], access);
        for (uint32_t j = i; j < accesses->count; j++)
            readers += same_base(accesses->list[j], access);
        if (!shared && !access.constant && uses[access.fixed] != readers &&
            bases++ >= BASES_MAX)
            continue;
        accesses->list[kept++] = access;
    }
    accesses->count = kept;
}

/* the accesses of the loop in the finder's queue */
void collect(const LoopFinder &finder, const uint8_t *uses, uint32_t blocks,
             uint32_t preheader, Accesses *accesses)
{
    const vir::Function *f = finder.f;
    const uint32_t first = accesses->count;

    for (uint32_t i = 0; i < blocks; i++) {
        const vir::Block &k = f->blocks[finder.queue[i]];

        for (uint32_t v = k.first + k.parameter_count;
             v < k.first + k.insn_count; v++) {
            Access access;

            if (accesses->count == ACCESSES_MAX)
                break;
            if (f->insns[v].op != vir::Op::Ptradd ||
                !access_of(finder, uses, v, &access))
                continue;
            access.block = finder.queue[i];
            access.preheader = preheader;
            accesses->list[accesses->count++] = access;
        }
    }
    bases_limit(uses, first, accesses);
}

uint32_t constant(vir::Editor &ed, int64_t k, uint32_t at)
{
    return ed.insert(
        {.op = vir::Op::Iconst,
         .type = vir::Type::I64,
         .b = static_cast<uint32_t>(k),
         .c = static_cast<uint32_t>(static_cast<uint64_t>(k) >> 32)},
        at);
}

/* v * scale in 64 bits, at the end of the open block */
uint32_t scaled(vir::Editor &ed, const Access &access, uint32_t v,
                int64_t scale)
{
    const uint32_t at = access.address;

    if (access.narrow)
        v = ed.insert({.op = vir::Op::Ext,
                       .type = vir::Type::I64,
                       .flags = SignedWord,
                       .a = v},
                      at);
    if (scale == 1)
        return v;
    return ed.insert({.op = vir::Op::Mul,
                      .type = vir::Type::I64,
                      .a = v,
                      .b = constant(ed, scale, at)},
                     at);
}

uint32_t pointer_sum(vir::Editor &ed, uint32_t base, uint32_t offset,
                     uint32_t at)
{
    return ed.insert(
        {.op = vir::Op::Ptradd, .type = vir::Type::Ptr, .a = base, .b = offset},
        at);
}

/* the new bases of preheader p, before its br */
void bases_make(vir::Editor &ed, uint32_t p, Accesses *accesses)
{
    const vir::Block k = ed.f->blocks[p];
    const uint32_t t = vir::block_terminator(ed.f, p);

    ed.block_restart(p);
    for (uint32_t v = k.first; v < t; v++)
        ed.copy(v);
    for (uint32_t i = 0; i < accesses->count; i++) {
        Access &access = accesses->list[i];

        if (access.preheader != p || access.constant)
            continue;
        for (uint32_t j = 0; j < i; j++)
            if (same_base(accesses->list[j], access))
                access.made = accesses->list[j].made;
        if (!access.made)
            access.made = pointer_sum(
                ed, access.base, scaled(ed, access, access.fixed, access.scale),
                access.address);
    }
    ed.copy(t);
}

/* the address of `access`, at the end of the open block */
uint32_t address_make(vir::Editor &ed, Access &access)
{
    const uint32_t index = scaled(ed, access, access.index, access.step);

    if (!access.constant)
        return pointer_sum(ed, access.made, index, access.address);
    access.indexed = pointer_sum(ed, access.base, index, access.address);
    return pointer_sum(ed, access.indexed,
                       constant(ed, access.offset, access.address),
                       access.address);
}

/* v, a field of an element that has its displacement now, as one displacement from the element's
   index (`a[i + 1].y`); 0: v is something else */
uint32_t field_make(vir::Editor &ed, const Accesses &accesses, uint32_t v)
{
    const vir::Insn in = ed.f->insns[v];
    int64_t k = 0;

    if (in.op != vir::Op::Ptradd || !integer_of(ed.f, in.b, &k))
        return 0;
    for (uint32_t i = 0; i < accesses.count; i++) {
        const Access &access = accesses.list[i];

        if (access.address == in.a && access.indexed &&
            k == static_cast<int32_t>(k) &&
            k + access.offset == static_cast<int32_t>(k + access.offset))
            return pointer_sum(ed, access.indexed,
                               constant(ed, k + access.offset, v), v);
    }
    return 0;
}

/* one term taken out of each index; whether there was one */
bool bases_round(vir::Function *f, vir::PassContext *ctx)
{
    thread_local Accesses accesses;

    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    vir::Context *x = vir::context_get();
    LoopFinder finder = {
        .f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
    const uint32_t blocks = f->block_count;
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));
    bool counted = false;

    if (!uses)
        return false;
    accesses.count = 0;
    for (uint32_t b = 0; b < blocks; b++)
        finder.in_loop[b] = 0;
    for (uint32_t h = blocks; h-- > 1;) {
        uint32_t preheader = 0;

        if (f->blocks[h].predecessor_count != 2)
            continue;
        const uint32_t count = finder.find(h, &preheader);
        if (!count || !loop_is_innermost(finder, h, count) ||
            !loop_is_plain(f, finder, count))
            continue;
        if (!counted) {
            vir::uses_count(f, uses.get());
            counted = true;
        }
        collect(finder, uses.get(), count, preheader, &accesses);
    }
    if (!accesses.count)
        return false;

    uint32_t *rebuilt = x->bs[8];
    for (uint32_t b = 0; b < blocks; b++)
        rebuilt[b] = 0;
    for (uint32_t i = 0; i < accesses.count; i++)
        rebuilt[accesses.list[i].block] = 1;
    vir::Editor ed(f);
    /* (the preheaders first: the loops' blocks read what they make) */
    for (uint32_t i = 0; i < accesses.count; i++) {
        const Access &access = accesses.list[i];

        if (!access.constant && !access.made)
            bases_make(ed, access.preheader, &accesses);
    }
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block k = f->blocks[b];

        if (!rebuilt[b])
            continue;
        ed.block_restart(b);
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            Access *access = nullptr;

            for (uint32_t i = 0; i < accesses.count; i++)
                if (accesses.list[i].address == v)
                    access = &accesses.list[i];
            if (access) {
                ed.replace(v, address_make(ed, *access));
                continue;
            }
            const uint32_t field = field_make(ed, accesses, v);
            if (field)
                ed.replace(v, field);
            else
                ed.copy(v);
        }
    }
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace

bool loop_bases_run(vir::Function *f, vir::PassContext *ctx)
{
    bool changed = false;

    /* (`a[k - i + 1]`: the 1, then the i) */
    for (uint32_t round = 0; round < TERMS_MAX && bases_round(f, ctx); round++)
        changed = true;
    return changed;
}

} // namespace vir
