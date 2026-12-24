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
 *   - 16 to 64 bytes of a slot accessed as doubles, whose address is only an access's or a copy's:
 *     that many doubles (a class returned in two vector registers; one memcpy is shorter when the
 *     slot stays in memory);
 *   - 16 to 64 bytes of such a slot accessed as words and pointers, eight bytes at a time: words
 *     (__int128, a pointer and a length, the variables a lambda captured).  A copy of them as a
 *     vector waits for the stores of the words to reach the cache, some 15 cycles.
 *
 * A pinned slot's copy stays as the source wrote it (SPEC-vir.md 6.4a).
 */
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

constexpr uint64_t PIECES_MAX = 4, WORDS_MAX = 8;

/* the widest access of a slot as a vector or a float (Void: none), at `offset` */
struct SlotAccess {
    vir::Type type;
    uint8_t lane_log2;
    int64_t offset;
    bool shared; /* the slot's address is used as another operand */
    bool narrow; /* an access of fewer than 8 bytes */
};

thread_local SlotAccess *slot_accesses;

uint64_t bytes_of(const SlotAccess &access)
{
    if (vir::type_is_vector(access.type))
        return vir::type_size(access.type);
    return uint64_t{1} << access.lane_log2;
}

bool is_word(vir::Type type)
{
    return type == vir::Type::I64 || type == vir::Type::Ptr;
}

/* marks the slots whose address instruction i uses for more than an access or a copy */
void uses_find(vir::Function *f, uint32_t i)
{
    const vir::Insn &in = f->insns[i];
    vir::OperandIterator it{};

    vir::operand_iterator_init(&it, f, &f->insns[i], false);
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
                            .shared = false,
                            .narrow = false};
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        uses_find(f, i);
        vir::alias::SlotRange range = {};
        vir::Type type = in.type;

        if (in.op == vir::Op::Store)
            type = f->insns[in.b].type;
        else if (in.op != vir::Op::Load)
            continue;
        if (in.flags & vir::VirInsnFlagVol ||
            !vir::alias::slot_access(f, &in, &range) ||
            range.slot >= f->slot_count ||
            f->slot[range.slot].flags & vir::VirSlotFlagPinned)
            continue;
        SlotAccess &known = slot_accesses[range.slot];
        known.narrow = known.narrow || range.size < 8;
        const bool word = is_word(type) && range.size == 8;
        if (word)
            type = vir::Type::I64;
        else if (!vir::type_is_vector(type) && type != vir::Type::F32 &&
                 type != vir::Type::F64)
            continue;
        /* (a word only where there is no float or vector) */
        if (known.type != vir::Type::Void &&
            (word ||
             (known.type != vir::Type::I64 && bytes_of(known) >= range.size)))
            continue;
        known.type = type;
        known.lane_log2 = static_cast<uint8_t>(in.flags & 3);
        known.offset = range.offset;
    }
}

/* what the copy of `length` bytes at address v is made of, by the slot there */
bool access_type(const vir::Function *f, uint32_t v, uint64_t length,
                 SlotAccess *out)
{
    uint32_t slot = 0;
    int64_t offset = 0;

    if (!vir::alias::slot_address(f, v, &slot, &offset) ||
        slot >= f->slot_count || slot_accesses[slot].type == vir::Type::Void)
        return false;
    *out = slot_accesses[slot];
    const uint64_t size = bytes_of(*out);
    const bool words =
        !out->shared && (out->type == vir::Type::F64 ||
                         (out->type == vir::Type::I64 && !out->narrow));
    if (!vir::type_is_vector(out->type) && size != length && !words)
        return false;
    uint64_t pieces = PIECES_MAX;
    if (words)
        pieces = WORDS_MAX;
    const vir::alias::SlotRange copied = {
        .slot = slot, .offset = offset, .size = length};
    const vir::alias::SlotRange access = {
        .slot = slot, .offset = out->offset, .size = size};
    return length % size == 0 && length / size <= pieces &&
           vir::alias::covers(copied, access) &&
           static_cast<uint64_t>(out->offset - offset) % size == 0;
}

