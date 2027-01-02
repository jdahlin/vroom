/*
 * branch-sink (from -O1): a value that only one way out of a branch reads is made on that way (what
 * LLVM's InstCombine does with an instruction whose users are all in another block).
 *
 *     v2:i64 = ext.4s v1                     v3:i32 = icmp.ult v1, 256
 *     v3:i32 = icmp.ult v1, 256      =>      brif v3, b1, b2
 *     brif v3, b1, b2                      b2:
 *   b2:                                      v2:i64 = ext.4s v1
 *     ... v2 ...                             ... v2 ...
 *
 * The other way does not compute it, and holds no register for it.  Two lines of a header's inline
 * function, its arguments converted in front of its early return, are the usual source.
 *
 * Where: the block that dominates every reader, or one above it, that is entered by one edge of a
 * branch alone.  Where the ways have met again the value is needed on both: it stays, and so does
 * one whose block would run more often than its own, in a loop.  A value of a loop that only the
 * code behind the loop reads leaves the loop.
 *
 * The empty block of a loop's back edge is no such way: it would save one round's work and cost all
 * the others a jump.
 *
 * What a `br` passes to a block counts as read by the `br`.  It moves right in front of its first
 * reader; in front of the compare when the reader is the branch behind it, which tests its flags.
 *
 * A compare that only its own block's branch reads moves in front of that branch too, where the target's
 * stores and loads leave the flags alone and no instruction does a compare and a store in one (arm64; x86-64
 * has `dec` of memory): with a store between the two the compare would be a 0 or 1 that is compared again.
 *
 * What moves: a pure instruction with one result.  Not a load: a store may be on the way.
 */
#include <stdlib.h>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/edit.h"
#include "vir/loops.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

#include <algorithm>

namespace vir
{

namespace
{

struct BranchSink {
    vir::Function *f = nullptr;
    vir::Loops loops = {};
    /* per value: the block it is in when all has moved, the instruction it is put in front of (0:
       it stays), and the next one put in front of the same */
    uint32_t *block = nullptr, *reader = nullptr, *next = nullptr;
    /* per instruction: the first value put in front of it */
    uint32_t *first = nullptr;
    /* per value: how many operands it is */
    uint32_t *uses = nullptr;

