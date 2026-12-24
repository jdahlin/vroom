/*
 * slot-lanes: 16 bytes of a private slot that are written as one vector, and read by lanes, are
 * read whole, and the lane taken out of the vector, so that `promote` makes a value of them.
 *
 *     brif v0, b1, b2                       brif v0, b1, b2
 *   b1:                                   b1:
 *     store.4 $s, v1                        store.4 $s, v1
 *     br b3                                 br b3
 *   b2:                              =>   b2:
 *     store.4 $s, v2                        store.4 $s, v2
 *     br b3                                 br b3
 *   b3:                                   b3:
 *     v3:f64 = load.8 $s                    v4 = load.4 $s;  v3 = vextract v4, 0
 *     v5:f64 = load.8 $s+8                  v6 = load.4 $s;  v5 = vextract v6, 1
 *
 * A class of four floats (Skia's SkRect, skvx::Vec) is computed as one vector on each path and
 * returned as two f64, or its members read.  pair-loads does it where one store reaches the load.
 *
 * A float or double lane written alone is put in the vector where the 16 bytes are also read as a
 * whole; without a whole read the members are values of their own, four floats and no vector.
 * Two doubles need no whole written at all: the result of an inlined call, stored as the two
 * registers it is returned in, is one unpcklpd, and a load of both would wait for the stores.
 *
 * What rules the 16 bytes out: the slot's address escapes or it is pinned (vir/alias.h), a
 * volatile access, one of any other width or place, an integer lane written (SSE2 has no
 * instruction for 4 bytes), a memset of a part.
 */
#include <array>
#include <utility>

#include "../vir-internal.h"
#include "halves.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr int64_t UnitSize = 16;

/* what the accesses of 16 bytes of a slot are */
constexpr uint8_t UnitWholeRead = 1, UnitWholeWritten = 2, UnitLaneRead = 4,
                  UnitLaneWritten = 8, UnitOther = 16, UnitFloatWritten = 32;

/* the units of the slots, 16 bytes each: of the first ones, the rest stay in memory */
struct Units {
    std::array<uint16_t, 1024> first = {}; /* per slot: its first unit + 1 */
    std::array<uint8_t, 2048> use = {};

    /* the unit of byte offset of slot, or -1 */
    int32_t of(uint32_t slot, int64_t offset) const
    {
        if (slot >= first.size() || !first[slot] || offset < 0)
            return -1;
        return static_cast<int32_t>(first[slot] - 1 + offset / UnitSize);
    }
    bool widens(int32_t unit) const
    {
        const uint8_t u = use[static_cast<uint32_t>(unit)];
        if (u & UnitOther)
            return false;
        if (!(u & UnitWholeWritten) &&
            (!(u & UnitLaneWritten) || (u & UnitFloatWritten)))
            return false;
        if (u & UnitLaneWritten)
            return u & UnitWholeRead;
        return u & UnitLaneRead;
    }
};

/* what access in, of range, is to its unit */
uint8_t access_use(const vir::Function *f, const vir::Insn &in,
                   const vir::alias::SlotRange &range)
{
    const bool written = in.op == vir::Op::Store;
    vir::Type type = in.type;

    if (written)
        type = f->insns[in.b].type;
    const uint32_t size = vir::type_size(type);
    if ((in.flags & vir::VirInsnFlagVol) || range.size != size ||
        range.offset % size)
        return UnitOther;
    if (size == UnitSize && vir::type_is_vector(type)) {
        if (written)
            return UnitWholeWritten;
        return UnitWholeRead;
    }
    const bool floats = type == vir::Type::F32 || type == vir::Type::F64;
    if (written && type == vir::Type::F32)
        return UnitLaneWritten | UnitFloatWritten;
    if (written && floats)
        return UnitLaneWritten;
    if (!written &&
        (floats || type == vir::Type::I32 || type == vir::Type::I64))
        return UnitLaneRead;
    return UnitOther;
}

/* access in, of range, in the units it touches, up to the slot's end */
void range_use(const vir::Function *f, const vir::Insn &in,
               const vir::alias::SlotRange &range, Units &units)
{
    const auto end = static_cast<int64_t>(f->slot[range.slot].size);
    const auto stop = range.offset + static_cast<int64_t>(range.size);
    const bool access = in.op == vir::Op::Load || in.op == vir::Op::Store;
    uint8_t use = UnitOther;

    if (access)
        use = access_use(f, in, range);
    for (int64_t at = range.offset / UnitSize * UnitSize; at < stop && at < end;
         at += UnitSize) {
        /* (a memset or copy of the whole unit is no obstacle) */
        if (!access && range.offset <= at && stop >= at + UnitSize)
            continue;
        units.use[static_cast<uint32_t>(units.of(range.slot, at))] |= use;
    }
}

void units_collect(const vir::Function *f, Units &units)
{
    const uint8_t *escaped = vir::alias::slots_escaping(f);
    uint32_t count = 0;

    for (uint32_t s = 0; s < f->slot_count && s < units.first.size(); s++) {
        const uint64_t need = f->slot[s].size / UnitSize;

        if (escaped[s] || (f->slot[s].flags & vir::VirSlotFlagPinned) ||
            !need || f->slot[s].size % UnitSize ||
            need > units.use.size() - count)
            continue;
        units.first[s] = static_cast<uint16_t>(count + 1);
        count += static_cast<uint32_t>(need);
    }
    if (!count)
        return;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];

        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            vir::alias::SlotRange range = {};
            if (vir::alias::slot_access(f, &f->insns[i], &range) &&
                units.of(range.slot, range.offset) >= 0)
                range_use(f, f->insns[i], range, units);
        }
    }
}

