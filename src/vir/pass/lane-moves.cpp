/*
 * lane-moves: a vector made of the lanes of one or two others is one shuffle of them
 * (`vshuffle`), not a store of each lane and a load of the whole.  x86-64's and
 * WebAssembly's.
 *
 *     store.8 $s, v                     v1:i64x2 = vshuffle v, v, 32, 32, 0, 1, ..., 13
 *     v0:i64 = load.2u $s
 *     store.2 $t, 0
 *     store.2 $t+2, v0           =>
 *     ... six more
 *     v1:i16x8 = load.2 $t
 *
 * {0, v[0], v[1], ..., v[6]} in a source, which is one pslldq.  Each lane costs a load and a
 * store, and the load of the whole waits for all the stores to reach the cache.
 *
 * The pass follows bytes, not lanes: for each value of a block and each byte of a slot whose
 * address goes nowhere (vir/alias.h: slots_escaping), which byte of which vector it is, or zero.
 * Shifts, masks, conversions and copies through other slots move them.  A vector loaded from a
 * slot, or put together by inserts, whose 16 bytes are all known and of at most two vectors is
 * made by a shuffle when x86-64 has an instruction or two for it (vir/byte-shuffle.h; WebAssembly's does any), and is
 * that vector itself when no byte has moved.
 *
 * Bytes loaded through a pointer are followed too, until something may write memory: a vector of
 * the 16 bytes that several loads read side by side, in any order, is one load and a shuffle.
 *
 *     v1:f32 = load.4 p                 v5:i32x4 = load.4 p
 *     v2:f32 = load.4 p+4               v6:i64x2 = vshuffle v5, v5, 8, ..., 15, 0, ..., 7
 *     ... p+8, p+12               =>    v7:f32x4 = bitcast v6
 *     store.4 $s, v3;  store.4 $s+4, v4;  store.4 $s+8, v1;  store.4 $s+12, v2
 *     v7:f32x4 = load.4 $s
 *
 * All 16 have to be read: no other byte is known to be there.
 *
 * A vector stored and read back with a scalar stored over one lane in between has that inserted.
 *
 * Four floats that are no bytes of a vector, inserted one after the other, are joined two by two
 * and then as halves (unpcklps twice, movlhps): the SSE2 insert of one float is four instructions (WebAssembly's
 * is one: they stay).
 *
 * One scalar inserted in every lane (_mm_set1_epi32 is a list of four) is its vsplat.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/byte-shuffle.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "halves.h"

namespace vir
{

namespace
{

/* where a byte is from: byte `at` of vector `value`, zero, or not known */
constexpr uint32_t FROM_UNKNOWN = UINT32_MAX, FROM_ZERO = UINT32_MAX - 1;
/* ... or byte `at` of what a pointer that is read through points to: this and the number of the
   block's MemoryBase */
constexpr uint32_t FROM_MEMORY = 1u << 31;
bool is_memory(uint32_t value)
{
    return value >= FROM_MEMORY && value < FROM_ZERO;
}

struct Origin {
    uint32_t value = FROM_UNKNOWN;
    uint32_t at = 0;
    /* in a slot: the scalar of 4 or 8 bytes that a store put here, + 1, and which byte of it */
    uint32_t scalar = 0, scalar_at = 0;
};
using Origins = std::array<Origin, 16>;

/* a slot's first 64 bytes, known when `round` is the follower's: one round is one block followed */
struct SlotBytes {
    std::array<Origin, 64> bytes = {};
    uint32_t round = 0;
};

/* a pointer loads of the block went through, and the offset of the first of them, which is `at`
   MIDDLE; good until something may write memory */
struct MemoryBase {
    static constexpr uint32_t MIDDLE = 1u << 16;
    uint32_t pointer = 0, number = 0;
    int64_t first = 0;
    uint16_t width = 0; /* of the narrowest load, as in its flags */
};

/* the instructions of a block that are followed: those after them are not known */
constexpr uint32_t VALUES = 8192;

struct Follower {
    const vir::Function *f = nullptr;
    const uint8_t *escaped = nullptr;
    Origins *values = nullptr;  /* of the block's instructions */
    SlotBytes *slots = nullptr; /* of the function's */
    vir::Block block = {};      /* as it was before the edit */
    uint32_t round = 0;
    bool shuffles_any_bytes = false; /* PassContext's */
    std::array<MemoryBase, 8> bases = {};
    uint32_t base_count = 0, base_number = 0;

