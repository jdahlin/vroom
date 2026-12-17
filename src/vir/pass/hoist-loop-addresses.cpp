/*
 * hoist-loop-addresses (-fhoist-loop-addresses): a pointer addition of an innermost loop whose
 * operands the loop does not change is made once in front of it.
 *
 *     for (j = 0; j <= n; j++) if (p[i][j]) ...      lea (p, i), then (%rcx,%rdx,4) each round
 *
 * Only the addition of a base and an index that is no constant (a constant offset is part of the
 * addressing mode and costs nothing), with the extensions, scalings and additions that make its
 * operands when those are invariant too, at most HOIST_ADDRESS_MAX to a loop, since each holds a
 * register.  They are pure, so running them where the loop may not run at all changes nothing.
 * The loop is a natural loop with a preheader (natural-loop.h) that has no loop inside it, no
 * call, atomic, barrier or asm, and whose header tests at its top (a `brif`).
 *
 * The preheader is rebuilt on the editing layer (vir/edit.h) with the moved values at its end,
 * and the blocks of the loop that held them without.
 */
#include <array>
#include <utility>

#include "common/scoped-cleanup.h"

#include "../vir-internal.h"
#include "natural-loop.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t HOIST_ADDRESS_MAX = 4, HOIST_ADDRESS_WORK = 128;

struct Move {
    uint32_t insn, pre;
};

struct Work {
    std::array<Move, HOIST_ADDRESS_WORK> moves;
    uint32_t count;
};

/* the block that holds value v (the blocks are in the order of their values) */
uint32_t block_of(const vir::Function *f, uint32_t v)
{
    uint32_t lo = 0, hi = f->block_count;

    while (hi - lo > 1) {
        uint32_t m = lo + (hi - lo) / 2;

        if (f->blocks[m].first <= v)
            lo = m;
        else
            hi = m;
    }
    return lo;
}

/* the instructions that make an address from invariant parts */
bool address_kind(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Ptradd:
        return true;
    case vir::Op::Ext:
    case vir::Op::Mul:
    case vir::Op::Shl:
    case vir::Op::Add:
        return in.type == vir::Type::I64;
    default:
        return false;
    }
}

/* value v does not change in the loop: a constant, or made outside it, or moved already */
bool invariant(const LoopFinder &finder, const Work *work, uint32_t v)
{
    const vir::Function *f = finder.f;

    if (v < f->constant_count)
        return true;
    if (finder.in_loop[block_of(f, v)] != finder.stamp)
        return true;
    for (uint32_t i = 0; i < work->count; i++)
        if (work->moves[i].insn == v)
            return true;
    return false;
}

/* v does not change in the loop, or is an address computation of such values (that collect moves
   out, as far as the limits allow) */
bool invariant_chain(const LoopFinder &finder, const Work *work, uint32_t v,
                     uint32_t depth)
{
    const vir::Function *f = finder.f;

    if (invariant(finder, work, v))
        return true;
    if (!depth || !address_kind(f->insns[v]))
        return false;
    const vir::Insn &in = f->insns[v];

    return invariant_chain(finder, work, in.a, depth - 1) &&
           (in.op == vir::Op::Ext ||
            invariant_chain(finder, work, in.b, depth - 1));
}

/* (p + x) + y with p and y invariant and x not, the inner sum read only here, is (p + y) + x:
   the invariant part is then an addition of its own, which moves out of the loop (a 2-D
   access whose row is the outer counter) */
constexpr uint32_t REASSOCIATE_MAX = 16;

struct Swaps {
    std::array<uint32_t, REASSOCIATE_MAX> insn = {};
    uint32_t count = 0;
};

void reassociate(const LoopFinder &finder, const Work *work,
                 const uint8_t *uses, uint32_t count, Swaps *swaps)
{
    vir::Function *f = finder.f;

    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[finder.queue[i]];

        for (uint32_t q = k->first + k->parameter_count;
             q < vir::block_terminator(f, finder.queue[i]); q++) {
            vir::Insn &in = f->insns[q];

            if (in.op != vir::Op::Ptradd || in.a < f->constant_count ||
                in.b < f->constant_count || invariant(finder, work, q) ||
                !invariant_chain(finder, work, in.b, 3))
                continue;
            vir::Insn &inner = f->insns[in.a];

            if (inner.op != vir::Op::Ptradd || uses[in.a] != 1 ||
                inner.b < f->constant_count ||
                !invariant_chain(finder, work, inner.a, 3) ||
                invariant_chain(finder, work, inner.b, 3))
                continue;
            if (swaps->count == REASSOCIATE_MAX)
                return;
            std::swap(inner.b, in.b);
            swaps->insn[swaps->count++] = q;
        }
    }
}

/* a swap whose inner sum the plan does not move would read a later definition: undone,
   the latest first (a swap may move on what an earlier one swapped in) */
void reassociate_undo(vir::Function *f, const Work *work, uint32_t first,
                      const Swaps &swaps)
{
    for (uint32_t s = swaps.count; s-- > 0;) {
        vir::Insn &in = f->insns[swaps.insn[s]];
        bool moved = false;

        for (uint32_t m = first; m < work->count; m++)
            moved |= work->moves[m].insn == in.a;
        if (!moved)
            std::swap(f->insns[in.a].b, in.b);
    }
}

