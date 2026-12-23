/*
 * pair-loads: an 8-byte load of a slot whose two halves were each stored as a 4-byte value, in
 * the same block, is made of the two values.
 *
 *     store.4 $s, x                     v0:f32x4 = vsplat x
 *     store.4 $s+4, y                   v1:f32x4 = vinsert v0, y, 1
 *     v2:f64 = load.8 $s       =>       v3:f64x2 = bitcast v1
 *                                       v2:f64 = vextract v3, 0
 *
 * What a class of two floats passed or returned by value is, and one copied into an 8-byte
 * vector: the processor cannot forward two stores to one load, which then waits for both to
 * reach the cache (some 12 cycles), and the slot is not promoted, having two widths.  Two
 * integers are shifted and or'ed; two constants are one.
 *
 * Only a slot whose address goes nowhere (vir/alias.h: slots_escaping) is followed, so nothing
 * but a store to its bytes writes them.  It runs in front of `promote`, which then takes the
 * slot.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the last 4-byte stores to private slots that nothing has overwritten */
struct Halves {
    struct Half {
        uint32_t slot, value;
        int64_t offset;
    };
    std::array<Half, 32> held = {};
    uint32_t count = 0, next = 0;

    void written(const vir::alias::SlotRange &range)
    {
        for (uint32_t i = 0; i < count; i++) {
            const vir::alias::SlotRange half = {
                .slot = held[i].slot, .offset = held[i].offset, .size = 4};
            if (!vir::alias::overlap(half, range))
                continue;
            held[i] = held[--count];
            i--;
        }
    }
    void add(const vir::alias::SlotRange &range, uint32_t value)
    {
        uint32_t at = count;
        if (count == held.size()) /* (full: an older one is forgotten) */
            at = next++ % held.size();
        else
            count++;
        held[at] = {.slot = range.slot, .value = value, .offset = range.offset};
    }
    /* the value stored at the offset, 0: not known (value 0 is no value) */
    uint32_t find(uint32_t slot, int64_t offset) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (held[i].slot == slot && held[i].offset == offset)
                return held[i].value;
        return 0;
    }
};

bool is_constant(const vir::Insn &in)
{
    return in.op == vir::Op::Iconst || in.op == vir::Op::Fconst;
}

struct PairBuilder {
    vir::Editor &ed;
    uint32_t at; /* the load */

    uint32_t insn(vir::Op op, vir::Type type, uint32_t a, uint32_t b,
                  uint32_t c, uint16_t flags = 0) const
    {
        return ed.insert(
            vir::Insn{
                .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    /* the 4 bytes of v in the low half of an i64, the high one 0 */
    uint32_t wide(uint32_t v) const
    {
        if (ed.f->insns[v].type == vir::Type::F32)
            v = insn(vir::Op::Bitcast, vir::Type::I32, v, 0, 0);
        return insn(vir::Op::Ext, vir::Type::I64, v, 0, 0, 2);
    }
    uint32_t pair(uint32_t low, uint32_t high, vir::Type type) const
    {
        const vir::Insn x = ed.f->insns[low], y = ed.f->insns[high];
        vir::Type made = vir::Type::I64;
        uint32_t v = 0;

        if (is_constant(x) && is_constant(y)) {
            vir::Op op = vir::Op::Iconst;
            if (type == vir::Type::F64)
                op = vir::Op::Fconst;
            return insn(op, type, 0, x.b, y.b);
        }
        if (x.type == vir::Type::F32 && y.type == vir::Type::F32) {
            v = insn(vir::Op::Vsplat, vir::Type::F32x4, low, 0, 0);
            if (low != high)
                v = insn(vir::Op::Vinsert, vir::Type::F32x4, v, high, 1);
            v = insn(vir::Op::Bitcast, vir::Type::F64x2, v, 0, 0);
            v = insn(vir::Op::Vextract, vir::Type::F64, v, 0, 0);
            made = vir::Type::F64;
        } else {
            uint32_t up =
                insn(vir::Op::Shl, vir::Type::I64, wide(high),
                     insn(vir::Op::Iconst, vir::Type::I64, 0, 32, 0), 0);
            v = insn(vir::Op::Or, vir::Type::I64, wide(low), up, 0);
        }
        if (made != type)
            v = insn(vir::Op::Bitcast, type, v, 0, 0);
        return v;
    }
};

/* follows block b's instructions; with ed, writes the block again with its pair loads made of
   the halves; how many there are */
uint32_t block_pairs(const vir::Function *f, const vir::Block &b,
                     const uint8_t *escaped, vir::Editor *ed)
{
    Halves halves;
    uint32_t pairs = 0;

    for (uint32_t i = b.first; i < b.first + b.insn_count; i++) {
        const vir::Insn in = f->insns[i];
        vir::alias::SlotRange range = {};
        uint32_t low = 0, high = 0;
        const bool followed =
            vir::alias::slot_access(f, &in, &range) &&
            range.slot < f->slot_count && !escaped[range.slot] &&
            !(f->slot[range.slot].flags & vir::VirSlotFlagPinned);

        if (followed && in.op == vir::Op::Load) {
            if (range.size == 8 && !(in.flags & vir::VirInsnFlagVol) &&
                (in.type == vir::Type::I64 || in.type == vir::Type::F64)) {
                low = halves.find(range.slot, range.offset);
                high = halves.find(range.slot, range.offset + 4);
            }
        } else if (followed) {
            halves.written(range);
            vir::Type stored = vir::Type::Void;
            if (in.op == vir::Op::Store && !(in.flags & vir::VirInsnFlagVol) &&
                range.size == 4)
                stored = f->insns[in.b].type;
            if (stored == vir::Type::F32 || stored == vir::Type::I32)
                halves.add(range, in.b);
        }
        if (low && high) {
            pairs++;
            if (ed)
                ed->replace(i,
                            PairBuilder{.ed = *ed, .at = i}.pair(
                                ed->resolve(low), ed->resolve(high), in.type));
        } else if (ed) {
            ed->copy(i);
        }
    }
    return pairs;
}

} // namespace

bool pair_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!f->slot_count)
        return false;
    const uint8_t *escaped = vir::alias::slots_escaping(f);

    const uint32_t block_count = f->block_count;
    uint32_t first = 0;
    while (first < block_count &&
           !block_pairs(f, f->blocks[first], escaped, nullptr))
        first++;
    if (first == block_count)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = first; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        if (!block_pairs(f, old, escaped, nullptr))
            continue;
        ed.block_restart(b);
        ctx->changes += block_pairs(f, old, escaped, &ed);
    }
    return ed.finish();
}

} // namespace vir