    static bool is_whole_vector(vir::Type type)
    {
        return vir::type_is_vector(type) && vir::type_size(type) == 16;
    }
    static Origins itself(uint32_t v)
    {
        Origins out;
        for (uint32_t i = 0; i < 16; i++)
            out[i] = {.value = v, .at = i};
        return out;
    }
    Origins of(uint32_t v) const
    {
        const vir::Insn &in = f->insns[v];
        Origins out;

        if (v >= block.first && v < block.first + block.insn_count &&
            v - block.first < VALUES)
            return values[v - block.first];
        if (is_whole_vector(in.type))
            return itself(v);
        if (in.op == vir::Op::Iconst || in.op == vir::Op::Fconst) {
            const uint64_t bits = in.b | static_cast<uint64_t>(in.c) << 32;
            for (uint32_t i = 0; i < 8; i++)
                if (!(bits >> (8 * i) & 0xff))
                    out[i].value = FROM_ZERO;
        }
        return out;
    }
    /* the slot range an access of a followed slot touches */
    bool range_of(const vir::Insn &in, vir::alias::SlotRange *range) const
    {
        return vir::alias::slot_access(f, &in, range) && is_followed(*range);
    }
    bool is_followed(const vir::alias::SlotRange &range) const
    {
        return range.slot < f->slot_count && !escaped[range.slot] &&
               !(f->slot[range.slot].flags & vir::VirSlotFlagPinned) &&
               range.offset >= 0 && range.offset < 64;
    }
    /* the ranges of a memcpy, `to` with no slot when it is not a followed one */
    bool copy_of(const vir::Insn &in, vir::alias::SlotRange *to,
                 vir::alias::SlotRange *from) const
    {
        int64_t length = 0;
        if (!vir::alias::memcpy_length(f, &in, &length) ||
            !vir::alias::slot_address(f, in.a, &to->slot, &to->offset) ||
            !is_followed(*to))
            return false;
        to->size = from->size = static_cast<uint64_t>(length);
        if (!vir::alias::slot_address(f, in.b, &from->slot, &from->offset) ||
            !is_followed(*from))
            from->size = 0;
        return true;
    }
    /* `from` with size 0: nothing is known of what is copied */
    void copied(const vir::alias::SlotRange &to,
                const vir::alias::SlotRange &from) const
    {
        std::array<Origin, 64> bytes = {};
        const auto source = static_cast<uint32_t>(from.offset),
                   target = static_cast<uint32_t>(to.offset);
        for (uint32_t i = 0; i < from.size && source + i < 64; i++)
            bytes[i] = slot_bytes(from.slot).bytes[source + i];
        for (uint32_t i = 0; i < to.size && target + i < 64; i++)
            slot_bytes(to.slot).bytes[target + i] = bytes[i];
    }
    SlotBytes &slot_bytes(uint32_t slot) const
    {
        SlotBytes &s = slots[slot];
        if (s.round != round)
            s = {.bytes = {}, .round = round};
        return s;
    }
    Origins loaded(const vir::Insn &in,
                   const vir::alias::SlotRange &range) const
    {
        const SlotBytes &s = slot_bytes(range.slot);
        Origins out;
        const auto offset = static_cast<uint32_t>(range.offset);
        if (vir::is_volatile(in))
            return out;
        for (uint32_t i = 0; i < 16; i++) {
            if (i < range.size && offset + i < 64)
                out[i] = s.bytes[offset + i];
            else if (i >= range.size && !(in.flags & vir::VirInsnFlagMs))
                out[i].value = FROM_ZERO;
        }
        return out;
    }
    void stored(const vir::Insn &in, const vir::alias::SlotRange &range)
    {
        SlotBytes &s = slot_bytes(range.slot);
        Origins from;
        if (in.op == vir::Op::Memset) {
            for (uint32_t i = 0; i < 16; i++)
                from[i].value = FROM_ZERO;
        } else if (range.size <= 16)
            from = of(in.b);
        /* (a lane to insert: Insertion) */
        const bool scalar = in.op == vir::Op::Store &&
                            (range.size == 4 || range.size == 8) &&
                            vir::type_size(f->insns[in.b].type) == range.size &&
                            f->insns[in.b].type != vir::Type::Ptr;
        for (uint32_t i = 0; i < 16; i++) {
            from[i].scalar = 0;
            if (scalar && i < range.size) {
                from[i].scalar = in.b + 1;
                from[i].scalar_at = i;
            }
        }
        const auto offset = static_cast<uint32_t>(range.offset);
        for (uint32_t i = 0; i < range.size && offset + i < 64; i++) {
            Origin byte = from[i % 16];
            if (in.flags & vir::VirInsnFlagVol)
                byte = {};
            s.bytes[offset + i] = byte;
        }
    }
    /* another insert goes into vector i, a few instructions on (the lanes' loads are between) */
    bool inserted_into(uint32_t i) const
    {
        const uint32_t end = block.first + block.insn_count;
        for (uint32_t k = i + 1; k < end && k < i + 8; k++)
            if (f->insns[k].op == vir::Op::Vinsert && f->insns[k].a == i)
                return true;
        return false;
    }
    /* the bytes of a scalar loaded through a pointer */
    Origins read(const vir::Insn &in)
    {
        const uint16_t width = VIR_INSN_FLAG_WIDTH_LOG2(in.flags);
        const uint32_t size = vir::type_size(in.type);
        Origins out;
        uint64_t added = 0;
        if ((in.flags & vir::VirInsnFlagVol) || vir::type_is_vector(in.type) ||
            size != 1u << width || size < 4)
            return out;
        const uint32_t pointer = vir::alias::without_constants(f, in.a, &added);
        const auto offset = static_cast<int64_t>(added);
        uint32_t k = 0;
        while (k < base_count && bases[k].pointer != pointer)
            k++;
        if (k == bases.size() || f->insns[pointer].type != vir::Type::Ptr)
            return out;
        if (k == base_count)
            bases[base_count++] = {.pointer = pointer,
                                   .number = base_number++,
                                   .first = offset,
                                   .width = width};
        MemoryBase &base = bases[k];
        const uint64_t at =
            added - static_cast<uint64_t>(base.first) + MemoryBase::MIDDLE;
        if (at >= uint64_t{2} * MemoryBase::MIDDLE)
            return out;
        base.width = std::min(base.width, width);
        for (uint32_t i = 0; i < size; i++)
            out[i] = {.value = FROM_MEMORY + base.number,
                      .at = static_cast<uint32_t>(at) + i};
        return out;
    }
    /* the base the bytes were loaded through, if nothing may have been written since */
    const MemoryBase *base_of(uint32_t value) const
    {
        for (uint32_t k = 0; k < base_count; k++)
            if (FROM_MEMORY + bases[k].number == value)
                return &bases[k];
        return nullptr;
    }
    /* a shift by a constant count of whole bytes; 16: it is none */
    uint32_t bytes_shifted(const vir::Insn &in) const
    {
        int64_t count = 0;
        if (!vir::alias::integer_constant(f, in.b, &count) || count < 0 ||
            count % 8 || count / 8 >= vir::type_size(in.type))
            return 16;
        return static_cast<uint32_t>(count / 8);
    }
    /* what instruction i computes, out of what its operands are */
    Origins computed(uint32_t i) const
    {
        const vir::Insn &in = f->insns[i];
        const uint32_t size = vir::type_size(in.type);
        Origins out;

        switch (in.op) {
        case vir::Op::Bitcast:
        case vir::Op::Trunc:
            return of(in.a);
        case vir::Op::Ext: {
            const Origins a = of(in.a);
            const uint32_t width = 1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags);
            for (uint32_t k = 0; k < size; k++) {
                if (k < width)
                    out[k] = a[k];
                else if (!(in.flags & vir::VirInsnFlagMs))
                    out[k].value = FROM_ZERO;
            }
            return out;
        }
        case vir::Op::Shl:
        case vir::Op::Lshr: {
            const uint32_t count = bytes_shifted(in);
            if (count == 16 || vir::type_is_vector(in.type))
                break;
            const Origins a = of(in.a);
            for (uint32_t k = 0; k < size; k++) {
                out[k].value = FROM_ZERO;
                if (in.op == vir::Op::Shl && k >= count)
                    out[k] = a[k - count];
                else if (in.op == vir::Op::Lshr && k + count < size)
                    out[k] = a[k + count];
            }
            return out;
        }
        case vir::Op::Or: {
            const Origins a = of(in.a), b = of(in.b);
            for (uint32_t k = 0; k < size && k < 16; k++) {
                if (a[k].value == FROM_ZERO)
                    out[k] = b[k];
                else if (b[k].value == FROM_ZERO)
                    out[k] = a[k];
            }
            break;
        }
        case vir::Op::And: {
            int64_t mask = 0;
            if (vir::type_is_vector(in.type) ||
                !vir::alias::integer_constant(f, in.b, &mask))
                break;
            const Origins a = of(in.a);
            for (uint32_t k = 0; k < size; k++) {
                const uint64_t byte =
                    static_cast<uint64_t>(mask) >> (8 * k) & 0xff;
                if (byte == 0xff)
                    out[k] = a[k];
                else if (!byte)
                    out[k].value = FROM_ZERO;
            }
            return out;
        }
        case vir::Op::Vextract: {
            const Origins a = of(in.a);
            for (uint32_t k = 0; k < size && in.b * size + k < 16; k++)
                out[k] = a[in.b * size + k];
            return out;
        }
        case vir::Op::Vshuffle: {
            const Origins a = of(in.a), b = of(in.b);
            for (uint32_t k = 0; k < 16; k++) {
                const uint32_t at =
                    f->extra[in.c + k / 4] >> (k % 4 * 8) & 0xff;
                if (at == BYTE_SHUFFLE_ZERO)
                    out[k].value = FROM_ZERO;
                else if (at < 16)
                    out[k] = a[at];
                else
                    out[k] = b[at - 16];
            }
            break;
        }
        case vir::Op::Vsplat:
        case vir::Op::Vinsert: {
            const uint32_t lane = vir::type_lane_size(in.type);
            if (size != 16)
                break;
            Origins element;
            if (in.op == vir::Op::Vinsert) {
                out = of(in.a);
                element = of(in.b);
                for (uint32_t k = 0; k < lane; k++)
                    out[in.c * lane + k] = element[k];
            } else {
                element = of(in.a);
                for (uint32_t k = 0; k < 16; k++)
                    out[k] = element[k % lane];
                /* (one that no insert goes into is itself) */
                if (is_memory(out[0].value) && !inserted_into(i))
                    return itself(i);
            }
            break;
        }
        default:
            break;
        }
        /* (a vector some byte of which is not known is one to take lanes of) */
        if (is_whole_vector(in.type))
            for (uint32_t k = 0; k < 16; k++)
                if (out[k].value == FROM_UNKNOWN)
                    return itself(i);
        return out;
    }
};

