/*
 * overwritten-stores: within a block, a store that a later store to the same address and of at
 * least its width overwrites, with nothing in between that reads memory or can end the function,
 * is dropped.
 *
 *     store.4 p, 0                      store.4 p, 1
 *     store.1 q, 66            =>       store.1 q, 66
 *     store.4 p, 1
 *
 * What -O1 code of C globals looks like once the simplifier has forwarded the loads between the
 * two (Dhrystone's BoolGlob), and what bit-fields set one after another are, each a store of the whole word:
 * clang's instcombine and DSE drop the first.  Two addresses are compared by the value they are based on and the
 * constants added to it; a store to another address does not read, so it does not end the first one's chance,
 * nor does a load of other bytes behind the same value.
 *
 * A slot whose address goes nowhere is known by its bytes instead: a store there goes when a
 * later one covers it, and only a load of some of its bytes, or a call, ends its chance.
 *
 *     store.4 $s, 0                     store.8 $s, v
 *     store.4 $s+4, 0          =>
 *     store.8 $s, v
 *
 * Of any other slot a later store that covers the bytes counts as well, but whatever may read
 * memory ends the chance.
 *
 * (a class's constructor, then the copy assigned over it: the slot then has one width, and is
 * promoted).  A copy of a constant length reads one place and overwrites another; a zero fill of
 * one is a store of its bytes.
 *
 * An instruction ends the pending stores when it reads memory, calls, is atomic, traps, or is
 * a target instruction; pure ones and other stores do not.  A volatile store is never dropped.
 */
#include <array>

#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t OVERWRITTEN_MAX = 32;

/* width bytes at a value plus a constant */
struct Bytes {
    uint32_t base = 0, width = 0;
    uint64_t offset = 0;

    /* all of other's bytes are among these (addresses wrap, and so does the distance) */
    bool covers(const Bytes &other) const
    {
        const uint64_t distance = other.offset - offset;

        return base == other.base && other.width <= width &&
               distance <= width - other.width;
    }
    bool is_beside(const Bytes &other) const
    {
        return base == other.base && other.offset - offset >= width &&
               offset - other.offset >= other.width;
    }
};

Bytes bytes_accessed(const vir::Function *f, const vir::Insn &in)
{
    Bytes bytes = {.width = vir::alias::access_bytes(f, &in)};

    bytes.base = vir::alias::without_constants(f, in.a, &bytes.offset);
    return bytes;
}

struct Pending {
    uint32_t insn = 0;
    Bytes at;
    /* the bytes, of a slot whose address goes nowhere; size 0: any other address */
    vir::alias::SlotRange range = {};
    /* the bytes of a slot, also of one whose address goes somewhere; size 0: of no slot */
    vir::alias::SlotRange bytes = {};
};

/* the bytes in writes or reads of a private slot (escaped[] is slots_escaping's) */
vir::alias::SlotRange private_range(const vir::Function *f, const vir::Insn &in,
                                    const uint8_t *escaped)
{
    vir::alias::SlotRange range = {};

    if (!vir::alias::slot_access(f, &in, &range) ||
        range.slot >= f->slot_count || escaped[range.slot] ||
        f->slot[range.slot].flags & vir::VirSlotFlagPinned)
        return {};
    return range;
}

/* the stores to slots, and those to other addresses, that something may read: of the bytes in
   range of a private slot, or of anything else when that is empty; not of the bytes beside `loaded`, where that is known */
uint32_t read(std::array<Pending, OVERWRITTEN_MAX> &pending, uint32_t count,
              const vir::alias::SlotRange &range, const Bytes &loaded = {})
{
    for (uint32_t j = 0; j < count; j++) {
        const vir::alias::SlotRange &held = pending[j].range;

        if (held.size && (!range.size || !vir::alias::overlap(held, range)))
            continue;
        if (!held.size && range.size)
            continue; /* (and no other address reaches it) */
        if (loaded.width && loaded.is_beside(pending[j].at))
            continue;
        pending[j] = pending[--count];
        j--;
    }
    return count;
}

