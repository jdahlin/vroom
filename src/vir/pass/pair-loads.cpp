/*
 * pair-loads: a load of a slot whose bytes were stored in pieces, or as part of something wider,
 * in the same block, is made of the values stored.
 *
 *     store.4 $s, x                     v0:f32x4 = vsplat x
 *     store.4 $s+4, y                   v1:f32x4 = vinsert v0, y, 1
 *     v2:f64 = load.8 $s       =>       v3:f64x2 = bitcast v1
 *                                       v2:f64 = vextract v3, 0
 *
 *     store.4 $s, v (f32x4)             v2:f64x2 = bitcast v
 *     v0:f64 = load.8 $s       =>       v0:f64 = vextract v2, 0
 *     v1:f64 = load.8 $s+8              v1:f64 = vextract v2, 1
 *
 * The first is what a class of two floats passed or returned by value is, and one copied into an
 * 8-byte vector; the second, followed by the first with halves of 8 bytes, a class of 16 bytes
 * returned by an inlined function (Skia's skvx::Vec<4, float>): it travels as two f64.  The
 * processor cannot forward two stores to one load, which then waits for both to reach the
 * cache (some 12 cycles), and the slot is not promoted, having two widths.  Two integers are
 * shifted and or'ed; two constants are one; the two halves of one vector are the vector.
 *
 * An integer of 2, 4 or 8 bytes made of any stores of 1, 2 and 4 bytes is theirs, shifted and or'ed:
 * a struct of a pointer, an int and a bool returned in two registers.  Bytes that nothing in the
 * function writes are the struct's padding, and read as zero.
 *
 * A vector of 16 bytes of which nothing in the function writes the upper 8 is the lower 8 twice
 * (skvx::float4 with only `lo` loaded; what the upper lanes are is not said, and numbers that are
 * there anyway bring no slow ones).
 *
 * x86-64's vectors of 32 and 64 bytes the same way: one made of two stores is `vjoin`, a half
 * read from one `vhalf` (Skia's raster pipeline, whose stages pass a zmm as two ymm).
 *
 * Only a slot whose address goes nowhere (vir/alias.h: slots_escaping) is followed, so nothing
 * but a store to its bytes writes them.  It runs in front of `promote`, which then takes the
 * slot.
 */
#include <array>
#include <bit>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "halves.h"

namespace vir
{

namespace
{

/* the last stores of 1 to 64 bytes to private slots that nothing has overwritten */
struct Pieces {
    struct Piece {
        vir::alias::SlotRange range;
        uint32_t value;
    };
    std::array<Piece, 128> held = {};
    uint32_t count = 0, next = 0;

    void written(const vir::alias::SlotRange &range)
    {
        for (uint32_t i = 0; i < count; i++) {
            if (!vir::alias::overlap(held[i].range, range))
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
        held[at] = {.range = range, .value = value};
    }
    /* the store that wrote all of the range's bytes, as a place in held; count: none */
    uint32_t find(const vir::alias::SlotRange &range) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (held[i].range.slot == range.slot &&
                held[i].range.offset <= range.offset &&
                held[i].range.offset +
                        static_cast<int64_t>(held[i].range.size) >=
                    range.offset + static_cast<int64_t>(range.size))
                return i;
        return count;
    }
};

vir::alias::SlotRange half_of(vir::alias::SlotRange range, bool high)
{
    range.size /= 2;
    if (high)
        range.offset += static_cast<int64_t>(range.size);
    return range;
}

/* the bytes of a load, made of the pieces: whether they are known, then (with ed) the value */
struct PieceReader {
    const vir::Function *f = nullptr;
    const Pieces &pieces;
    HalfBuilder make = {}; /* at the load */

