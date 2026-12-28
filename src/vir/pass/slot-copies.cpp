/*
 * slot-copies: a memcpy into or out of a slot that is one register's bytes becomes a load and a
 * store.
 *
 *     memcpy $s, p, 32                  v0:i64x4 = load.8 p
 *     v1:i64x4 = load.8 $s      =>      store.8 $s, v0
 *                                       v1:i64x4 = load.8 $s
 *
 * What a small class's copy is, and what a C or C++ load from unaligned memory is
 * (memcpy(&v, p, sizeof v)): slot promotion takes loads and stores, not a memcpy, so the object
 * stayed in memory, and all that was computed from it was read back from there.  It runs in
 * front of `promote`.
 *
 *   - 1, 2, 4 or 8 bytes: an integer, or the float the slot is accessed as at that place;
 *   - a whole number of vectors, at most PIECES_MAX: the slot tells the type, a load or a store
 *     of a vector at a slotaddr with all its bytes in the copied range and a whole number of
 *     vectors from its start.  A function that uses the type has it, so no target is asked;
 *   - at most FIELD_BYTES of a slot whose address is only an access's or a copy's: a load and a
 *     store of each field, the bytes one load or store reads or writes (a pointer, a length and a
 *     flag; two doubles a class is returned in).  Fields that overlap have no such copy, nor
 *     have more than NARROW_MAX that are all of 1 or 2 bytes, the elements of a vector.  The
 *     bytes no access names go eight, four, two or one at a time.  Of a copy between two such
 *     slots both tell their fields, and an object copied on has those it was stored as.  One copy as a vector is shorter, but it waits for the stores
 *     of the fields to reach the cache, some 15 cycles, and it keeps the slot in memory.
 *
 * The source may be one of several slots, chosen by a select or a block parameter (`c ? a : b` of
 * two objects): then all of them tell the fields, and slot-address-loads chooses between values.
 *
 * A pinned slot's copy stays as the source wrote it (SPEC-vir.md 6.4a).
 */
#include <string.h>

#include <algorithm>
#include <array>
#include <bit>

#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint64_t PIECES_MAX = 4, FIELDS_MAX = 16, NARROW_MAX = 8,
                   FIELD_BYTES = 64;

/* the widest access of a slot as a vector or a float (Void: none), at `offset` */
struct SlotAccess {
    vir::Type type;
    uint8_t lane_log2;
    int64_t offset;
    bool
        shared; /* the slot's address is used as another operand, or volatile */
};

/* the first FIELD_BYTES bytes of a slot, a bit a byte */
struct SlotFields {
    uint64_t starts;  /* an access starts here, or one ended before */
    uint64_t insides; /* an access has this byte and the one before */
    uint64_t accessed;
    uint64_t floats; /* a float or a double starts here */
};

/* what a copy becomes: a load and a store each */
struct Piece {
    vir::Type type;
    uint8_t lane_log2;
    int64_t at;
};
struct Pieces {
    uint32_t count;
    std::array<Piece, FIELDS_MAX> piece;
};

/* the slots a copy may read, each at the offset of its first byte */
struct Sources {
    std::array<vir::alias::SlotRange, 8> range = {};
    uint32_t count = 0;
    bool chosen = false; /* by a select or a block parameter */
};

/* the block of each block parameter, and the blocks, as they were before the first edit: a block
   being written again says nothing of its parameters (the instructions themselves stay) */
thread_local uint32_t *parameter_block;
thread_local vir::Block *blocks_before;
thread_local SlotAccess *slot_accesses;
thread_local SlotFields *slot_fields;

uint64_t bytes_of(const SlotAccess &access)
{
    if (vir::type_is_vector(access.type))
        return vir::type_size(access.type);
    return uint64_t{1} << access.lane_log2;
}

uint64_t bits_below(uint64_t n)
{
    if (n >= FIELD_BYTES)
        return ~uint64_t{0};
    return (uint64_t{1} << n) - 1;
}