/* the loop's invariant address additions, with what they need, into W */
void collect(const LoopFinder &finder, uint32_t pre, uint32_t count, Work *work,
             const uint8_t *uses)
{
    vir::Function *f = finder.f;
    uint32_t first = work->count, indexed = 0;
    Swaps swaps;

    reassociate(finder, work, uses, count, &swaps);

    /* (twice: a value that needs another moved first is found after it) */
    for (uint32_t round = 0; round < 3; round++)
        for (uint32_t i = 0; i < count; i++) {
            const vir::Block *k = &f->blocks[finder.queue[i]];

            for (uint32_t q = k->first + k->parameter_count;
                 q < vir::block_terminator(f, finder.queue[i]); q++) {
                const vir::Insn &in = f->insns[q];
                bool moved = false;

                if (!address_kind(in) || !invariant(finder, work, in.a) ||
                    (in.op != vir::Op::Ext && !invariant(finder, work, in.b)))
                    continue;
                for (uint32_t m = first; m < work->count; m++)
                    moved |= work->moves[m].insn == q;
                if (moved || work->count == HOIST_ADDRESS_WORK ||
                    work->count - first == 3 * HOIST_ADDRESS_MAX)
                    continue;
                if (in.op == vir::Op::Ptradd && in.b < f->constant_count)
                    continue; /* (a displacement: free) */
                work->moves[work->count++] = Move{.insn = q, .pre = pre};
            }
        }
    /* only what an addition of a base and an index needs: a chain no such addition reads goes
       back */
    for (uint32_t m = first; m < work->count; m++)
        if (f->insns[work->moves[m].insn].op == vir::Op::Ptradd)
            indexed++;
    if (!indexed || indexed > HOIST_ADDRESS_MAX) {
        work->count = first;
        reassociate_undo(f, work, first, swaps);
        return;
    }
    for (uint32_t m = work->count; m-- > first;) {
        uint32_t q = work->moves[m].insn;
        bool wanted = f->insns[q].op == vir::Op::Ptradd;

        for (uint32_t n = m + 1; n < work->count && !wanted; n++) {
            const vir::Insn &user = f->insns[work->moves[n].insn];

            wanted = user.a == q || user.b == q;
        }
        if (!wanted) {
            for (uint32_t n = m; n + 1 < work->count; n++)
                work->moves[n] = work->moves[n + 1];
            work->count--;
        }
    }
    reassociate_undo(f, work, first, swaps);
}

bool apply(vir::Function *f, vir::PassContext *ctx, const Work *work,
           uint32_t *rebuild)
{
    uint32_t nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++)
        rebuild[b] = 0;
    for (uint32_t i = 0; i < work->count; i++) {
        rebuild[work->moves[i].pre] = 1;
        rebuild[block_of(f, work->moves[i].insn)] = 1;
    }
    /* (the arithmetic now runs where the loop's zero-trip path did not: no promise of no
       overflow, SPEC R2) */
    for (uint32_t i = 0; i < work->count; i++) {
        vir::Insn &moved = f->insns[work->moves[i].insn];

        /* (an extension's flags are its width, a ptradd's none: only these carry the promise) */
        if (moved.op == vir::Op::Add || moved.op == vir::Op::Mul ||
            moved.op == vir::Op::Shl)
            moved.flags &= static_cast<uint16_t>(
                ~(vir::VirInsnFlagNsw | vir::VirInsnFlagNuw));
    }
    vir::Editor ed(f);

    for (uint32_t b = 0; b < nb; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t first = k->first, np = k->parameter_count,
                 t = vir::block_terminator(f, b);

        if (!rebuild[b])
            continue;
        ed.block_restart(b);
        for (uint32_t v = first; v < first + np; v++)
            ed.copy(v);
        for (uint32_t v = first + np; v < t; v++) {
            bool moved = false;

            for (uint32_t i = 0; i < work->count; i++)
                moved |= work->moves[i].insn == v;
            if (!moved)
                ed.copy(v);
        }
        /* (an operand comes before what reads it: not always by value number, after a
           reassociation) */
        std::array<bool, HOIST_ADDRESS_WORK> done = {};
        for (bool progress = true; progress;) {
            progress = false;
            for (uint32_t i = 0; i < work->count; i++) {
                if (done[i] || work->moves[i].pre != b)
                    continue;
                const vir::Insn &m = f->insns[work->moves[i].insn];
                bool ready = true;

                for (uint32_t j = 0; j < work->count; j++)
                    if (!done[j] && work->moves[j].pre == b &&
                        (work->moves[j].insn == m.a ||
                         work->moves[j].insn == m.b))
                        ready = false;
                if (!ready)
                    continue;
                ed.copy(work->moves[i].insn);
                done[i] = true;
                progress = true;
            }
        }
        ed.copy(t);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace

bool hoist_loop_addresses_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::dominators_build(f))
        return false;
    vir::Context *x = vir::context_get();
    static thread_local Work work;
    LoopFinder finder = {
        .f = f, .in_loop = x->bs[6], .queue = x->bs[7], .stamp = 0};
    uint32_t nb = f->block_count;

    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));

    if (!uses)
        return false;
    vir::uses_count(f, uses.get());
    work.count = 0;
    for (uint32_t b = 0; b < nb; b++)
        finder.in_loop[b] = 0;
    for (uint32_t h = nb; h-- > 1;) {
        uint32_t pre = 0, count = 0, t = vir::block_terminator(f, h);

        if (f->blocks[h].predecessor_count != 2 || !t ||
            f->insns[t].op != vir::Op::Brif ||
            !(count = finder.find(h, &pre)) ||
            !loop_is_innermost(finder, h, count) ||
            !loop_is_plain(f, finder, count))
            continue;
        collect(finder, pre, count, &work, uses.get());
    }
    if (!work.count)
        return false;
    apply(f, ctx, &work, x->bs[10]); /* (a failure is vir::is_failed) */
    return true;
}

} // namespace vir