    bool known(const vir::alias::SlotRange &range) const
    {
        const uint32_t k = pieces.find(range);
        if (k < pieces.count)
            return !((range.offset - pieces.held[k].range.offset) %
                     static_cast<int64_t>(range.size));
        return range.size > 4 && known(half_of(range, false)) &&
               known(half_of(range, true));
    }
    uint32_t value(const vir::alias::SlotRange &range, vir::Type type) const
    {
        const uint32_t k = pieces.find(range);
        if (k < pieces.count) {
            uint32_t v = make.ed->resolve(pieces.held[k].value);
            /* (the low half of an i64 stored as an int) */
            if (pieces.held[k].range.size == 4 &&
                make.ed->f->insns[v].type == vir::Type::I64)
                v = make.insn(vir::Op::Trunc, vir::Type::I32, v, 0, 0);
            if (pieces.held[k].range.size == range.size)
                return make.as(v, type);
            return make.part(v, type,
                             range.offset - pieces.held[k].range.offset);
        }
        /* (a half in the type it was stored in: no move between register files) */
        vir::Type half = vir::Type::F32;
        if (range.size == 64)
            half = vir::Type::I64x4;
        else if (range.size == 32)
            half = vir::Type::I64x2;
        else if (range.size == 16)
            half = vir::Type::F64;
        std::array<uint32_t, 2> halves = {};
        for (uint32_t h = 0; h < 2; h++) {
            const vir::alias::SlotRange r = half_of(range, h);
            const uint32_t from = pieces.find(r);
            vir::Type t = half;
            if (from < pieces.count && pieces.held[from].range.size == r.size)
                t = f->insns[pieces.held[from].value].type;
            if (r.size == 4 && t == vir::Type::I64)
                t = vir::Type::I32;
            halves[h] = value(r, t);
        }
        if (range.size > 16)
            return make.vector_joined(halves[0], halves[1], type);
        if (range.size == 16)
            return make.vector_pair(halves[0], halves[1], type);
        return make.pair(halves[0], halves[1], type);
    }
};

/* an integer load made of narrower stores */
struct Assembly {
    std::array<uint32_t, 8> pieces = {}; /* places in Pieces::held */
    uint32_t count = 0;
};

/* scans of the whole function for a write of padding, in one run of the pass */
constexpr uint32_t PADDING_SCANS = 64;

/* something in b writes these bytes of a private slot */
bool block_writes(const vir::Function *f, const vir::Block &b,
                  const uint8_t *escaped, const vir::alias::SlotRange &range)
{
    for (uint32_t i = b.first; i < b.first + b.insn_count; i++)
        if (vir::alias::may_write(f->insns[i].op) &&
            vir::alias::slot_may_be_written(f, escaped, &f->insns[i], range))
            return true;
    return false;
}

/* nothing in f writes these bytes of a private slot.  `here` is the block that is followed: f's
   own record of it is empty while it is written again, and in a loop a store behind the load
   reaches it too */
bool never_written(const vir::Function *f, const vir::Block &here,
                   const uint8_t *escaped, const vir::alias::SlotRange &range)
{
    bool written = block_writes(f, here, escaped, range);
    for (uint32_t b = 0; b < f->block_count && !written; b++)
        written = block_writes(f, f->blocks[b], escaped, range);
    return !written;
}

/* the pieces of `range`, 2, 4 or 8 bytes; false when some byte is neither a piece's nor padding */
bool assembly_find(const vir::Function *f, const vir::Block &here,
                   const uint8_t *escaped, const Pieces &pieces,
                   const vir::alias::SlotRange &range, uint32_t *scans,
                   Assembly *assembly)
{
    std::array<bool, 8> has = {};

    if (range.size != 2 && range.size != 4 && range.size != 8)
        return false;
    for (uint32_t k = 0; k < pieces.count; k++) {
        const vir::alias::SlotRange &held = pieces.held[k].range;
        const int64_t at = held.offset - range.offset;

        if (held.slot != range.slot || held.size > 4 || at < 0 ||
            at + static_cast<int64_t>(held.size) >
                static_cast<int64_t>(range.size))
            continue;
        assembly->pieces[assembly->count++] = k;
        for (uint64_t i = 0; i < held.size; i++)
            has[static_cast<uint64_t>(at) + i] = true;
    }
    if (assembly->count < 2)
        return false;
    for (uint64_t i = 0; i < range.size;) {
        uint64_t end = i;

        while (end < range.size && !has[end])
            end++;
        if (end == i) {
            i++;
            continue;
        }
        if (!*scans)
            return false;
        --*scans;
        if (!never_written(f, here, escaped,
                           {.slot = range.slot,
                            .offset = range.offset + static_cast<int64_t>(i),
                            .size = end - i}))
            return false;
        i = end;
    }
    return true;
}

/* the pieces shifted to their places and or'ed: what `load` reads */
uint32_t assembly_value(const HalfBuilder &make, const Pieces &pieces,
                        const vir::alias::SlotRange &range,
                        const Assembly &assembly, const vir::Insn &load)
{
    vir::Type whole = vir::Type::I64;
    uint32_t sum = 0;

    if (range.size == 4 || load.type == vir::Type::I32)
        whole = vir::Type::I32;
    for (uint32_t i = 0; i < assembly.count; i++) {
        const Pieces::Piece &piece = pieces.held[assembly.pieces[i]];
        const auto shift =
            static_cast<uint32_t>(8 * (piece.range.offset - range.offset));
        uint32_t v = make.ed->resolve(piece.value);

        if (make.ed->f->insns[v].type == vir::Type::F32)
            v = make.as(v, vir::Type::I32);
        v = make.ed->insert(
            {.op = vir::Op::Ext,
             .type = whole,
             .flags = static_cast<uint16_t>(std::countr_zero(piece.range.size)),
             .a = v},
            make.at);
        if (shift)
            v = make.insn(vir::Op::Shl, whole, v,
                          make.insn(vir::Op::Iconst, whole, 0, shift, 0), 0);
        if (sum)
            v = make.insn(vir::Op::Or, whole, sum, v, 0);
        sum = v;
    }
    if (range.size == 2 && (load.flags & vir::VirInsnFlagMs))
        sum = make.ed->insert({.op = vir::Op::Ext,
                               .type = whole,
                               .flags = vir::VirInsnFlagMs | 1U,
                               .a = sum},
                              make.at);
    return make.as(sum, load.type);
}

/* whether pair-loads follows a value of this type, or makes one */
bool piece_type(vir::Type type, uint64_t size)
{
    if (vir::type_is_vector(type))
        return vir::type_size(type) == size && size >= 16;
    return size == vir::type_size(type) &&
           (type == vir::Type::F32 || type == vir::Type::I32 ||
            type == vir::Type::F64 || type == vir::Type::I64);
}

/* two bytes extended to an integer: two bools returned in a register */
bool loads_two_bytes(const vir::Insn &load)
{
    return (load.type == vir::Type::I32 || load.type == vir::Type::I64) &&
           VIR_INSN_FLAG_WIDTH_LOG2(load.flags) == 1;
}

/* follows block b's instructions; with ed, writes the block again with its pair loads made of
   the pieces; how many there are.  `pieces` is any block's: only its room is used */
uint32_t block_pairs(const vir::Function *f, const vir::Block &b,
                     const uint8_t *escaped, uint32_t *scans, Pieces &pieces,
                     vir::Editor *ed)
{
    uint32_t pairs = 0;

    pieces.count = pieces.next = 0;

    for (uint32_t i = b.first; i < b.first + b.insn_count; i++) {
        const vir::Insn in = f->insns[i];
        vir::alias::SlotRange range = {};
        const bool followed =
            vir::alias::slot_access(f, &in, &range) &&
            range.slot < f->slot_count && !escaped[range.slot] &&
            !(f->slot[range.slot].flags & vir::VirSlotFlagPinned);
        const PieceReader reader = {
            .f = f, .pieces = pieces, .make = {.ed = ed, .at = i}};

        if (followed && in.op == vir::Op::Load) {
            if (piece_type(in.type, range.size) &&
                !(in.flags & vir::VirInsnFlagVol) && reader.known(range)) {
                pairs++;
                if (ed)
                    ed->replace(i, reader.value(range, in.type));
                continue;
            }
            const vir::alias::SlotRange low = half_of(range, false);
            if (vir::type_is_vector(in.type) && range.size == 16 &&
                !(in.flags & vir::VirInsnFlagVol) && reader.known(low) &&
                *scans && --*scans &&
                never_written(f, b, escaped, half_of(range, true))) {
                pairs++;
                if (ed) {
                    const uint32_t half = reader.value(low, vir::Type::F64);
                    ed->replace(i,
                                reader.make.vector_pair(half, half, in.type));
                }
                continue;
            }
            Assembly assembly;
            if ((piece_type(in.type, range.size) || loads_two_bytes(in)) &&
                !(in.flags & vir::VirInsnFlagVol) &&
                assembly_find(f, b, escaped, pieces, range, scans, &assembly)) {
                pairs++;
                if (ed)
                    ed->replace(i, assembly_value(reader.make, pieces, range,
                                                  assembly, in));
                continue;
            }
        } else if (followed) {
            pieces.written(range);
            if (in.op == vir::Op::Store && !(in.flags & vir::VirInsnFlagVol) &&
                (piece_type(f->insns[in.b].type, range.size) ||
                 (range.size <= 4 && (f->insns[in.b].type == vir::Type::I32 ||
                                      f->insns[in.b].type == vir::Type::I64))))
                pieces.add(range, in.b);
        }
        if (ed)
            ed->copy(i);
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
    uint32_t first = 0, scans = PADDING_SCANS;
    Pieces pieces;
    while (first < block_count &&
           !block_pairs(f, f->blocks[first], escaped, &scans, pieces, nullptr))
        first++;
    if (first == block_count)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = first; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        if (!block_pairs(f, old, escaped, &scans, pieces, nullptr))
            continue;
        ed.block_restart(b);
        ctx->changes += block_pairs(f, old, escaped, &scans, pieces, &ed);
    }
    return ed.finish();
}

} // namespace vir