/* the bits of `bits` from byte `from` on, at byte `to` */
uint64_t bits_moved(uint64_t bits, uint64_t from, uint64_t to)
{
    if (from >= FIELD_BYTES || to >= FIELD_BYTES)
        return 0;
    return bits >> from << to;
}

void field_add(SlotFields &fields, vir::Type type, uint64_t from, uint64_t size)
{
    const uint64_t end = from + size;
    if (from >= FIELD_BYTES)
        return;
    const uint64_t bytes = bits_below(end) & ~bits_below(from);
    fields.accessed |= bytes;
    fields.starts |= uint64_t{1} << from;
    fields.insides |= bytes & ~(uint64_t{1} << from);
    if (end < FIELD_BYTES)
        fields.starts |= uint64_t{1} << end;
    if (type == vir::Type::F32 || type == vir::Type::F64)
        fields.floats |= uint64_t{1} << from;
}

bool is_constant_store(const vir::Function *f, const vir::Insn &in)
{
    return in.op == vir::Op::Store && in.b < f->constant_count;
}

/* whether the bytes are part of one field that has more */
bool field_inside(const SlotFields &fields, uint64_t from, uint64_t size)
{
    const uint64_t end = from + size;
    if (end >= FIELD_BYTES)
        return false;
    const uint64_t behind_first = bits_below(end) & ~bits_below(from + 1);
    return !(fields.starts & behind_first) &&
           (fields.insides & behind_first) == behind_first &&
           ((fields.insides >> from & 1) || (fields.insides >> end & 1)) &&
           !(fields.starts & fields.insides &
             (uint64_t{1} << from | uint64_t{1} << end));
}

/* marks the slots whose address instruction i uses for more than an access or a copy */
void uses_find(vir::Function *f, uint32_t i)
{
    const vir::Insn &in = f->insns[i];

    vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        const bool copied = in.op == vir::Op::Memcpy && it.pos <= 1;
        const bool address =
            !it.pos && (in.op == vir::Op::Load || in.op == vir::Op::Store ||
                        in.op == vir::Op::Memset);
        uint32_t slot = 0;
        int64_t offset = 0;

        if (!copied && !address &&
            vir::alias::slot_address(f, *o, &slot, &offset) &&
            slot < f->slot_count)
            slot_accesses[slot].shared = true;
    }
}

void slot_accesses_find(vir::Function *f)
{
    for (uint32_t s = 0; s < f->slot_count; s++)
        slot_accesses[s] = {.type = vir::Type::Void,
                            .lane_log2 = 0,
                            .offset = 0,
                            .shared = false};
    memset(slot_fields, 0, f->slot_count * sizeof(SlotFields));
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        uses_find(f, i);
        vir::alias::SlotRange range = {};
        vir::Type type = in.type;

        if (in.op == vir::Op::Store)
            type = f->insns[in.b].type;
        else if (in.op != vir::Op::Load)
            continue;
        if (!vir::alias::slot_access(f, &in, &range) ||
            range.slot >= f->slot_count ||
            f->slot[range.slot].flags & vir::VirSlotFlagPinned)
            continue;
        SlotAccess &known = slot_accesses[range.slot];
        if (in.flags & vir::VirInsnFlagVol) {
            known.shared = true;
            continue;
        }
        if (!is_constant_store(f, in))
            field_add(slot_fields[range.slot], type,
                      static_cast<uint64_t>(range.offset), range.size);
        if (!vir::type_is_vector(type) && type != vir::Type::F32 &&
            type != vir::Type::F64)
            continue;
        if (known.type != vir::Type::Void && bytes_of(known) >= range.size)
            continue;
        known.type = type;
        known.lane_log2 = static_cast<uint8_t>(in.flags & 3);
        known.offset = range.offset;
    }
    /* a constant stored into part of a field is no field of its own: the byte an empty
       std::optional writes where its value would be */
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        vir::alias::SlotRange range = {};
        if (!is_constant_store(f, in) || in.flags & vir::VirInsnFlagVol ||
            !vir::alias::slot_access(f, &in, &range) ||
            range.slot >= f->slot_count ||
            f->slot[range.slot].flags & vir::VirSlotFlagPinned)
            continue;
        const auto from = static_cast<uint64_t>(range.offset);
        if (!field_inside(slot_fields[range.slot], from, range.size))
            field_add(slot_fields[range.slot], f->insns[in.b].type, from,
                      range.size);
    }
}