/* the pending stores to a private slot that a write of all of range's bytes makes dead go */
uint32_t overwritten(vir::Function *f,
                     std::array<Pending, OVERWRITTEN_MAX> &pending,
                     uint32_t count, const vir::alias::SlotRange &range,
                     uint32_t *removed)
{
    for (uint32_t j = 0; j < count && range.size; j++) {
        if (!pending[j].range.size ||
            !vir::alias::covers(range, pending[j].range))
            continue;
        f->insns[pending[j].insn] =
            vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        ++*removed;
        pending[j] = pending[--count];
        j--;
    }
    return count;
}

/* the bytes of a private slot at address v, which a copy of a constant length reads or writes */
vir::alias::SlotRange copied_range(const vir::Function *f, uint32_t v,
                                   int64_t length, const uint8_t *escaped)
{
    vir::alias::SlotRange range = {};

    if (!vir::alias::slot_address(f, v, &range.slot, &range.offset) ||
        range.slot >= f->slot_count || escaped[range.slot] ||
        f->slot[range.slot].flags & vir::VirSlotFlagPinned)
        return {};
    range.size = static_cast<uint64_t>(length);
    return range;
}

} // namespace

bool overwritten_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t removed = 0;
    thread_local uint8_t *escaped;

    if (!escaped)
        escaped = static_cast<uint8_t *>(
            port::vreserve(vir::MAX_SLOT, "vir: overwritten-stores' slots"));
    vir::alias::slots_escaping(f, escaped, true);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        std::array<Pending, OVERWRITTEN_MAX> pending = {};
        uint32_t count = 0;

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            const vir::Insn &in = f->insns[i];

            if (in.op == vir::Op::Store) {
                /* (bytes, a vector store's whole size: its width flag is one lane's) */
                const Bytes at = bytes_accessed(f, in);

                if (in.flags & vir::VirInsnFlagVol) {
                    count = 0;
                    continue;
                }
                /* (a stored pointer may be its slot's only exposure, which the function's
                   exposure flags (SPEC 6.4, M1) still claim: it stays) */
                if ((f->flags & vir::VirFunctionFlagExposure) &&
                    f->insns[in.b].type == vir::Type::Ptr) {
                    count = 0;
                    continue;
                }
                const vir::alias::SlotRange range =
                    private_range(f, in, escaped);
                vir::alias::SlotRange bytes = {};
                if (!vir::alias::slot_access(f, &in, &bytes))
                    bytes = {};
                for (uint32_t j = 0; j < count; j++) {
                    if (!at.covers(pending[j].at) &&
                        (!bytes.size || !pending[j].bytes.size ||
                         !vir::alias::covers(bytes, pending[j].bytes)))
                        continue;
                    f->insns[pending[j].insn] =
                        vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                    removed++;
                    pending[j] = pending[--count];
                    j--;
                }
                if (count < OVERWRITTEN_MAX)
                    pending[count++] = {
                        .insn = i, .at = at, .range = range, .bytes = bytes};
                continue;
            }
            if (in.op == vir::Op::Load) {
                /* a private slot is read by a load of its bytes alone */
                if (in.flags & vir::VirInsnFlagVol)
                    count = 0;
                count = read(pending, count, private_range(f, in, escaped),
                             bytes_accessed(f, in));
                continue;
            }
            int64_t length = 0;
            if (vir::alias::memcpy_length(f, &in, &length)) {
                /* a load of what it copies and a store over the rest */
                count = read(pending, count,
                             copied_range(f, in.b, length, escaped));
                count = overwritten(f, pending, count,
                                    copied_range(f, in.a, length, escaped),
                                    &removed);
                continue;
            }
            /* zeros over a private slot: a store of that many bytes */
            const vir::alias::SlotRange zeroed = private_range(f, in, escaped);
            if (zeroed.size) {
                count = overwritten(f, pending, count, zeroed, &removed);
                if (count < OVERWRITTEN_MAX)
                    pending[count++] = {
                        .insn = i,
                        .at = {.base = in.a,
                               .width = static_cast<uint32_t>(zeroed.size)},
                        .range = zeroed,
                        .bytes = zeroed};
                continue;
            }
            uint32_t eff = vir::opcode_info(in.op).effects &
                           static_cast<uint32_t>(~vir::VirEffectUf);

            if (eff != vir::VirEffectP || in.op == vir::Op::X86)
                count = 0;
        }
    }
    if (!removed)
        return false;
    ctx->changes += removed;
    vir::function_compact(f);
    return true;
}

} // namespace vir