    bool is_movable(const vir::Insn &in) const
    {
        const uint32_t effects =
            vir::opcode_info(in.op).effects &
            ~static_cast<uint32_t>(vir::VirEffectF | vir::VirEffectUf);

        if (effects != vir::VirEffectP || in.type == vir::Type::Void ||
            in.type == vir::Type::Multi || in.op == vir::Op::Bparam ||
            in.op == vir::Op::Param || in.op == vir::Op::Proj)
            return false;
        return !(f->flags & vir::VirFunctionFlagFenv) || !vir::may_raise(in.op);
    }
    /* nothing but the way back to a loop's start: all rounds but the last take it, and with an
       instruction in it that would take a jump */
    bool is_back_edge(uint32_t b) const
    {
        const vir::Block &k = f->blocks[b];
        const vir::Insn &out = f->insns[k.first];

        return k.insn_count == 1 && out.op == vir::Op::Br &&
               vir::block_dominates(f, out.a, b);
    }
    /* entered by one edge, of several that its predecessor has */
    bool is_way_out(uint32_t b) const
    {
        const vir::Block &k = f->blocks[b];

        if (k.predecessor_count != 1 || is_back_edge(b))
            return false;
        const uint32_t from =
            vir::block_terminator(f, f->extra[k.predecessor_first]);
        return from && f->insns[from].op != vir::Op::Br;
    }
    /* every loop around `to` is around `from` too */
    bool runs_no_more(uint32_t to, uint32_t from) const
    {
        const uint32_t around = loops.inner[to];
        uint32_t loop = loops.inner[from];

        while (loop != around && loop != vir::BLOCK_NONE)
            loop = loops.loops[loop].parent;
        return loop == around;
    }
    uint32_t dominator_of_both(uint32_t a, uint32_t b) const
    {
        while (!vir::block_dominates(f, a, b))
            a = f->blocks[a].immediate_dominator;
        return a;
    }
    /* the block for a value of block `from` whose readers `to` dominates */
    uint32_t place(uint32_t from, uint32_t to) const
    {
        while (to != from && !(is_way_out(to) && runs_no_more(to, from)))
            to = f->blocks[to].immediate_dominator;
        return to;
    }
    /* what stands at the end of block b: its terminator, with the compare it tests */
    uint32_t end(uint32_t b) const
    {
        const uint32_t t = vir::block_terminator(f, b);
        const vir::Insn &out = f->insns[t];

        if (out.op == vir::Op::Brif && out.a + 1 == t &&
            (f->insns[out.a].op == vir::Op::Icmp ||
             f->insns[out.a].op == vir::Op::Fcmp))
            return out.a;
        return t;
    }
    /* the compare of block b that moves in front of the branch of b, its one reader, or 0 */
    uint32_t late_compare(uint32_t b) const
    {
        const uint32_t t = vir::block_terminator(f, b);
        const vir::Insn &out = f->insns[t];

        if (!vir::target_traits(f).compares_at_branch || !t ||
            out.op != vir::Op::Brif || out.a < f->blocks[b].first ||
            out.a + 1 >= t || uses[out.a] != 1)
            return 0;
        const vir::Insn &compare = f->insns[out.a];
        if ((compare.op != vir::Op::Icmp && compare.op != vir::Op::Fcmp) ||
            !is_movable(compare))
            return 0;
        /* (its operands would live across a call, in the place of one value, or beside what is made
           of them, a counter and its next value) */
        for (uint32_t i = out.a + 1; i < t; i++) {
            vir::Insn &in = f->insns[i];
            if (vir::op_is_call(in.op))
                return 0;
            if (in.type == vir::Type::Void)
                continue;
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                if (*o >= f->constant_count &&
                    (*o == compare.a || *o == compare.b))
                    return 0;
        }
        return out.a;
    }
    uint32_t choose();
    void apply(vir::Editor *ed) const;
};

/* where each value goes; how many move.  From the last instruction up, so the readers of a value
   have their places (a reader in front of it is a loop's parameter, read by the `br` behind it) */
uint32_t BranchSink::choose()
{
    uint32_t moved = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it))
                uses[*o]++;
        }
    }
    for (uint32_t b = f->block_count; b-- > 0;) {
        const vir::Block &k = f->blocks[b];
        const bool reached = k.immediate_dominator != vir::BLOCK_NONE;

        if (late_compare(b))
            moved++;

        for (uint32_t v = k.first + k.insn_count; v-- > k.first;) {
            const uint32_t readers = block[v];
            block[v] = b;
            if (reached && readers != vir::BLOCK_NONE && readers != b &&
                is_movable(f->insns[v]))
                block[v] = place(b, readers);
            if (block[v] != b)
                moved++;
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it)) {
                if (*o < f->constant_count)
                    continue;
                if (block[*o] == vir::BLOCK_NONE || !reached)
                    block[*o] = block[v];
                else
                    block[*o] = dominator_of_both(block[*o], block[v]);
            }
        }
    }
    return moved;
}

/* the blocks again, each value in front of its first reader */
void BranchSink::apply(vir::Editor *ed) const
{
    for (uint32_t b = f->block_count; b-- > 0;) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t v = k.first + k.insn_count; v-- > k.first;) {
            uint32_t at = v;
            if (block[v] != b) {
                at = reader[v];
                if (!at)
                    at = end(block[v]);
                next[v] = first[at];
                first[at] = v;
            } else if (v + 1 == k.first + k.insn_count) {
                at = end(b);
            }
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            while (const uint32_t *o = vir::operand_iterator_next(&it)) {
                if (*o < f->constant_count || block[*o] != block[v])
                    continue;
                if (!reader[*o] || at < reader[*o])
                    reader[*o] = at;
            }
        }
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block k = f->blocks[b];
        const uint32_t late = late_compare(b);
        bool changes = late != 0;

        for (uint32_t v = k.first; v < k.first + k.insn_count; v++)
            if (block[v] != b || first[v])
                changes = true;
        if (!changes)
            continue;
        ed->block_restart(b);
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            for (uint32_t w = first[v]; w; w = next[w])
                ed->copy(w);
            if (late && v + 1 == k.first + k.insn_count)
                ed->copy(late);
            if (block[v] == b && v != late)
                ed->copy(v);
        }
    }
}

} // namespace

bool branch_sink_run(vir::Function *f, vir::PassContext *ctx)
{
    BranchSink sink = {.f = f};

    if (f->block_count < 2 || !vir::loops_build(f, &sink.loops) ||
        !vir::dominators_build(f))
        return false;
    const uint32_t count = f->insn_count;
    common::AutoFree memory =
        static_cast<uint32_t *>(calloc(size_t{count} * 5, sizeof(uint32_t)));
    if (!memory)
        return false;
    sink.block = memory;
    sink.reader = sink.block + count;
    sink.next = sink.reader + count;
    sink.first = sink.next + count;
    sink.uses = sink.first + count;
    std::fill(sink.block, sink.block + count, vir::BLOCK_NONE);
    if (!sink.choose())
        return false;
    vir::Editor ed(f);

    sink.apply(&ed);
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