/* slot `to` has the fields of the bytes copied into it from `from`; whether that told anything new.  Where
   the two do not go together the source's are taken: the copy writes all of these bytes, so what
   is read behind it are the source's stores */
bool fields_pass(const vir::alias::SlotRange &from,
                 const vir::alias::SlotRange &to)
{
    const auto at = static_cast<uint64_t>(to.offset),
               source_at = static_cast<uint64_t>(from.offset);

    if (from.offset < 0 || to.offset < 0 || from.slot == to.slot ||
        source_at + from.size > FIELD_BYTES || at + to.size > FIELD_BYTES ||
        slot_accesses[from.slot].shared || slot_accesses[to.slot].shared)
        return false;
    const SlotFields &source = slot_fields[from.slot];
    SlotFields &fields = slot_fields[to.slot];
    const uint64_t copied = bits_below(at + to.size) & ~bits_below(at);
    uint64_t ends = uint64_t{1} << at;
    if (at + to.size < FIELD_BYTES)
        ends |= uint64_t{1} << (at + to.size);
    uint64_t source_ends = uint64_t{1} << source_at;
    if (source_at + from.size < FIELD_BYTES)
        source_ends |= uint64_t{1} << (source_at + from.size);
    SlotFields passed = {
        .starts = bits_moved(source.starts, source_at, at) & copied,
        .insides = bits_moved(source.insides, source_at, at) & copied,
        .accessed = bits_moved(source.accessed, source_at, at) & copied,
        .floats = bits_moved(source.floats, source_at, at) & copied};

    /* (an access across an end of the copy; fields that overlap in the source already) */
    if (!passed.accessed || (source.insides & source_ends) ||
        (fields.insides & ends) || (passed.starts & passed.insides))
        return false;
    const SlotFields before = fields;
    if ((fields.starts | passed.starts) & (fields.insides | passed.insides) &
        copied) {
        fields.starts = (fields.starts & ~copied) | ends;
        fields.insides &= ~copied;
        fields.accessed &= ~copied;
        fields.floats &= ~copied;
    }
    fields.starts |= passed.starts;
    fields.insides |= passed.insides;
    fields.accessed |= passed.accessed;
    fields.floats |= passed.floats;
    return memcmp(&before, &fields, sizeof fields) != 0;
}

/* `to` holds the bytes of `from`, one copied into the other: a vector that one is accessed as is one in
   the other; whether that told anything new */
bool vector_passes(const vir::alias::SlotRange &from,
                   const vir::alias::SlotRange &to)
{
    const SlotAccess &access = slot_accesses[from.slot];
    SlotAccess &known = slot_accesses[to.slot];

    if (!vir::type_is_vector(access.type) || from.slot == to.slot ||
        !vir::alias::covers(from, {.slot = from.slot,
                                   .offset = access.offset,
                                   .size = bytes_of(access)}))
        return false;
    if (vir::type_is_vector(known.type) && bytes_of(known) >= bytes_of(access))
        return false;
    known.type = access.type;
    known.lane_log2 = access.lane_log2;
    known.offset = access.offset - from.offset + to.offset;
    return true;
}

/* an object copied from slot to slot has one set of fields: those of the first, which its stores
   tell, in all of them; and it is a vector in all when it is one in any */