/* the range of access i when it is of a lane of a unit that widens */
bool changes(const vir::Function *f, const Units &units, uint32_t i,
             vir::alias::SlotRange *range)
{
    const vir::Insn &in = f->insns[i];

    if ((in.op != vir::Op::Load && in.op != vir::Op::Store) ||
        !vir::alias::slot_access(f, &in, range) || range->size == UnitSize)
        return false;
    const int32_t unit = units.of(range->slot, range->offset);
    return unit >= 0 &&
           range->offset < static_cast<int64_t>(f->slot[range->slot].size) &&
           units.widens(unit);
}

bool block_changes(const vir::Function *f, const Units &units,
                   const vir::Block &block)
{
    vir::alias::SlotRange range = {};

    for (uint32_t i = block.first; i < block.first + block.insn_count; i++)
        if (changes(f, units, i, &range))
            return true;
    return false;
}

/* i stores one half of its unit: the store of the other half further on in the block, with no
   access of the unit between; 0: none */
uint32_t other_half(const vir::Function *f, const Units &units, uint32_t i,
                    const vir::alias::SlotRange &range, uint32_t end)
{
    if (f->insns[i].op != vir::Op::Store || range.size != UnitSize / 2)
        return 0;
    const int32_t unit = units.of(range.slot, range.offset);
    for (uint32_t j = i + 1; j < end && j - i <= UnitSize; j++) {
        vir::alias::SlotRange next = {};
        if (!vir::alias::slot_access(f, &f->insns[j], &next) ||
            next.slot != range.slot)
            continue;
        if (f->insns[j].op == vir::Op::Store && next.size == range.size &&
            units.of(next.slot, next.offset) == unit &&
            next.offset != range.offset)
            return j;
        return 0;
    }
    return 0;
}

/* writes instruction i, an access of a lane, as one of the whole unit; half: the value stored
   to the other half just before, 0: none */
void access_rewrite(const vir::Function *f, vir::Editor &ed, uint32_t i,
                    const vir::alias::SlotRange &range, uint32_t half)
{
    /* (aligned to 4 bytes, log2 in bits 4 to 7: all the lanes prove) */
    constexpr uint16_t ALIGNED_4 = 2 << 4;
    const vir::Insn in = f->insns[i];
    const HalfBuilder make{.ed = &ed, .at = i};
    const int64_t lane = range.offset % UnitSize, begin = range.offset - lane;
    const uint32_t address = make.insn(vir::Op::Slotaddr, vir::Type::Ptr,
                                       range.slot, static_cast<uint32_t>(begin),
                                       static_cast<uint32_t>(begin >> 32));
    vir::Type lanes = vir::Type::I64x2, type = in.type;
    uint16_t access = ALIGNED_4 | 3; /* (the lanes' width, log2) */

    if (in.op == vir::Op::Store)
        type = f->insns[in.b].type;
    if (type == vir::Type::F32)
        lanes = vir::Type::F32x4, access = ALIGNED_4 | 2;
    else if (type == vir::Type::F64)
        lanes = vir::Type::F64x2;
    if (half) {
        uint32_t low = ed.resolve(half), high = ed.resolve(in.b);
        if (!lane)
            std::swap(low, high);
        make.insn(vir::Op::Store, vir::Type::Void, address,
                  make.vector_pair(low, high, lanes), 0, access);
        return;
    }
    const uint32_t whole =
        make.insn(vir::Op::Load, lanes, address, 0, 0, access);
    if (in.op == vir::Op::Load) {
        ed.replace(i, make.part(whole, type, lane));
        return;
    }
    const uint32_t written =
        make.insn(vir::Op::Vinsert, lanes, whole, ed.resolve(in.b),
                  static_cast<uint32_t>(lane) / vir::type_size(type));
    make.insn(vir::Op::Store, vir::Type::Void, address, written, 0, access);
}

} // namespace

bool slot_lanes_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!f->slot_count || ctx->no_vectors || ctx->aligned_accesses)
        return false;
    Units units;

    units_collect(f, units);
    uint32_t first = 0;
    while (first < f->block_count && !block_changes(f, units, f->blocks[first]))
        first++;
    if (first == f->block_count)
        return false;
    vir::Editor ed(f);
    const uint32_t block_count = f->block_count;
    for (uint32_t b = first; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        vir::alias::SlotRange range = {};

        if (!block_changes(f, units, old))
            continue;
        ed.block_restart(b);
        const uint32_t end = old.first + old.insn_count;
        uint32_t second = 0, half = 0; /* a store joined with one before it */
        for (uint32_t i = old.first; i < end; i++) {
            if (!changes(f, units, i, &range)) {
                ed.copy(i);
            } else if (i == second) {
                access_rewrite(f, ed, i, range, half);
            } else if (const uint32_t next =
                           other_half(f, units, i, range, end)) {
                second = next, half = f->insns[i].b;
            } else {
                access_rewrite(f, ed, i, range, 0);
            }
        }
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