/* the shuffle that the origins are, and its one or two vectors */
struct Shuffle {
    std::array<uint32_t, 2> vectors = {FROM_UNKNOWN, FROM_UNKNOWN};
    ByteShuffle from = {};
    MemoryBase memory = {}; /* with `load`: what vectors[0] is loaded through */
    int64_t offset = 0;
    bool load = false;
    bool any_bytes = false; /* the target has every shuffle */

    /* the 16 bytes behind a pointer, each once */
    bool read_memory(const Follower &follower, const Origins &bytes)
    {
        const MemoryBase *base = follower.base_of(bytes[0].value);
        uint32_t low = bytes[0].at, seen = 0;
        if (!base)
            return false;
        for (const Origin &byte : bytes)
            low = std::min(low, byte.at);
        for (uint32_t i = 0; i < 16; i++) {
            const uint32_t at = bytes[i].at - low;
            if (bytes[i].value != bytes[0].value || at >= 16)
                return false;
            seen |= 1u << at;
            from[i] = static_cast<uint8_t>(at);
        }
        memory = *base;
        offset = base->first + int64_t{low} - int64_t{MemoryBase::MIDDLE};
        load = true;
        return seen == 0xffff;
    }
    bool read(const Origins &bytes)
    {
        for (uint32_t i = 0; i < 16; i++) {
            const Origin &byte = bytes[i];
            if (byte.value == FROM_UNKNOWN || is_memory(byte.value))
                return false;
            from[i] = BYTE_SHUFFLE_ZERO;
            if (byte.value == FROM_ZERO)
                continue;
            uint32_t k = 0;
            while (k < 2 && vectors[k] != byte.value &&
                   vectors[k] != FROM_UNKNOWN)
                k++;
            if (k == 2)
                return false;
            vectors[k] = byte.value;
            from[i] = static_cast<uint8_t>(16 * k + byte.at);
        }
        return vectors[0] != FROM_UNKNOWN;
    }
    bool is_possible() const
    {
        return is_identity() || any_bytes ||
               byte_shuffle_classify(from).kind != ByteShuffleKind::None;
    }
    bool is_identity() const
    {
        for (uint32_t i = 0; i < 16; i++)
            if (from[i] != i)
                return false;
        return true;
    }
};