void fields_follow_copies(vir::Function *f)
{
    constexpr uint32_t ROUNDS_MAX = 4;
    bool again = true;

    for (uint32_t round = 0; round < ROUNDS_MAX && again; round++) {
        again = false;
        for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
            const vir::Insn &in = f->insns[i];
            vir::alias::SlotRange from = {}, to = {};
            int64_t length = 0;

            if (in.op != vir::Op::Memcpy ||
                !vir::alias::memcpy_length(f, &in, &length) ||
                !vir::alias::slot_address(f, in.a, &to.slot, &to.offset) ||
                !vir::alias::slot_address(f, in.b, &from.slot, &from.offset) ||
                to.slot >= f->slot_count || from.slot >= f->slot_count)
                continue;
            from.size = to.size = static_cast<uint64_t>(length);
            again = fields_pass(from, to) || again;
            again = vector_passes(from, to) || again;
            again = vector_passes(to, from) || again;
        }
    }
}

/* what the copy of `copied` is made of, by the vector or the float of the slot there */
bool access_type(const vir::alias::SlotRange &copied, SlotAccess *out)
{
    const uint64_t length = copied.size;

    if (slot_accesses[copied.slot].type == vir::Type::Void)
        return false;
    *out = slot_accesses[copied.slot];
    const uint64_t size = bytes_of(*out);
    if (!vir::type_is_vector(out->type) && size != length)
        return false;
    const vir::alias::SlotRange access = {
        .slot = copied.slot, .offset = out->offset, .size = size};
    return length % size == 0 && length / size <= PIECES_MAX &&
           vir::alias::covers(copied, access) &&
           static_cast<uint64_t>(out->offset - copied.offset) % size == 0;
}

/* adds the fields of the bytes in `copied`, the first at byte 0; chosen: the slot's address is
   an operand of what chose it, and the other uses do not matter */
void fields_add(const vir::alias::SlotRange &copied_range, bool chosen,
                SlotFields *out)
{
    const uint32_t slot = copied_range.slot;
    const int64_t offset = copied_range.offset;
    const uint64_t length = copied_range.size;

    if ((slot_accesses[slot].shared && !chosen) || offset < 0 ||
        static_cast<uint64_t>(offset) + length > FIELD_BYTES)
        return;
    const SlotFields &fields = slot_fields[slot];
    const auto from = static_cast<uint64_t>(offset);
    const uint64_t copied = bits_below(length);
    out->starts |= bits_moved(fields.starts, from, 0) & copied;
    out->insides |= bits_moved(fields.insides, from, 0) & copied;
    out->accessed |= bits_moved(fields.accessed, from, 0) & copied;
    out->floats |= bits_moved(fields.floats, from, 0) & copied;
    /* (an access across the end of the copy) */
    if (from + length < FIELD_BYTES && fields.insides & uint64_t{1}
                                                            << (from + length))
        out->insides |= 1;
}

/* the copy of `length` bytes as its fields; false: they overlap, or are too many */
bool fields_split(const SlotFields &fields, uint64_t length, Pieces *out)
{
    const uint64_t starts = fields.starts | 1;

    bool narrow = true;

    out->count = 0;
    if (!fields.accessed || starts & fields.insides)
        return false;
    for (uint64_t at = 0; at < length;) {
        const uint64_t later = starts & ~bits_below(at + 1);
        uint64_t size = length - at;
        if (later)
            size = std::min(
                size, static_cast<uint64_t>(std::countr_zero(later)) - at);
        const bool accessed = fields.accessed >> at & 1;
        if (!accessed) {
            size = std::min(std::bit_floor(size), uint64_t{8});
            while (at % size)
                size /= 2;
        }
        if (size > 8 || !std::has_single_bit(size) || out->count == FIELDS_MAX)
            return false;
        vir::Type type = vir::Type::I32;
        const bool is_float = fields.floats >> at & 1;
        if (is_float && size == 4)
            type = vir::Type::F32;
        else if (is_float)
            type = vir::Type::F64;
        else if (size == 8)
            type = vir::Type::I64;
        out->piece[out->count++] = {
            .type = type,
            .lane_log2 = static_cast<uint8_t>(std::countr_zero(size)),
            .at = static_cast<int64_t>(at)};
        narrow = narrow && size < 4;
        at += size;
    }
    /* (more bytes or halves alone are a vector's elements: merge-slot-stores makes one of them) */
    return !narrow || out->count <= NARROW_MAX;
}