/* v's slot, if it is the address of one */
const vir::Slot *slot_of(const vir::Function *f, uint32_t v)
{
    uint32_t slot = 0;
    int64_t offset = 0;

    if (!vir::alias::slot_address(f, v, &slot, &offset) ||
        slot >= f->slot_count)
        return nullptr;
    return &f->slot[slot];
}

bool pinned(const vir::Slot *slot)
{
    return slot && slot->flags & vir::VirSlotFlagPinned;
}

/* the type the copy `in` goes through, and its length; false: it stays a memcpy */
bool copy_type(const vir::Function *f, const vir::Insn &in, SlotAccess *out,
               int64_t *length)
{
    if (in.op != vir::Op::Memcpy ||
        !vir::alias::integer_constant(f, in.c, length) || *length <= 0)
        return false;
    const vir::Slot *to = slot_of(f, in.a), *from = slot_of(f, in.b);
    if ((!to && !from) || pinned(to) || pinned(from))
        return false;
    auto bytes = static_cast<uint64_t>(*length);
    /* (a slot used as a vector decides, whichever side it is) */
    SlotAccess other = {};
    const bool by_source = access_type(f, in.b, bytes, out);
    if (access_type(f, in.a, bytes, &other) &&
        (!by_source || vir::type_is_vector(other.type))) {
        *out = other;
        return true;
    }
    if (by_source)
        return true;
    if (bytes > 8 || !std::has_single_bit(bytes))
        return false;
    out->type = vir::Type::I32;
    if (bytes == 8)
        out->type = vir::Type::I64;
    out->lane_log2 = static_cast<uint8_t>(std::countr_zero(bytes));
    return true;
}

/* (a memcpy's sides are the same bytes or apart: each piece is read before a write reaches it) */
void copy_replace(vir::Editor &ed, uint32_t q, const SlotAccess &access,
                  int64_t length)
{
    const vir::Insn in = ed.f->insns[q];
    const auto size = static_cast<int64_t>(bytes_of(access));

    for (int64_t at = 0; at < length; at += size) {
        /* (a piece past the first is aligned to its own size at most) */
        auto to_align = static_cast<uint32_t>(in.flags >> 4 & 15);
        auto from_align = static_cast<uint32_t>(in.flags >> 8 & 15);
        if (at) {
            auto most =
                static_cast<uint32_t>(std::countr_zero(bytes_of(access)));
            to_align = std::min(to_align, most);
            from_align = std::min(from_align, most);
        }
        uint32_t from = vir::address_past(ed, ed.resolve(in.b), at, q);
        uint32_t value =
            ed.insert(vir::Insn{.op = vir::Op::Load,
                                .type = access.type,
                                .flags = static_cast<uint16_t>(
                                    access.lane_log2 | from_align << 4),
                                .a = from},
                      q);
        ed.insert(vir::Insn{.op = vir::Op::Store,
                            .type = vir::Type::Void,
                            .flags = static_cast<uint16_t>(access.lane_log2 |
                                                           to_align << 4),
                            .a = vir::address_past(ed, ed.resolve(in.a), at, q),
                            .b = value},
                  q);
    }
}

} // namespace

bool slot_copies_run(vir::Function *f, vir::PassContext *ctx)
{
    bool copies = false;
    SlotAccess access = {};
    int64_t length = 0;

    for (uint32_t i = f->constant_count; i < f->insn_count && !copies; i++)
        copies = f->insns[i].op == vir::Op::Memcpy;
    if (!copies)
        return false;
    if (!slot_accesses)
        slot_accesses = static_cast<SlotAccess *>(port::vreserve(
            static_cast<size_t>(VIR_MAX_SLOT) * sizeof(SlotAccess),
            "vir: slot-copies"));
    slot_accesses_find(f);

    const uint32_t block_count = f->block_count;
    uint32_t changed = 0;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t i = old.first; i < old.first + old.insn_count && !here;
             i++)
            here = copy_type(f, f->insns[i], &access, &length);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (copy_type(f, f->insns[i], &access, &length)) {
                copy_replace(ed, i, access, length);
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