/* whether instruction i gathers a vector: loads it from a followed slot, or puts the last lane
   in */
bool gathers(const Follower &follower, uint32_t i, bool from_slot)
{
    const vir::Function *f = follower.f;
    const vir::Insn &in = f->insns[i];
    if (!Follower::is_whole_vector(in.type))
        return false;
    if (in.op == vir::Op::Load)
        return from_slot && !(in.flags & vir::VirInsnFlagVol);
    if (in.op != vir::Op::Vinsert || follower.inserted_into(i))
        return false;
    /* (8 bytes with zero above them: a movq, or nothing behind a load of them) */
    const vir::Insn &lane = follower.f->insns[in.b];
    const vir::Insn &low = follower.f->insns[in.a];
    return vir::type_is_vector(follower.f->insns[low.a].type) ||
           vir::type_size(lane.type) != 8 || !is_constant(lane) || lane.b ||
           lane.c;
}

/* the place of a shuffle's choices in extra: an equal one's of the last few, so that value
   numbering sees one shuffle made twice */
struct Choices {
    std::array<uint32_t, 32> places = {};
    uint32_t count = 0;

    uint32_t place(vir::Function *f, const ByteShuffle &from)
    {
        std::array<uint32_t, 4> words = {};
        for (uint32_t i = 0; i < 16; i++)
            words[i / 4] |= uint32_t{from[i]} << (i % 4 * 8);
        for (uint32_t k = 0; k < count && k < places.size(); k++)
            if (!memcmp(&f->extra[places[k]], words.data(), sizeof words))
                return places[k];
        const uint32_t made = vir::extra_add(f, words.data(), 4);
        places[count++ % places.size()] = made;
        return made;
    }
};

