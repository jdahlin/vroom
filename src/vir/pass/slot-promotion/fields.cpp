/*
 * fields.cpp: the fields of the slots, by what reads and writes them.
 *
 * Accesses that overlap are a group, which becomes one value or several (Group):
 *   - integers within 8 bytes, written whole as well as in parts, are one mixed field, unless what is
 *     written whole is a constant or was put together of two halves (an object zeroed in one store, whose
 *     fields a loop then counts in: a merge at every step would be all that is left of it)
 *     (std::optional's engaged byte, stored as a byte and copied as a word; a pair's second int
 *     read from a copy of the pair, Stockfish's ExtMove): its carrier is i64 if it spans more
 *     than 4 bytes, else i32; a narrower store at byte d of it merges in as
 *     (old & ~(mask << 8d)) | (ext(v) << 8d), a narrower load reads it shifted right by 8d and
 *     truncated;
 *   - bytes that only the widest access writes are one value, and the others read parts of it;
 *   - else they are cut in halves, the halves in theirs, wherever a part is written by itself:
 *     a wider load joins the pieces, a wider store takes its value apart (a class of two floats
 *     travels as one f64, one of 16 bytes as two; a struct of a pointer, an int and a bool is
 *     returned in two registers).  Memory joins no two stores for a load: it waits for both to
 *     reach the cache, some 12 cycles;
 *   - but a vector of 16 bytes stays one value where halves or lanes of it are written (skvx's
 *     `v.lo = ...`, a float4 filled one member at a time): a store of a part inserts a lane.
 * What stays in memory: accesses that overlap in part; a vector that is written whole and
 * whose 4-byte integers are more than its lowest (Group::integers_cheap; not on arm64, where any
 * lane is read by one instruction, a byte of it with a shift more); a vector of
 * 32 or 64 bytes filled by less than 16 at a time (vector-elements finds what it is).
 */
#include <algorithm>
#include <bit>

#include "common/int128.h"
#include "internal.h"

namespace vir::slot_promotion
{

bool load_conversion(vir::Type st, vir::Type ty, uint32_t fl, vir::Op *op)
{
    uint32_t w = vir::insn_width_log2(fl);

    if (vir::type_is_vector(st) || vir::type_is_vector(ty)) {
        *op = vir::Op::Bitcast;
        if (st == ty)
            *op = vir::Op::Nop;
        return vir::type_is_vector(st) && vir::type_is_vector(ty);
    }
    /* a narrow load, or an i32 field read into i64, extends its stored bits */
    if (w < 2 || (fl & vir::VirInsnFlagMs) ||
        (w == 2 && st == vir::Type::I32 && ty == vir::Type::I64)) {
        *op = vir::Op::Ext;
        return st == vir::Type::I32 &&
               (ty == vir::Type::I32 || ty == vir::Type::I64);
    }
    if (st == ty)
        *op = vir::Op::Nop;
    else if (st == vir::Type::Ptr && ty == vir::Type::I64)
        *op = vir::Op::P2i;
    else if (st == vir::Type::I64 && ty == vir::Type::Ptr)
        *op = vir::Op::I2p;
    else if ((st == vir::Type::I32 && ty == vir::Type::F32) ||
             (st == vir::Type::F32 && ty == vir::Type::I32) ||
             (st == vir::Type::I64 && ty == vir::Type::F64) ||
             (st == vir::Type::F64 && ty == vir::Type::I64))
        *op = vir::Op::Bitcast;
    else
        return false;
    return true;
}

vir::Type load_carrier(const Field &g, const vir::Insn *in)
{
    if (g.mixed && g.type == vir::Type::I64 &&
        vir::insn_width_log2(in->flags) < 3)
        return vir::Type::I32;
    return g.type;
}

void field_keep(uint32_t k)
{
    const Field &g = state.fields[k];

    state.fields[k].stays = true;
    if (!g.group)
        return;
    for (uint32_t j = state.slot_first[g.range.slot]; j;
         j = state.fields[j - 1].next)
        if (state.fields[j - 1].group == g.group)
            state.fields[j - 1].stays = true;
}

namespace
{

/* fields of one slot that overlap, by offset */
struct Group {
    uint32_t *member = nullptr;
    uint32_t count = 0;
    uint32_t *field_count = nullptr; /* of the function */
    vir::alias::SlotRange range = {};
    bool has_float = false, has_double = false, has_pointer = false,
         has_integer = false;
    bool has_narrow = false; /* an access of 1 or 2 bytes */
    bool narrow_written = false;
    bool integer_lanes = false; /* the target's (TargetTraits) */
    bool part_written = false;

