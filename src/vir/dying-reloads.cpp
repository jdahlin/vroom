/*
 * dying-reloads (doc/SPEC-vir.md 15.14): marks each reload whose register nothing reads after the
 * instruction it stands before.  The allocator leaves the value in the register for as long as
 * nothing else wants it, mostly in vain, and cannot know when it makes the reload; with the mark a
 * target reads the slot in the instruction itself (x86-64's `cmp 8(%rsp), %eax`).
 *
 * One walk over the blocks finds which registers each reads before it writes them (its `reads`) and
 * which it writes, and settles every reload whose register is read or written again in its block.
 * The rest die unless the register is live out of the block, over the edges and their moves.
 */
#include <array>
#include <bit>
#include <stdlib.h>
#include "common/scoped-cleanup.h"
#include "common/span.h"
#include "vir-internal.h"
#include "vir/register-allocation.h"

namespace vir
{

namespace
{

/* the general registers in the low half, the vector registers in the high one */
struct Registers {
    std::array<uint64_t, 2> bits;

    void add(uint32_t r)
    {
        if (r < 128)
            bits[vir::register_class_of(r)] |= uint64_t{1}
                                               << vir::register_number(r);
    }
    void drop(uint32_t r)
    {
        if (r < 128)
            bits[vir::register_class_of(r)] &=
                ~(uint64_t{1} << vir::register_number(r));
    }
    [[nodiscard]] bool holds(uint32_t r) const
    {
        return bits[vir::register_class_of(r)] >> vir::register_number(r) & 1;
    }
};

struct BlockRegisters {
    Registers reads, written, live_in;
};

/* the reload that last wrote each register: the edit, and the instruction it was made for */
struct Reloaded {
    uint32_t edit, pos;
};

struct Walk {
    vir::Function *f;
    vir::AllocOut *out;
    BlockRegisters *block;
    std::array<Reloaded, 128> reloaded;
    Registers open; /* those in `reloaded` that are not settled */

