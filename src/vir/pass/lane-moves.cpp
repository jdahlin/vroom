/*
 * lane-moves: a vector made of the lanes of one or two others is one shuffle of them
 * (`vshuffle`), not a store of each lane and a load of the whole.  x86-64's.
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
 * made by a shuffle when x86-64 has an instruction or two for it (vir/byte-shuffle.h), and is
 * that vector itself when no byte has moved.
 */
#include <array>

#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/byte-shuffle.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* where a byte is from: byte `at` of vector `value`, zero, or not known */
constexpr uint32_t FROM_UNKNOWN = UINT32_MAX, FROM_ZERO = UINT32_MAX - 1;
struct Origin {
    uint32_t value = FROM_UNKNOWN;
    uint32_t at = 0;
};
using Origins = std::array<Origin, 16>;

/* a slot's first 64 bytes, known when `round` is the follower's: one round is one block followed */
struct SlotBytes {
    std::array<Origin, 64> bytes = {};
    uint32_t round = 0;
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
        if (in.flags & vir::VirInsnFlagVol)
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
        const auto offset = static_cast<uint32_t>(range.offset);
        for (uint32_t i = 0; i < range.size && offset + i < 64; i++) {
            Origin byte = from[i % 16];
            if (in.flags & vir::VirInsnFlagVol)
                byte = {};
            s.bytes[offset + i] = byte;
        }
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
        case vir::Op::Vsplat:
        case vir::Op::Vinsert: {
            uint32_t lane = vir::type_size(vir::type_element(in.type));
            if (in.type == vir::Type::I16x8)
                lane = 2;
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

    bool read(const Origins &bytes)
    {
        for (uint32_t i = 0; i < 16; i++) {
            const Origin &byte = bytes[i];
            if (byte.value == FROM_UNKNOWN)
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
        return is_identity() ||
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
bool gathers(const Follower &follower, uint32_t i, uint32_t end, bool from_slot)
{
    const vir::Function *f = follower.f;
    const vir::Insn &in = f->insns[i];
    if (!Follower::is_whole_vector(in.type))
        return false;
    if (in.op == vir::Op::Load)
        return from_slot && !(in.flags & vir::VirInsnFlagVol);
    if (in.op != vir::Op::Vinsert)
        return false;
    return i + 1 == end || f->insns[i + 1].op != vir::Op::Vinsert ||
           f->insns[i + 1].a != i;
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

uint32_t shuffle_make(vir::Editor *ed, Choices *choices, const Shuffle &shuffle,
                      vir::Type type, uint32_t at)
{
    std::array<uint32_t, 2> v = {};
    for (uint32_t k = 0; k < 2; k++) {
        v[k] = v[0];
        if (shuffle.vectors[k] == FROM_UNKNOWN)
            continue;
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
    for (uint32_t i = block.first; i < end; i++) {
        const vir::Insn in = f->insns[i];
        vir::alias::SlotRange range = {};
        const bool followed = follower->range_of(in, &range);
        vir::alias::SlotRange from = {};
        const bool copy = !followed && follower->copy_of(in, &range, &from);
        Origins bytes;

        if (copy) {
            Shuffle shuffle;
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
        else
            bytes = follower->computed(i);
        bool made = false;
        if (gathers(*follower, i, end, followed)) {
            Shuffle shuffle;
            /* (one with a byte that is not known is its own source) */
            made = shuffle.read(bytes) && shuffle.vectors[0] != i &&
                   shuffle.is_possible() &&
                   (in.op == vir::Op::Load || !of_scalars(f, shuffle));
            if (made && ed)
                ed->replace(i, shuffle_make(ed, choices, shuffle, in.type, i));
            /* (what is not the vector itself is one to take lanes of) */
            if (!made || !shuffle.is_identity())
                bytes = Follower::itself(i);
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
    Follower follower = {
        .f = f, .escaped = escaped, .values = values, .slots = slots};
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
    return ed.finish();
}

} // namespace vir
