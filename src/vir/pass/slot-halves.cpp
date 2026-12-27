/*
 * slot-halves: 8 bytes of a private slot that hold two floats, read and written as a whole in some
 * places and by half in others, get one width, so that `promote` makes values of them.
 *
 *     store.8 $s, p                         v1:f32, v2:f32 = the halves of p
 *   loop:                                   store.4 $s, v1;  store.4 $s+4, v2
 *     v3:f64 = load.8 $s                  loop:
 *     call @map(v3)                 =>      v4 = load.4 $s;  v5 = load.4 $s+4
 *     v6:f32 = load.4 $s                    call @map(v4 and v5 joined)
 *     store.4 $s, v6 + 1                    v6 = load.4 $s;  store.4 $s, v6 + 1
 *
 * A class of two floats (Skia's SkPoint) travels as one f64, and its members are floats.  Left in
 * memory, a load of the whole behind a store of one member waits for that store to reach the
 * cache (some 12 cycles), in each round of the loop above.
 *
 * Where a half is written the whole accesses become two; where halves are only read those become
 * whole loads and a lane of each, and the whole value is never taken apart to be joined again.
 * Two integers stay: `promote` keeps those in one field (slot-promotion.cpp, "mixed").
 *
 * What rules a slot's 8 bytes out: the slot's address escapes or it is pinned (vir/alias.h), a
 * volatile access, one of any other width or place, a vector, a pointer, a memset of one half.
 *
 * As LLVM's SROA, which makes a <2 x float> of it.
 */
#include <array>

#include "../vir-internal.h"
#include "halves.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* what the accesses of 8 bytes of a slot are */
constexpr uint8_t UnitWholeRead = 1, UnitWholeWritten = 2, UnitHalfWritten = 4,
                  UnitHalfFloat = 8, /* a half is read or written as a float */
    UnitHalfWide = 16, /* a half is read as anything but 4 bytes */
    UnitOther = 32;

/* the units of the slots, 8 bytes each: of the first ones, the rest stay in memory */
struct Units {
    std::array<uint16_t, 1024> first = {}; /* per slot: its first unit + 1 */
    std::array<uint8_t, 4096> use = {};

    /* range's first unit, or -1 */
    int32_t of(const vir::alias::SlotRange &range) const
    {
        if (range.slot >= first.size() || !first[range.slot] ||
            range.offset < 0)
            return -1;
        return static_cast<int32_t>(first[range.slot] - 1 + range.offset / 8);
    }
    bool splits(int32_t unit) const
    {
        const uint8_t u = use[static_cast<uint32_t>(unit)];
        return (u & UnitHalfFloat) && !(u & UnitOther) &&
               (u & (UnitWholeRead | UnitWholeWritten)) &&
               (u & (UnitHalfWritten | UnitHalfWide));
    }
    bool widens(int32_t unit) const
    {
        const uint8_t u = use[static_cast<uint32_t>(unit)];
        return (u & UnitHalfFloat) && (u & UnitWholeWritten) &&
               !(u & (UnitOther | UnitHalfWritten | UnitHalfWide));
    }
};

/* what access in, of range, is to its unit */
uint8_t access_use(const vir::Function *f, const vir::Insn &in,
                   const vir::alias::SlotRange &range)
{
    vir::Type type = in.type;

    if (in.op == vir::Op::Store)
        type = f->insns[in.b].type;
    if (in.flags & vir::VirInsnFlagVol)
        return UnitOther;
    if (range.size == 8 && !(range.offset % 8) &&
        (type == vir::Type::F64 || type == vir::Type::I64)) {
        if (in.op == vir::Op::Store)
            return UnitWholeWritten;
        return UnitWholeRead;
    }
    if (range.size != 4 || range.offset % 4 || vir::type_is_vector(type))
        return UnitOther;
    uint8_t use = 0;
    if (in.op == vir::Op::Store)
        use = UnitHalfWritten;
    if (type == vir::Type::F32)
        return use | UnitHalfFloat;
    if (type != vir::Type::I32)
        return use | UnitHalfWide;
    return use;
}