/* a vector of the shuffle was itself put together by inserts: one more insert is no dearer than
   a shuffle of that (a scalar over zeros is one movq) */
bool of_scalars(const vir::Function *f, const Shuffle &shuffle)
{
    bool scalars = false;
    for (const uint32_t v : shuffle.vectors) {
        if (v == FROM_UNKNOWN)
            continue;
        const vir::Op op = f->insns[v].op;
        scalars |= op == vir::Op::Vsplat || op == vir::Op::Vinsert;
    }
    return scalars;
}

/* a vector with one lane of 4 or 8 bytes replaced by a scalar, stored over it in the slot */
struct Insertion {
    uint32_t vector = FROM_UNKNOWN, scalar = 0, lane = 0;
    uint32_t size = 0;

    bool read(const vir::Function *f, const Origins &bytes)
    {
        for (uint32_t i = 0; i < 16; i++) {
            const Origin &byte = bytes[i];
            if (byte.value < FROM_MEMORY && byte.at == i &&
                (vector == FROM_UNKNOWN || vector == byte.value))
                vector = byte.value;
            else if (byte.scalar) {
                const uint32_t v = byte.scalar - 1;
                if (!size) {
                    scalar = v;
                    size = vir::type_size(f->insns[v].type);
                    lane = i / size;
                }
                if (v != scalar || i / size != lane ||
                    i % size != byte.scalar_at)
                    return false;
            } else
                return false;
        }
        return size && vector != FROM_UNKNOWN;
    }
    uint32_t make(vir::Editor *ed, vir::Type type, uint32_t at) const
    {
        const HalfBuilder builder{.ed = ed, .at = at};
        const uint32_t value = ed->resolve(scalar);
        vir::Type lanes = vir::Type::F64x2;
        switch (ed->f->insns[value].type) {
        case vir::Type::F32:
            lanes = vir::Type::F32x4;
            break;
        case vir::Type::I32:
            lanes = vir::Type::I32x4;
            break;
        case vir::Type::I64:
            lanes = vir::Type::I64x2;
            break;
        default:
            break;
        }
        const uint32_t v =
            builder.insn(vir::Op::Vinsert, lanes,
                         builder.as(ed->resolve(vector), lanes), value, lane);
        return builder.as(v, type);
    }
};