bool slot_pinned(const vir::Function *f, uint32_t v)
{
    uint32_t slot = 0;
    int64_t offset = 0;

    return vir::alias::slot_address(f, v, &slot, &offset) &&
           f->slot[slot].flags & vir::VirSlotFlagPinned;
}

/* the slots v + distance may be the address of, a pointer that is nothing else; false: it may */
bool sources_find(const vir::Function *f, uint32_t v, int64_t distance,
                  uint64_t length, int depth, Sources *out)
{
    constexpr int DEPTH_MAX = 4;
    uint32_t slot = 0;
    int64_t offset = 0;

    if (v >= f->insn_count)
        return false;
    if (vir::alias::slot_address(f, v, &slot, &offset)) {
        if (slot >= f->slot_count || out->count == out->range.size() ||
            f->slot[slot].flags & vir::VirSlotFlagPinned)
            return false;
        out->range[out->count++] = {
            .slot = slot, .offset = offset + distance, .size = length};
        return true;
    }
    const vir::Insn &in = f->insns[v];
    if (depth == DEPTH_MAX)
        return false;
    if (in.op == vir::Op::Ptradd &&
        vir::alias::integer_constant(f, in.b, &offset) && offset >= 0 &&
        offset < static_cast<int64_t>(FIELD_BYTES))
        return sources_find(f, in.a, distance + offset, length, depth + 1, out);
    if (in.op == vir::Op::Select) {
        out->chosen = true;
        return sources_find(f, in.b, distance, length, depth + 1, out) &&
               sources_find(f, in.c, distance, length, depth + 1, out);
    }
    if (in.op != vir::Op::Bparam)
        return false;
    const vir::Block &merge = blocks_before[parameter_block[v]];
    out->chosen = true;
    for (uint32_t k = 0; k < merge.predecessor_count; k++) {
        const vir::Block &from =
            blocks_before[f->extra[merge.predecessor_first + k]];
        const vir::Insn &end = f->insns[from.first + from.insn_count - 1];
        if (end.op != vir::Op::Br ||
            !sources_find(f, f->extra[end.c + (v - merge.first)], distance,
                          length, depth + 1, out))
            return false;
    }
    return merge.predecessor_count != 0;
}

/* the pieces the copy `in` goes through; false: it stays a memcpy */
bool copy_pieces(const vir::Function *f, const vir::Insn &in, Pieces *out)
{
    int64_t length = 0;

    if (in.op != vir::Op::Memcpy || vir::is_volatile(in) ||
        !vir::alias::integer_constant(f, in.c, &length) || length <= 0)
        return false;
    const auto bytes = static_cast<uint64_t>(length);
    if (slot_pinned(f, in.a) || slot_pinned(f, in.b))
        return false;
    Sources to, from;
    if (vir::alias::slot_address(f, in.a, &to.range[0].slot,
                                 &to.range[0].offset)) {
        to.range[0].size = bytes;
        to.count = 1;
    }
    if (!sources_find(f, in.b, 0, bytes, 0, &from))
        from.count = 0;
    if (!to.count && !from.count)
        return false;
    /* (a slot used as a vector decides, whichever side it is) */
    SlotAccess access = {}, other = {};
    bool whole = false;
    for (const Sources *side : {&from, &to})
        for (uint32_t k = 0; k < side->count; k++)
            if (access_type(side->range[k], &other) &&
                (!whole || vir::type_is_vector(other.type))) {
                access = other;
                whole = true;
            }
    if (!whole) {
        SlotFields fields = {};
        if (bytes <= FIELD_BYTES)
            for (const Sources *side : {&to, &from})
                for (uint32_t k = 0; k < side->count; k++)
                    fields_add(side->range[k], side->chosen, &fields);
        /* (a point of two floats is one register: slot-halves gives it one width) */
        const bool point = bytes == 8 && fields.floats == 0x11;
        if (!point && fields_split(fields, bytes, out))
            return true;
        if (bytes > 8 || !std::has_single_bit(bytes))
            return false;
        access.type = vir::Type::I32;
        if (bytes == 8)
            access.type = vir::Type::I64;
        access.lane_log2 = static_cast<uint8_t>(std::countr_zero(bytes));
    }
    const uint64_t size = bytes_of(access);
    out->count = static_cast<uint32_t>(bytes / size);
    for (uint32_t k = 0; k < out->count; k++)
        out->piece[k] = {.type = access.type,
                         .lane_log2 = access.lane_log2,
                         .at = static_cast<int64_t>(k * size)};
    return true;
}