    Field &at(uint32_t i) const
    {
        return state.fields[member[i]];
    }
    void keep() const
    {
        for (uint32_t i = 0; i < count; i++)
            at(i).stays = true;
    }
    /* a new field of these bytes, which no access has alone; UINT32_MAX: no room */
    uint32_t field_add(const vir::alias::SlotRange &bytes) const
    {
        if (*field_count == PROMOTE_FIELDS)
            return UINT32_MAX;
        const uint32_t k = (*field_count)++;
        state.fields[k] = Field{.range = bytes,
                                .type = vir::Type::Void,
                                .next = state.slot_first[bytes.slot]};
        state.slot_first[bytes.slot] = k + 1;
        return k;
    }
    void collect()
    {
        common::Int128 high = 0;

        range = at(0).range;
        for (uint32_t i = 0; i < count; i++) {
            const Field &g = at(i);
            high = std::max<common::Int128>(
                high,
                static_cast<common::Int128>(g.range.offset) + g.range.size);
            has_float |= g.has_float;
            has_double |= g.has_double;
            has_pointer |= g.has_pointer;
            has_integer |= g.has_integer;
            has_narrow |= g.range.size < 4;
            narrow_written |= g.written && g.range.size < 4;
        }
        range.size = static_cast<uint64_t>(
            high - static_cast<common::Int128>(range.offset));
        for (uint32_t i = 0; i < count; i++)
            part_written |= at(i).written && at(i).range.size < range.size;
    }
    /* one integer, which narrower ones are merged into and shifted out of */
    void make_mixed() const
    {
        const uint32_t k = field_add(range);

        if (k == UINT32_MAX) {
            keep();
            return;
        }
        Field &g = state.fields[k];
        g.mixed = true;
        g.type = vir::Type::I32;
        if (range.size > 4)
            g.type = vir::Type::I64;
        for (uint32_t i = 0; i < count; i++)
            at(i).into = k + 1;
    }
    /* the first access has all the bytes, and each of the others is one of its halves, a
       half's half, ... of `least` bytes or more */
    bool is_nested(uint64_t least) const
    {
        bool nested = at(0).range.size == range.size && range.size <= 64;

        for (uint32_t i = 0; i < count && nested; i++) {
            const vir::alias::SlotRange &g = at(i).range;
            nested =
                g.size >= least && std::has_single_bit(g.size) &&
                !((g.offset - range.offset) % static_cast<int64_t>(g.size));
        }
        return nested;
    }
    /* of a vector that is written whole, the integers of 4 bytes may be lanes: the lowest, which
       is read by one movd (_mm_cvtsi128_si32).  Any other is a shuffle more, and what a struct
       that was copied has there is cheaper loaded one by one */
    bool integers_cheap() const
    {
        if (integer_lanes)
            return true;
        for (uint32_t i = 0; i < count; i++)
            if (at(i).has_integer &&
                (at(i).written || at(i).range.offset != range.offset))
                return false;
        return true;
    }
    /* two of the accesses write the same bytes, and the wider one is best kept whole: it is read,
       or what it stores is not taken apart for nothing */
    bool is_written_twice() const
    {
        for (uint32_t i = 0; i < count; i++)
            for (uint32_t k = 0; k < i; k++) {
                const Field &a = at(i), &b = at(k);
                const Field &wider = a.range.size > b.range.size ? a : b;
                if (a.written && b.written &&
                    (wider.written_solid || wider.read) &&
                    vir::alias::overlap(a.range, b.range))
                    return true;
            }
        return false;
    }
    /* the first access's bytes are one value, and the others parts of it */
    void make_whole() const
    {
        Field &whole = at(0);

        whole.by_parts = true;
        whole.by_lanes = part_written;
        if (range.size == 8)
            whole.type = vir::Type::F64;
        for (uint32_t i = 1; i < count; i++)
            at(i).into = member[0] + 1;
    }
    bool cuts(const vir::alias::SlotRange &bytes) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (at(i).written && at(i).range.size < bytes.size &&
                vir::alias::covers(bytes, at(i).range))
                return true;
        return false;
    }
    /* the bytes in pieces, halved wherever a part is written by itself; false: no room */
    bool piece_make(vir::alias::SlotRange bytes, uint32_t group,
                    bool integers) const
    {
        if (cuts(bytes)) {
            bytes.size /= 2;
            if (!piece_make(bytes, group, integers))
                return false;
            bytes.offset += static_cast<int64_t>(bytes.size);
            return piece_make(bytes, group, integers);
        }
        uint32_t k = UINT32_MAX;
        for (uint32_t i = 0; i < count; i++)
            if (at(i).range.offset == bytes.offset &&
                at(i).range.size == bytes.size)
                k = member[i];
        if (k == UINT32_MAX)
            k = field_add(bytes);
        if (k == UINT32_MAX)
            return false;
        Field &piece = state.fields[k];
        piece.group = group;
        piece.integers = integers;
        piece.by_parts = !integers;
        for (uint32_t i = 0; i < count; i++) {
            Field &g = at(i);
            if (member[i] == k || !vir::alias::overlap(g.range, bytes))
                continue;
            if (g.range.size > bytes.size) {
                g.spread = true;
                g.group = group;
                piece.written |= g.written;
            } else {
                g.into = k + 1;
                piece.mixed = integers;
            }
        }
        if (piece.type != vir::Type::Void)
            return true;
        if (bytes.size == 32)
            piece.type = vir::Type::I64x4;
        else if (bytes.size == 16)
            piece.type = vir::Type::F64x2;
        else if (bytes.size == 8)
            piece.type = has_float ? vir::Type::F64 : vir::Type::I64;
        else
            piece.type = has_float ? vir::Type::F32 : vir::Type::I32;
        return true;
    }
    void settle(uint32_t group)
    {
        for (uint32_t i = 0; i < count; i++)
            if (at(i).stays) {
                keep();
                return;
            }
        collect();
        if (range.size <= 8 &&
            (!has_float || (has_narrow && !has_double && !has_pointer))) {
            /* (a pointer stored: its bytes are not taken apart) */
            for (uint32_t i = 0; i < count; i++)
                if (at(i).type == vir::Type::Ptr) {
                    keep();
                    return;
                }
            /* (written by its parts alone it is those: as one integer, each part's store would
               keep the others' old bytes, which are then alive wherever the slot is) */
            if (!part_written || !is_nested(1) || is_written_twice())
                make_mixed();
            else if (!piece_make(range, group, true))
                keep();
            return;
        }

        /* (a byte that is read is shifted out of its lane; one that is written is not merged) */
        uint64_t least = 4;
        if (integer_lanes && range.size == 16 && !narrow_written)
            least = 1;
        if (has_pointer || !is_nested(least) ||
            (range.size >= 16 && at(0).written && !integers_cheap())) {
            keep();
            return;
        }
        /* (a wide vector filled by elements: vector-elements finds what it is of them) */
        for (uint32_t i = 1; i < count && range.size > 16; i++)
            if (at(i).written && at(i).range.size < 16) {
                keep();
                return;
            }
        if (!part_written || (range.size == 16 && !has_integer)) {
            make_whole();
            return;
        }
        if (!piece_make(range, group, false))
            keep();
    }
};

/* what the fields that overlap are: one value or several */
void groups_settle(const vir::Function *f, uint32_t *field_count)
{
    const uint32_t count = *field_count;
    uint32_t groups = 0;

    for (uint32_t k = 0; k < count; k++)
        state.by_place[k] = k;
    std::sort(state.by_place, state.by_place + count,
              [](uint32_t x, uint32_t y) {
                  const vir::alias::SlotRange &a = state.fields[x].range,
                                              &b = state.fields[y].range;
                  if (a.slot != b.slot)
                      return a.slot < b.slot;
                  if (a.offset != b.offset)
                      return a.offset < b.offset;
                  return a.size > b.size;
              });
    for (uint32_t i = 0, end = 0; i < count; i = end) {
        const vir::alias::SlotRange first =
            state.fields[state.by_place[i]].range;
        common::Int128 high =
            static_cast<common::Int128>(first.offset) + first.size;

        for (end = i + 1; end < count; end++) {
            const vir::alias::SlotRange &next =
                state.fields[state.by_place[end]].range;
            if (next.slot != first.slot || next.offset >= high)
                break;
            high = std::max<common::Int128>(
                high, static_cast<common::Int128>(next.offset) + next.size);
        }
        if (end - i < 2 || state.bad[first.slot])
            continue;
        Group group = {.member = state.by_place + i,
                       .count = end - i,
                       .field_count = field_count,
                       .integer_lanes = vir::target_traits(f).integer_lanes};
        group.settle(++groups);
    }
    if (!groups)
        return;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const uint32_t fo = state.field_of[i];
        if (!fo || (fo & PROMOTE_MEMSET))
            continue;
        const Field &g = state.fields[fo - 1];
        if (g.into)
            state.field_of[i] = g.into;
        else if (g.spread)
            state.field_of[i] = PROMOTE_SPREAD | fo;
    }
    for (uint32_t s = 0; s < f->slot_count; s++) {
        uint32_t *link = &state.slot_first[s];
        while (*link) {
            Field &g = state.fields[*link - 1];
            if (g.into || g.spread) {
                g.stays = true; /* (no access is its own) */
                *link = g.next;
            } else {
                link = &g.next;
            }
        }
    }
}

} // namespace

