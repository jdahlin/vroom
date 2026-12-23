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

/* the last stores of 4, 8 or 16 bytes to private slots that nothing has overwritten */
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

bool is_constant(const vir::Insn &in)
{
    return in.op == vir::Op::Iconst || in.op == vir::Op::Fconst;
}

/* the bytes of a load, made of the pieces: whether they are known, then (with ed) the value */
struct PieceReader {
    const vir::Function *f;
    const Pieces &pieces;
    vir::Editor *ed;
    uint32_t at; /* the load */

    uint32_t insn(vir::Op op, vir::Type type, uint32_t a, uint32_t b,
                  uint32_t c, uint16_t flags = 0) const
    {
        return ed->insert(
            vir::Insn{
                .op = op, .type = type, .flags = flags, .a = a, .b = b, .c = c},
            at);
    }
    uint32_t as(uint32_t v, vir::Type type) const
    {
        if (ed->f->insns[v].type == type)
            return v;
        return insn(vir::Op::Bitcast, type, v, 0, 0);
    }
    /* the 4 bytes of v in the low half of an i64, the high one 0 */
    uint32_t wide(uint32_t v) const
    {
        return insn(vir::Op::Ext, vir::Type::I64, as(v, vir::Type::I32), 0, 0,
                    2);
    }
    uint32_t pair(uint32_t low, uint32_t high, vir::Type type) const
    {
        const vir::Insn x = ed->f->insns[low], y = ed->f->insns[high];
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
    /* the vector of which v is a lane of 8 bytes, 0: none */
    uint32_t vector_of(uint32_t v, uint32_t *lane) const
    {
        const vir::Insn *in = &ed->f->insns[v];
        while (in->op == vir::Op::Bitcast &&
               !vir::type_is_vector(ed->f->insns[ed->resolve(in->a)].type))
            in = &ed->f->insns[ed->resolve(in->a)];
        if (in->op != vir::Op::Vextract || vir::type_size(in->type) != 8)
            return 0;
        *lane = in->b;
        v = ed->resolve(in->a);
        while (ed->f->insns[v].op == vir::Op::Bitcast)
            v = ed->resolve(ed->f->insns[v].a);
        return v;
    }
    /* two halves of 8 bytes as a vector */
    uint32_t vector_pair(uint32_t low, uint32_t high, vir::Type type) const
    {
        uint32_t first = 0, second = 0;
        const uint32_t whole = vector_of(low, &first);
        if (whole && !first && whole == vector_of(high, &second) && second)
            return as(whole, type);
        vir::Type lane = vir::Type::I64, made = vir::Type::I64x2;
        if (ed->f->insns[low].type == vir::Type::F64 ||
            ed->f->insns[high].type == vir::Type::F64)
            lane = vir::Type::F64, made = vir::Type::F64x2;
        low = as(low, lane);
        high = as(high, lane);
        uint32_t v = insn(vir::Op::Vsplat, made, low, 0, 0);
        if (low != high)
            v = insn(vir::Op::Vinsert, made, v, high, 1);
        return as(v, type);
    }
    /* `type`, narrower than the piece it is read from, at `offset` in it */
    uint32_t part(uint32_t v, vir::Type type, int64_t offset) const
    {
        vir::Type vector = vir::Type::F64x2;
        if (type == vir::Type::I64)
            vector = vir::Type::I64x2;
        else if (type == vir::Type::F32)
            vector = vir::Type::F32x4;
        else if (type == vir::Type::I32)
            vector = vir::Type::I32x4;
        const vir::Type from = ed->f->insns[v].type;
        uint32_t lane = 0;
        const uint32_t whole = vector_of(v, &lane);
        if (whole) { /* (a lane of that vector itself) */
            v = whole;
            offset += lane * int64_t{8};
        } else if (from == vir::Type::I64) {
            if (offset)
                v = insn(vir::Op::Lshr, from, v,
                         insn(vir::Op::Iconst, vir::Type::I64, 0, 32, 0), 0);
            return as(insn(vir::Op::Trunc, vir::Type::I32, v, 0, 0), type);
        } else if (from == vir::Type::F64)
            v = insn(vir::Op::Vsplat, vir::Type::F64x2, v, 0, 0);
        return insn(vir::Op::Vextract, type, as(v, vector),
                    static_cast<uint32_t>(offset) / vir::type_size(type), 0);
    }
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
            const uint32_t v = ed->resolve(pieces.held[k].value);
            if (pieces.held[k].range.size == range.size)
                return as(v, type);
            return part(v, type, range.offset - pieces.held[k].range.offset);
        }
        /* (a half in the type it was stored in: no move between register files) */
        vir::Type half = vir::Type::F32;
        if (range.size == 16)
            half = vir::Type::F64;
        std::array<uint32_t, 2> halves = {};
        for (uint32_t h = 0; h < 2; h++) {
            const vir::alias::SlotRange r = half_of(range, h);
            const uint32_t from = pieces.find(r);
            vir::Type t = half;
            if (from < pieces.count && pieces.held[from].range.size == r.size)
                t = f->insns[pieces.held[from].value].type;
            halves[h] = value(r, t);
        }
        if (range.size == 16)
            return vector_pair(halves[0], halves[1], type);
        return pair(halves[0], halves[1], type);
    }
};

/* whether pair-loads follows a value of this type, or makes one */
bool piece_type(vir::Type type, uint64_t size)
{
    if (vir::type_is_vector(type))
        return vir::type_size(type) == 16 && size == 16;
    return size == vir::type_size(type) &&
           (type == vir::Type::F32 || type == vir::Type::I32 ||
            type == vir::Type::F64 || type == vir::Type::I64);
}

/* follows block b's instructions; with ed, writes the block again with its pair loads made of
   the pieces; how many there are */
uint32_t block_pairs(const vir::Function *f, const vir::Block &b,
                     const uint8_t *escaped, vir::Editor *ed)
{
    Pieces pieces;
    uint32_t pairs = 0;

    for (uint32_t i = b.first; i < b.first + b.insn_count; i++) {
        const vir::Insn in = f->insns[i];
        vir::alias::SlotRange range = {};
        const bool followed =
            vir::alias::slot_access(f, &in, &range) &&
            range.slot < f->slot_count && !escaped[range.slot] &&
            !(f->slot[range.slot].flags & vir::VirSlotFlagPinned);
        const PieceReader reader = {
            .f = f, .pieces = pieces, .ed = ed, .at = i};

        if (followed && in.op == vir::Op::Load) {
            if (piece_type(in.type, range.size) &&
                !(in.flags & vir::VirInsnFlagVol) && reader.known(range)) {
                pairs++;
                if (ed)
                    ed->replace(i, reader.value(range, in.type));
                continue;
            }
        } else if (followed) {
            pieces.written(range);
            if (in.op == vir::Op::Store && !(in.flags & vir::VirInsnFlagVol) &&
                piece_type(f->insns[in.b].type, range.size))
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