/* the vector the shuffle's bytes are loaded as */
uint32_t memory_load(vir::Editor *ed, const Shuffle &shuffle, uint32_t at)
{
    uint32_t address = ed->resolve(shuffle.memory.pointer);
    if (shuffle.offset) {
        const auto bits = static_cast<uint64_t>(shuffle.offset);
        const uint32_t offset =
            ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                 .type = vir::Type::I64,
                                 .b = static_cast<uint32_t>(bits),
                                 .c = static_cast<uint32_t>(bits >> 32)},
                       at);
        address = ed->insert(vir::Insn{.op = vir::Op::Ptradd,
                                       .type = vir::Type::Ptr,
                                       .a = address,
                                       .b = offset},
                             at);
    }
    vir::Type type = vir::Type::I32x4;
    if (shuffle.memory.width == 3)
        type = vir::Type::I64x2;
    return ed->insert(vir::Insn{.op = vir::Op::Load,
                                .type = type,
                                .flags = shuffle.memory.width,
                                .a = address},
                      at);
}

uint32_t shuffle_make(vir::Editor *ed, Choices *choices, const Shuffle &shuffle,
                      vir::Type type, uint32_t at)
{
    std::array<uint32_t, 2> v = {};
    for (uint32_t k = 0; k < 2; k++) {
        v[k] = v[0];
        if (shuffle.vectors[k] == FROM_UNKNOWN && (k || !shuffle.load))
            continue;
        if (shuffle.load)
            v[k] = memory_load(ed, shuffle, at);
        else
            v[k] = ed->resolve(shuffle.vectors[k]);
        vir::Type want = vir::Type::I64x2;
        if (shuffle.is_identity())
            want = type;
        if (ed->f->insns[v[k]].type != want)
            v[k] = ed->insert(
                vir::Insn{.op = vir::Op::Bitcast, .type = want, .a = v[k]}, at);
    }
    if (shuffle.is_identity())
        return v[0];
    const uint32_t made =
        ed->insert(vir::Insn{.op = vir::Op::Vshuffle,
                             .type = vir::Type::I64x2,
                             .a = v[0],
                             .b = v[1],
                             .c = choices->place(ed->f, shuffle.from)},
                   at);
    if (type == vir::Type::I64x2)
        return made;
    return ed->insert(
        vir::Insn{.op = vir::Op::Bitcast, .type = type, .a = made}, at);
}

/* the four floats that the inserts up to i put together: one at least no constant, two not 0 (one
   over zeros is one movss) */
bool floats_gathered(const Follower &follower, uint32_t i,
                     std::array<uint32_t, 4> *lanes)
{
    const vir::Function *f = follower.f;
    uint32_t known = 0, variables = 0, set = 0;

    if (f->insns[i].type != vir::Type::F32x4)
        return false;
    *lanes = {};
    while (f->insns[i].op == vir::Op::Vinsert && known != 0xf) {
        const vir::Insn &in = f->insns[i];
        if (!(known >> in.c & 1))
            (*lanes)[in.c] = in.b;
        known |= 1u << in.c;
        i = in.a;
    }
    if (f->insns[i].op == vir::Op::Vsplat) {
        for (uint32_t k = 0; k < 4; k++)
            if (!(known >> k & 1))
                (*lanes)[k] = f->insns[i].a;
        known = 0xf;
    }
    if (known != 0xf)
        return false;
    for (const uint32_t lane : *lanes) {
        variables += lane >= f->constant_count;
        set += lane >= f->constant_count || f->insns[lane].b;
    }
    return variables && set >= 2;
}

