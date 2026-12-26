/*
 * dead-stores (doc/PLAN-vir-passes.md P5): a store to frame slot bytes that nothing reads is
 * dead.  On vir/alias.cpp's rules: in a slot whose address does not escape (every use the
 * address of a load, a store or a zero memset), a non-volatile store or zero memset none of whose bytes is in
 * the span of the slot's loads (from the lowest byte any load reads to the highest) goes,
 * unless the slot is pinned (SPEC 6.4a: memory as the source wrote it).  The slots then named by
 * nothing are dropped by the row (codegen/vir/pass-table.cpp), so the frame is as if they never
 * were.  Required, at every level: it replaces the stores the old lowering left out as it emitted
 * (a slot that no load read).  A p2i that only such a store read goes with it.
 */
#include "common/int128.h"
#include "common/scoped-cleanup.h"
#include <algorithm>
#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir::dead_stores
{

namespace
{

/* the end of range r, clamped (an offset near INT64_MAX plus a size would wrap) */
int64_t range_end(const vir::alias::SlotRange &r)
{
    common::Int128 end = static_cast<common::Int128>(r.offset) + r.size;
    return static_cast<int64_t>(std::min<common::Int128>(end, INT64_MAX));
}

struct State {
    uint8_t *escaped; /* per slot */
    /* per slot: the span of bytes its loads read, [read_low, read_high) (empty: low >= high) */
    int64_t *read_low, *read_high;
};

thread_local State state;

/* each buffer on its own: a job that failed between two reservations leaves the others
   unset, for the next job on the thread to make */
void state_reserve()
{
    if (!state.escaped)
        state.escaped = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, "vir: dead-stores"));
    if (!state.read_low)
        state.read_low = static_cast<int64_t *>(
            port::vreserve(VIR_MAX_SLOT * sizeof(int64_t), "vir: dead-stores"));
    if (!state.read_high)
        state.read_high = static_cast<int64_t *>(
            port::vreserve(VIR_MAX_SLOT * sizeof(int64_t), "vir: dead-stores"));
}

/* a memcpy into a slot that nothing else names (no load, no call, not the source of a copy, no
   address computed from it) writes bytes nobody reads: a string a loop has read by constants
   (Dhrystone's String1Loc) leaves its copy behind.  Returns how many went. */
uint32_t unread_copies_remove(vir::Function *f)
{
    common::AutoFree named = static_cast<uint8_t *>(calloc(f->slot_count, 1));
    uint32_t removed = 0;

    if (!named)
        return 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        vir::OperandIterator it = {};

        if (in.op == vir::Op::Nop)
            continue;
        vir::operand_iterator_init(&it, f, &in, false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            uint32_t slot = 0;
            int64_t offset = 0;

            if (*p < f->insn_count &&
                vir::alias::slot_address(f, *p, &slot, &offset) &&
                slot < f->slot_count &&
                !(in.op == vir::Op::Memcpy && it.pos == 0))
                named[slot] = 1;
        }
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        uint32_t slot = 0;
        int64_t offset = 0;

        if (in.op != vir::Op::Memcpy || vir::is_volatile(in) ||
            !vir::alias::slot_address(f, in.a, &slot, &offset) ||
            slot >= f->slot_count || named[slot] ||
            (f->slot[slot].flags & vir::VirSlotFlagPinned))
            continue;
        in = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        removed++;
    }
    return removed;
}

/* the p2i that only a dead store read: a slot whose address it took escapes no more */
uint32_t unread_addresses_remove(vir::Function *f)
{
    common::AutoFree read = static_cast<uint8_t *>(calloc(f->insn_count, 1));
    uint32_t removed = 0;

    if (!read)
        return 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = {};

        vir::operand_iterator_init(&it, f, &f->insns[v], false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));)
            read[*p] = 1;
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (f->insns[v].op != vir::Op::P2i || read[v])
            continue;
        f->insns[v] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        removed++;
    }
    return removed;
}

} // namespace

} // namespace vir::dead_stores

namespace vir
{

bool dead_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::dead_stores::state;
    uint32_t removed = 0;
    vir::alias::SlotRange r;

    if (!f->slot_count)
        return false;
    vir::dead_stores::state_reserve();
    vir::alias::slots_escaping(f, state.escaped);
    for (uint32_t s = 0; s < f->slot_count; s++) {
        state.read_low[s] = INT64_MAX;
        state.read_high[s] = INT64_MIN;
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (f->insns[v].op != vir::Op::Load ||
            !vir::alias::slot_access(f, &f->insns[v], &r))
            continue;
        state.read_low[r.slot] = std::min(state.read_low[r.slot], r.offset);
        state.read_high[r.slot] =
            std::max(state.read_high[r.slot], vir::dead_stores::range_end(r));
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        const vir::Insn &in = f->insns[v];

        /* (a zero memset is a store of its bytes: slot_access gives its range) */
        if ((in.op != vir::Op::Store && in.op != vir::Op::Memset) ||
            (in.flags & vir::VirInsnFlagVol) ||
            !vir::alias::slot_access(f, &in, &r) || state.escaped[r.slot] ||
            (f->slot[r.slot].flags & vir::VirSlotFlagPinned) ||
            /* a stored pointer may be its slot's only exposure, which the function's exposure
               flags (SPEC 6.4, M1) still claim */
            ((f->flags & vir::VirFunctionFlagExposure) &&
             f->insns[in.b].type == vir::Type::Ptr) ||
            (r.offset < state.read_high[r.slot] &&
             state.read_low[r.slot] < vir::dead_stores::range_end(r)))
            continue;
        f->insns[v] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        removed++;
    }
    removed += vir::dead_stores::unread_copies_remove(f);
    if (!removed)
        return false;
    /* (an unused one may be the exposure that the function's flags claim, as above) */
    if (!(f->flags & vir::VirFunctionFlagExposure))
        removed += vir::dead_stores::unread_addresses_remove(f);
    ctx->changes += removed;
    vir::function_compact(f);
    return true;
}

} // namespace vir