void units_collect(const vir::Function *f, Units &units)
{
    const uint8_t *escaped = vir::alias::slots_escaping(f);
    uint32_t count = 0;

    for (uint32_t s = 0; s < f->slot_count && s < units.first.size(); s++) {
        const uint64_t need = f->slot[s].size / 8;

        if (escaped[s] || (f->slot[s].flags & vir::VirSlotFlagPinned) ||
            !need || f->slot[s].size % 8 || need > units.use.size() - count)
            continue;
        units.first[s] = static_cast<uint16_t>(count + 1);
        count += static_cast<uint32_t>(need);
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];

        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            const vir::Insn &in = f->insns[i];
            vir::alias::SlotRange range = {};

            if (!vir::alias::slot_access(f, &in, &range))
                continue;
            const int32_t unit = units.of(range);
            if (unit < 0)
                continue;
            const auto end = static_cast<int64_t>(f->slot[range.slot].size);
            if (range.offset >= end)
                continue;
            if (in.op == vir::Op::Load || in.op == vir::Op::Store) {
                const uint8_t use = access_use(f, in, range);
                units.use[static_cast<uint32_t>(unit)] |= use;
                /* (one across two units, or of several) */
                if ((use & UnitOther) && range.offset / 8 + 1 < end / 8)
                    for (int64_t at = range.offset / 8 + 1;
                         at * 8 <
                             range.offset + static_cast<int64_t>(range.size) &&
                         at * 8 < end;
                         at++)
                        units.use[static_cast<uint32_t>(
                            unit + at - range.offset / 8)] |= UnitOther;
                continue;
            }
            /* a memset with zero: whole units of it are no obstacle */
            for (int64_t at = range.offset / 8; at < end / 8; at++) {
                const int64_t begin = at * 8, stop = begin + 8;
                const int64_t set_end =
                    range.offset + static_cast<int64_t>(range.size);
                if (set_end <= begin)
                    break;
                if (range.offset > begin || set_end < stop)
                    units.use[static_cast<uint32_t>(
                        unit + at - range.offset / 8)] |= UnitOther;
            }
        }
    }
}

/* the address of the unit's half */
uint32_t half_address(const HalfBuilder &make,
                      const vir::alias::SlotRange &range, bool high)
{
    int64_t offset = range.offset / 8 * 8;
    if (high)
        offset += 4;
    return make.insn(vir::Op::Slotaddr, vir::Type::Ptr, range.slot,
                     static_cast<uint32_t>(offset),
                     static_cast<uint32_t>(offset >> 32));
}

/* writes instruction i, an access of a unit that changes; false: it is copied */
bool access_rewrite(const vir::Function *f, const Units &units, vir::Editor &ed,
                    uint32_t i, const vir::alias::SlotRange &range)
{
    const vir::Insn in = f->insns[i];
    const HalfBuilder make{.ed = &ed, .at = i};
    const int32_t unit = units.of(range);
    const uint16_t word =
        2; /* (4 bytes, as VIR_INSN_FLAG_WIDTH_LOG2 reads it) */

    if (units.widens(unit)) {
        if (range.size != 4)
            return false;
        const uint32_t whole =
            make.insn(vir::Op::Load, vir::Type::F64,
                      half_address(make, range, false), 0, 0, 3);
        ed.replace(i, make.part(whole, in.type, range.offset % 8));
        return true;
    }
    if (range.size != 8)
        return false;
    if (in.op == vir::Op::Store) {
        const uint32_t value = ed.resolve(in.b);
        for (const bool high : {false, true}) {
            int64_t offset = 0;
            if (high)
                offset = 4;
            const uint32_t half = make.part(value, vir::Type::F32, offset);
            make.insn(vir::Op::Store, vir::Type::Void,
                      half_address(make, range, high), half, 0, word);
        }
        return true;
    }
    std::array<uint32_t, 2> halves = {};
    for (const bool high : {false, true})
        halves[static_cast<uint32_t>(high)] =
            make.insn(vir::Op::Load, vir::Type::F32,
                      half_address(make, range, high), 0, 0, word);
    ed.replace(i, make.pair(halves[0], halves[1], in.type));
    return true;
}

/* the range of access i when its unit changes */
bool changes(const vir::Function *f, const Units &units, uint32_t i,
             vir::alias::SlotRange *range)
{
    const vir::Insn &in = f->insns[i];

    if ((in.op != vir::Op::Load && in.op != vir::Op::Store) ||
        !vir::alias::slot_access(f, &in, range))
        return false;
    const int32_t unit = units.of(*range);
    if (unit < 0 ||
        range->offset >= static_cast<int64_t>(f->slot[range->slot].size))
        return false;
    return (units.splits(unit) && range->size == 8) ||
           (units.widens(unit) && range->size == 4);
}

} // namespace

bool slot_halves_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!f->slot_count)
        return false;
    Units units;

    units_collect(f, units);
    bool any = false;
    vir::alias::SlotRange range = {};
    for (uint32_t b = 0; b < f->block_count && !any; b++)
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count; i++)
            any = any || changes(f, units, i, &range);
    if (!any)
        return false;
    vir::Editor ed(f);
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t i = old.first; i < old.first + old.insn_count; i++)
            here = here || changes(f, units, i, &range);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++)
            if (!changes(f, units, i, &range) ||
                !access_rewrite(f, units, ed, i, range))
                ed.copy(i);
    }
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