    void read(uint32_t r, uint32_t pos)
    {
        if (r >= 128)
            return;
        if (!block->written.holds(r))
            block->reads.add(r);
        if (open.holds(r) && pos != reloaded[r].pos)
            open.drop(r);
    }
    void write(uint32_t r)
    {
        if (r >= 128)
            return;
        block->written.add(r);
        if (open.holds(r))
            out->edit[reloaded[r].edit].dies = true;
        open.drop(r);
    }
};

/* the edits before instruction i, from number e on; returns the next one's number */
uint32_t edits_walk(Walk *walk, uint32_t e, uint32_t end, uint32_t i)
{
    for (; e < end && walk->out->edit[e].pos == i; e++) {
        const vir::Edit &edit = walk->out->edit[e];

        /* (an edit's own read is not the instruction's: a position that no instruction has) */
        if (edit.kind == vir::VirEditMove || edit.kind == vir::VirEditStore)
            walk->read(edit.src, vir::BLOCK_NONE);
        if (edit.kind == vir::VirEditStore || edit.kind == vir::VirEditSwap)
            continue;
        walk->write(edit.dst);
        if (edit.kind != vir::VirEditReload || edit.dst >= 128)
            continue; /* (128: a reload is to a register) */
        walk->reloaded[edit.dst] = {.edit = e, .pos = i};
        walk->open.add(edit.dst);
    }
    return e;
}

/* `op` may be lowered to nothing when its result is in its operand's register: the result's
   readers then read what was reloaded */
bool may_be_no_instruction(vir::Op op)
{
    return op == vir::Op::Trunc || op == vir::Op::Ext ||
           op == vir::Op::Bitcast || op == vir::Op::P2i || op == vir::Op::I2p;
}

void block_walk(Walk *walk, uint32_t b)
{
    vir::Function *f = walk->f;
    const vir::AllocOut *out = walk->out;
    const vir::Block &block = f->blocks[b];
    uint32_t at = out->block_offsets[b],
             e = out->block_offsets[f->block_count + 1 + b];
    const uint32_t end = out->block_offsets[f->block_count + 2 + b];

    /* (a block's parameter is in its register already on the way in, moved there or not: no write.
       One with a slot may be stored from it) */
    for (uint32_t j = 0; j < block.parameter_count; j++) {
        const uint8_t r = out->operand_registers[at++];
        if (out->slot[block.first + j] != vir::BLOCK_NONE)
            walk->read(r, vir::BLOCK_NONE);
    }
    for (uint32_t i = block.first + block.parameter_count;
         i < block.first + block.insn_count; i++) {
        vir::Insn &in = f->insns[i];

        e = edits_walk(walk, e, end, i);
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while (const uint32_t *p = vir::operand_iterator_next(&it)) {
            if (f->insns[*p].type == vir::Type::Multi)
                continue; /* (a call's results are in registers of their own) */
            const uint8_t r = out->operand_registers[at++];
            /* (a switch reads its selector once per case, or again behind a branch) */
            if (in.op == vir::Op::Switch)
                walk->read(r, vir::BLOCK_NONE);
            else if (in.op != vir::Op::Br) /* (the edge's moves read those) */
                walk->read(r, i);
        }
        if (in.type != vir::Type::Void && in.type != vir::Type::Multi) {
            const uint8_t r = out->operand_registers[at++];

            if (may_be_no_instruction(in.op) && r < 128 &&
                walk->open.holds(r) && walk->reloaded[r].pos == i)
                walk->open.drop(r);
            walk->write(r);
        }
    }
}

/* the registers live over the edge from block b to its successor number k, block `to` */
Registers edge_live(const Walk &walk, const BlockRegisters *blocks, uint32_t b,
                    uint32_t k, uint32_t to)
{
    const vir::AllocOut *out = walk.out;
    Registers live = blocks[to].live_in;
    const uint32_t number = out->edge_indices[out->slot_offsets[b] + k];

    if (number == vir::BLOCK_NONE)
        return live;
    const vir::AllocEdge &edge = out->edge[number];
    for (uint32_t m = edge.count; m-- > 0;) {
        const vir::EdgeMove &move = out->move[edge.first + m];

        /* (a place in a slot is no register's number) */
        if (move.kind != vir::VirEditExchange)
            live.drop(move.dst);
        else
            live.add(move.dst);
        if (move.kind != vir::VirEditRematerialize)
            live.add(move.src);
    }
    return live;
}

Registers live_out(const Walk &walk, const BlockRegisters *blocks, uint32_t b)
{
    vir::OperandIterator it = {};
    Registers live = {};
    uint32_t k = 0;

    it = vir::operand_iterator(
        walk.f, &walk.f->insns[vir::block_terminator(walk.f, b)], true);
    while (const uint32_t *to = vir::operand_iterator_next(&it)) {
        const Registers edge = edge_live(walk, blocks, b, k++, *to);
        live.bits[0] |= edge.bits[0];
        live.bits[1] |= edge.bits[1];
    }
    return live;
}

} // namespace

void dying_reloads_mark(vir::Function *f, vir::AllocOut *out)
{
    if (!out->statistics.reloads)
        return;
    const common::AutoFree blocks = static_cast<BlockRegisters *>(
        calloc(f->block_count, sizeof(BlockRegisters)));
    /* the reloads that no instruction of their block settles, by block */
    const common::AutoFree open =
        static_cast<uint32_t *>(malloc(size_t{out->edit_count} * 4));
    Walk walk = {
        .f = f, .out = out, .block = nullptr, .reloaded = {}, .open = {}};
    uint32_t open_count = 0;

    if (!blocks || !open)
        return;
    for (uint32_t b = 0; b < f->block_count; b++) {
        walk.block = &blocks[b];
        walk.open = {};
        block_walk(&walk, b);
        blocks[b].live_in = blocks[b].reads;
        for (uint32_t c = 0; c < 2; c++)
            for (uint64_t m = walk.open.bits[c]; m; m &= m - 1)
                open[open_count++] =
                    walk.reloaded[vir::register_make(c, std::countr_zero(m))]
                        .edit;
    }
    if (!open_count)
        return;
    const size_t n = f->block_count;
    const common::AutoFree order = static_cast<uint32_t *>(
        malloc((n * 4 + 1 + out->slot_offsets[n]) * sizeof(uint32_t)));
    if (!order)
        return;
    uint32_t *offsets = order + n * 3, *successors = offsets + n + 1;
    if (!vir::successors_build(f, offsets, successors))
        return;
    vir::blocks_postorder(f, offsets, successors, order, order + n,
                          order + n * 2);
    for (bool changed = true; changed;) {
        changed = false;
        for (const uint32_t b : common::vspan(+order, n)) {
            const Registers live = live_out(walk, blocks, b);

            for (uint32_t c = 0; c < 2; c++) {
                const uint64_t in = blocks[b].live_in.bits[c] |
                                    (live.bits[c] & ~blocks[b].written.bits[c]);
                changed |= in != blocks[b].live_in.bits[c];
                blocks[b].live_in.bits[c] = in;
            }
        }
    }
    uint32_t b = 0;
    for (uint32_t j = 0; j < open_count; j++) {
        vir::Edit &edit = out->edit[open[j]];

        while (edit.pos >= f->blocks[b].first + f->blocks[b].insn_count)
            b++;
        edit.dies = !live_out(walk, blocks, b).holds(edit.dst);
    }
}

} // namespace vir