static bool is_zero(const vir::Insn &in)
{
    return in.op == vir::Op::Iconst && !in.b && !in.c;
}

/* the parts of integer v are there without a shift or a mask: a constant, or two halves put together */
static bool is_in_parts(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    if (in.op == vir::Op::Iconst)
        return true;
    if (in.op != vir::Op::Or || in.type != vir::Type::I64)
        return false;
    const vir::Insn *low = &f->insns[in.a], *high = &f->insns[in.b];
    if (low->op == vir::Op::Shl)
        std::swap(low, high);
    return low->op == vir::Op::Ext && !(low->flags & vir::VirInsnFlagMs) &&
           high->op == vir::Op::Shl &&
           f->insns[high->b].op == vir::Op::Iconst && f->insns[high->b].b == 32;
}

uint32_t fields_find(const vir::Function *f, uint32_t *memset_count)
{
    uint32_t nf = 0, nm = 0;

    for (uint32_t i = 0; i < f->insn_count; i++)
        state.field_of[i] = 0;
    for (uint32_t s = 0; s < f->slot_count; s++)
        state.slot_first[s] = 0;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn *in = &f->insns[i];
        vir::alias::SlotRange r{};

        if ((in->op != vir::Op::Load && in->op != vir::Op::Store &&
             in->op != vir::Op::Memset) ||
            !vir::alias::slot_access(f, in, &r) || r.slot >= f->slot_count ||
            state.bad[r.slot])
            continue;
        if (in->op == vir::Op::Memset) { /* checked once the fields are known */
            if (nm == PROMOTE_FIELDS) {
                state.bad[r.slot] = 1;
                continue;
            }
            state.memsets[nm] = Memset{.insn = i, .range = r};
            state.field_of[i] = PROMOTE_MEMSET | nm++;
            continue;
        }
        vir::Type ty = vir::Type::Void;
        if (in->op == vir::Op::Store)
            ty = f->insns[in->b].type;
        /* a narrow store of an i64 (its truncation simplified away) holds its low bits */
        if (r.size <= 4 && ty == vir::Type::I64)
            ty = vir::Type::I32;
        uint32_t k = UINT32_MAX;
        for (uint32_t j = state.slot_first[r.slot]; j;
             j = state.fields[j - 1].next) {
            const Field &g = state.fields[j - 1];

            if (g.range.offset == r.offset && g.range.size == r.size) {
                k = j - 1;
                break;
            }
        }
        if (k == UINT32_MAX) {
            if (nf == PROMOTE_FIELDS) {
                state.bad[r.slot] = 1;
                continue;
            }
            k = nf++;
            state.fields[k] = Field{.range = r,
                                    .type = vir::Type::Void,
                                    .next = state.slot_first[r.slot]};
            state.slot_first[r.slot] = k + 1;
        }
        Field &g = state.fields[k];
        vir::Type used = in->type;
        if (in->op == vir::Op::Store) {
            used = f->insns[in->b].type;
            g.written = true;
            g.written_solid |= !is_in_parts(f, in->b);
        } else {
            g.read = true;
        }
        g.stays |= (in->flags & vir::VirInsnFlagVol) != 0;
        g.has_double |= used == vir::Type::F64;
        g.has_float |= used == vir::Type::F32 || used == vir::Type::F64;
        g.has_pointer |= used == vir::Type::Ptr;
        g.has_other_integer |= in->op == vir::Op::Store &&
                               ty == vir::Type::I64 &&
                               !is_zero(f->insns[in->b]);
        g.has_integer |= r.size <= 4 && used != vir::Type::F32;
        /* a vector field takes the type first stored; others are bitcast to and from it */
        if (r.size >= 16 && ty != vir::Type::Void) {
            if (!vir::type_is_vector(ty))
                g.stays = true;
            if (g.type != vir::Type::Void)
                ty = g.type;
        }
        if (ty != vir::Type::Void) {
            if (g.type != vir::Type::Void && g.type != ty) {
                if ((g.type == vir::Type::Ptr || g.type == vir::Type::I64) &&
                    (ty == vir::Type::Ptr || ty == vir::Type::I64))
                    /* a pointer and its integer; with no integer but 0, a pointer or null */
                    ty = g.has_other_integer ? vir::Type::I64 : vir::Type::Ptr;
                else if (((g.type == vir::Type::F64 && ty == vir::Type::I64) ||
                          (g.type == vir::Type::I64 && ty == vir::Type::F64)))
                    ty = g.type; /* (the other store is bitcast to it) */
                else
                    g.stays = true; /* stores of different types */
            }
            g.type = ty;
        }
        state.field_of[i] = k + 1;
    }
    groups_settle(f, &nf);
    /* a memset covers each field of its slot whole or not at all */
    for (uint32_t m = 0; m < nm; m++) {
        const vir::alias::SlotRange &r = state.memsets[m].range;

        for (uint32_t j = state.slot_first[r.slot]; j;
             j = state.fields[j - 1].next)
            if (vir::alias::covers(r, state.fields[j - 1].range))
                state.fields[j - 1].written = true;
            else if (vir::alias::overlap(r, state.fields[j - 1].range))
                field_keep(j - 1);
    }
    /* every load takes the field's type with one conversion at most */
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        uint32_t fo = state.field_of[i];
        const vir::Insn *in = &f->insns[i];

        if (!fo || (fo & (PROMOTE_MEMSET | PROMOTE_SPREAD)) ||
            in->op != vir::Op::Load)
            continue;
        Field &g = state.fields[fo - 1];
        vir::Op op{};

        if (g.stays || state.bad[g.range.slot])
            continue;
        if (g.by_parts) {
            if (g.type == vir::Type::Void && vir::type_is_vector(in->type))
                g.type = in->type;
            continue;
        }
        if (g.range.size >= 16) {
            /* only a memset writes it: zero, of the type the load reads */
            for (uint32_t m = 0; g.type == vir::Type::Void &&
                                 vir::type_is_vector(in->type) && m < nm;
                 m++)
                if (vir::alias::covers(state.memsets[m].range, g.range))
                    g.type = in->type;
            if (g.type == vir::Type::Void || !vir::type_is_vector(in->type))
                g.stays = true;
            continue;
        }
        if (g.type ==
            vir::Type::Void) { /* never stored: as the first load reads it */
            g.type = in->type;
            if (vir::insn_width_log2(in->flags) < 2 ||
                (in->flags & vir::VirInsnFlagMs))
                g.type = vir::Type::I32;
        }
        if (!load_conversion(load_carrier(g, in), in->type, in->flags, &op))
            g.stays = true;
    }
    *memset_count = nm;
    return nf;
}

} // namespace vir::slot_promotion