/* the alignment a piece has in bytes aligned by `align` (log2 both) */
uint32_t piece_align(uint32_t align, int64_t at)
{
    if (!at)
        return align;
    return std::min(align, static_cast<uint32_t>(
                               std::countr_zero(static_cast<uint64_t>(at))));
}

/* (a memcpy's sides are the same bytes or apart: each piece is read before a write reaches it) */
void copy_replace(vir::Editor &ed, uint32_t q, const Pieces &pieces)
{
    const vir::Insn in = ed.f->insns[q];

    for (uint32_t k = 0; k < pieces.count; k++) {
        const Piece &piece = pieces.piece[k];
        const uint32_t to_align = piece_align(in.flags >> 4 & 15, piece.at);
        const uint32_t from_align = piece_align(in.flags >> 8 & 15, piece.at);
        uint32_t from = vir::address_past(ed, ed.resolve(in.b), piece.at, q);
        uint32_t value =
            ed.insert(vir::Insn{.op = vir::Op::Load,
                                .type = piece.type,
                                .flags = static_cast<uint16_t>(piece.lane_log2 |
                                                               from_align << 4),
                                .a = from},
                      q);
        ed.insert(
            vir::Insn{
                .op = vir::Op::Store,
                .type = vir::Type::Void,
                .flags = static_cast<uint16_t>(piece.lane_log2 | to_align << 4),
                .a = vir::address_past(ed, ed.resolve(in.a), piece.at, q),
                .b = value},
            q);
    }
}

} // namespace

bool slot_copies_run(vir::Function *f, vir::PassContext *ctx)
{
    bool copies = false;
    Pieces pieces = {};

    for (uint32_t i = f->constant_count; i < f->insn_count && !copies; i++)
        copies = f->insns[i].op == vir::Op::Memcpy;
    if (!copies)
        return false;
    if (!slot_accesses)
        slot_accesses = static_cast<SlotAccess *>(port::vreserve(
            static_cast<size_t>(vir::MAX_SLOT) * sizeof(SlotAccess),
            "vir: slot-copies"));
    if (!slot_fields)
        slot_fields = static_cast<SlotFields *>(port::vreserve(
            static_cast<size_t>(vir::MAX_SLOT) * sizeof(SlotFields),
            "vir: slot-copies' fields"));
    if (!parameter_block)
        parameter_block = static_cast<uint32_t *>(
            port::vreserve(static_cast<size_t>(vir::MAX_INS) * sizeof(uint32_t),
                           "vir: slot-copies' parameters"));
    if (!blocks_before)
        blocks_before = static_cast<vir::Block *>(port::vreserve(
            static_cast<size_t>(vir::MAX_BLK) * sizeof(vir::Block),
            "vir: slot-copies' blocks"));
    if (!vir::cfg_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        blocks_before[b] = f->blocks[b];
        for (uint32_t k = 0; k < f->blocks[b].parameter_count; k++)
            parameter_block[f->blocks[b].first + k] = b;
    }
    slot_accesses_find(f);
    fields_follow_copies(f);

    const uint32_t block_count = f->block_count;
    uint32_t changed = 0;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t i = old.first; i < old.first + old.insn_count && !here;
             i++)
            here = copy_pieces(f, f->insns[i], &pieces);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (copy_pieces(f, f->insns[i], &pieces)) {
                copy_replace(ed, i, pieces);
                changed++;
            } else {
                ed.copy(i);
            }
        }
    }
    if (!changed)
        return false;
    ctx->changes += changed;
    return ed.finish();
}

} // namespace vir