/* the one scalar that the inserts up to i put in every lane, 0 for none */
uint32_t inserted_everywhere(const vir::Function *f, uint32_t i)
{
    const vir::Insn &last = f->insns[i];
    if (last.op != vir::Op::Vinsert || vir::type_size(last.type) != 16)
        return 0;
    const uint32_t all = (1u << (16 / vir::type_lane_size(last.type))) - 1;
    uint32_t known = 0;
    while (f->insns[i].op == vir::Op::Vinsert && f->insns[i].b == last.b) {
        known |= 1u << f->insns[i].c;
        if (known == all)
            return last.b;
        i = f->insns[i].a;
    }
    return 0;
}

uint32_t floats_join(vir::Editor *ed, const std::array<uint32_t, 4> &lanes,
                     uint32_t at)
{
    const HalfBuilder make{.ed = ed, .at = at};
    std::array<uint32_t, 4> v = {};
    for (uint32_t k = 0; k < 4; k++)
        v[k] = ed->resolve(lanes[k]);
    const uint32_t low = make.pair(v[0], v[1], vir::Type::F64);
    uint32_t high = low;
    if (v[0] != v[2] || v[1] != v[3])
        high = make.pair(v[2], v[3], vir::Type::F64);
    return make.vector_pair(low, high, vir::Type::F32x4);
}

vir::Type vector_of(vir::Type half)
{
    if (half == vir::Type::F64)
        return vir::Type::F64x2;
    return vir::Type::I64x2;
}

/* the first byte of 8 that instruction i puts together out of one half of a
   vector; none: value FROM_UNKNOWN */
Origin half_gathered(const vir::Function *f, uint32_t i, const Origins &bytes)
{
    const vir::Insn &in = f->insns[i];
    const Origin first = bytes[0];
    if ((in.op != vir::Op::Or && in.op != vir::Op::Load) ||
        (in.type != vir::Type::I64 && in.type != vir::Type::F64) ||
        (in.flags & vir::VirInsnFlagVol && in.op == vir::Op::Load) ||
        first.value >= FROM_MEMORY || first.at % 8 ||
        !Follower::is_whole_vector(f->insns[first.value].type))
        return {.value = FROM_UNKNOWN};
    for (uint32_t k = 1; k < 8; k++)
        if (bytes[k].value != first.value || bytes[k].at != first.at + k)
            return {.value = FROM_UNKNOWN};
    return first;
}

/* follows block b's instructions; with ed, writes the block again with its gathered vectors
   shuffled; how many there are */
uint32_t block_moves(Follower *follower, const vir::Block &block,
                     vir::Editor *ed, Choices *choices)
{
    const vir::Function *f = follower->f;
    const uint32_t end = block.first + block.insn_count;
    uint32_t moves = 0;

    follower->block = block;
    follower->round++;
    follower->base_count = 0;
    for (uint32_t i = block.first; i < end; i++) {
        const vir::Insn in = f->insns[i];
        vir::alias::SlotRange range = {};
        const bool followed = follower->range_of(in, &range);
        vir::alias::SlotRange from = {};
        const bool copy = !followed && follower->copy_of(in, &range, &from);
        Origins bytes;

        if (copy) {
            Shuffle shuffle{.any_bytes = follower->shuffles_any_bytes};
            const bool one = from.size == 16 && from.offset <= 48;
            if (one)
                bytes = follower->loaded(in, from);
            follower->copied(range, from);
            /* (gathered bytes are the shuffle's store, no copy of the pieces) */
            if (one && shuffle.read(bytes) && shuffle.is_possible()) {
                moves++;
                if (ed)
                    ed->insert(
                        vir::Insn{.op = vir::Op::Store,
                                  .type = vir::Type::Void,
                                  .flags = 3, /* (8-byte lanes) */
                                  .a = in.a,
                                  .b = shuffle_make(ed, choices, shuffle,
                                                    vir::Type::I64x2, i)},
                        i);
                continue;
            }
        } else if (followed && in.op != vir::Op::Load)
            follower->stored(in, range);
        else if (followed)
            bytes = follower->loaded(in, range);
        else if (in.op == vir::Op::Load && !vir::type_is_vector(in.type))
            bytes = follower->read(in);
        else
            bytes = follower->computed(i);
        if (!followed && !copy && vir::alias::may_write(in.op))
            follower->base_count = 0;
        bool made = false;
        if (const uint32_t scalar = inserted_everywhere(f, i)) {
            made = true;
            if (ed)
                ed->replace(i, ed->insert(vir::Insn{.op = vir::Op::Vsplat,
                                                    .type = in.type,
                                                    .a = ed->resolve(scalar)},
                                          i));
            bytes = Follower::itself(i);
        } else if (gathers(*follower, i, followed)) {
            Shuffle shuffle{.any_bytes = follower->shuffles_any_bytes};
            /* (one with a byte that is not known is its own source) */
            if (is_memory(bytes[0].value))
                made = shuffle.read_memory(*follower, bytes) &&
                       shuffle.is_possible();
            else
                made = shuffle.read(bytes) && shuffle.vectors[0] != i &&
                       shuffle.is_possible() &&
                       (in.op == vir::Op::Load || !of_scalars(f, shuffle));
            std::array<uint32_t, 4> lanes = {};
            const bool floats = !made && !follower->shuffles_any_bytes &&
                                floats_gathered(*follower, i, &lanes);
            Insertion insertion;
            const bool insert =
                !made && in.op == vir::Op::Load && insertion.read(f, bytes);
            if (made && ed)
                ed->replace(i, shuffle_make(ed, choices, shuffle, in.type, i));
            else if (floats && ed)
                ed->replace(i, floats_join(ed, lanes, i));
            else if (insert && ed)
                ed->replace(i, insertion.make(ed, in.type, i));
            /* (what is not the vector itself is one to take lanes of) */
            if (!made || shuffle.load || !shuffle.is_identity())
                bytes = Follower::itself(i);
            made |= floats || insert;
        }
        if (!made && follower->shuffles_any_bytes) {
            const Origin half = half_gathered(f, i, bytes);
            if (half.value < FROM_MEMORY) {
                made = true;
                if (ed) {
                    const HalfBuilder make{.ed = ed, .at = i};
                    ed->replace(i, make.insn(vir::Op::Vextract, in.type,
                                             make.as(ed->resolve(half.value),
                                                     vector_of(in.type)),
                                             half.at / 8, 0));
                }
            }
        }
        if (i - block.first < VALUES)
            follower->values[i - block.first] = bytes;
        if (made)
            moves++;
        else if (ed)
            ed->copy(i);
    }
    return moves;
}

/* whether anything in f could be gathered: most functions have no vector, and end here */
bool may_gather(const vir::Function *f)
{
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        if (Follower::is_whole_vector(f->insns[i].type))
            return true;
    return false;
}

} // namespace

bool lane_moves_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!may_gather(f))
        return false;
    thread_local Origins *values;
    thread_local SlotBytes *slots;
    thread_local uint8_t *escaped;

    if (!values) {
        values = static_cast<Origins *>(
            port::vreserve(VALUES * sizeof(Origins), "vir: values' bytes"));
        slots = static_cast<SlotBytes *>(port::vreserve(
            VIR_MAX_SLOT * sizeof(SlotBytes), "vir: slots' bytes"));
        escaped = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, "vir: lane-moves' slots"));
    }
    for (uint32_t s = 0; s < f->slot_count; s++)
        slots[s].round = 0;
    vir::alias::slots_escaping(f, escaped, true);
    Follower follower = {.f = f,
                         .escaped = escaped,
                         .values = values,
                         .slots = slots,
                         .shuffles_any_bytes = ctx->shuffles_any_bytes};
    const uint32_t block_count = f->block_count;
    uint32_t first = 0;
    while (first < block_count &&
           !block_moves(&follower, f->blocks[first], nullptr, nullptr))
        first++;
    if (first == block_count)
        return false;
    vir::Editor ed(f);
    Choices choices;
    for (uint32_t b = first; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        if (!block_moves(&follower, old, nullptr, nullptr))
            continue;
        ed.block_restart(b);
        ctx->changes += block_moves(&follower, old, &ed, &choices);
    }
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f); /* the pieces */
    return true;
}

} // namespace vir
