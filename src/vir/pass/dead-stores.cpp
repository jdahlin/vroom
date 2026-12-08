/*
 * dead-stores (doc/PLAN-vir-passes.md P5): a store to frame slot bytes that nothing reads is
 * dead.  On vir/alias.cpp's rules: in a slot whose address does not escape (every use the
 * address of a load, a store or a zero memset), a non-volatile store or zero memset none of whose bytes is in
 * the span of the slot's loads (from the lowest byte any load reads to the highest) goes,
 * unless the slot is pinned (SPEC 6.4a: memory as the source wrote it).  The slots then named by
 * nothing are dropped by the row (codegen/vir/pass-table.cpp), so the frame is as if they never
 * were.  Required, at every level: it replaces the stores to-vir used to leave out as it emitted
 * (a slot that no load read).
 */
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
    __int128 end = static_cast<__int128>(r.offset) + r.size;
    return static_cast<int64_t>(std::min<__int128>(end, INT64_MAX));
}

struct State {
    uint8_t *escaped; /* per slot */
    /* per slot: the span of bytes its loads read, [read_low, read_high) (empty: low >= high) */
    int64_t *read_low, *read_high;
};

thread_local State S;

/* each buffer on its own: a job that failed between two reservations leaves the others
   unset, for the next job on the thread to make */
void state_reserve()
{
    if (!S.escaped)
        S.escaped = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, MAP_NORESERVE, "vir: dead-stores"));
    if (!S.read_low)
        S.read_low = static_cast<int64_t *>(port::vreserve(
            VIR_MAX_SLOT * sizeof(int64_t), MAP_NORESERVE, "vir: dead-stores"));
    if (!S.read_high)
        S.read_high = static_cast<int64_t *>(port::vreserve(
            VIR_MAX_SLOT * sizeof(int64_t), MAP_NORESERVE, "vir: dead-stores"));
}

} // namespace

} // namespace vir::dead_stores

namespace vir
{

bool dead_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::dead_stores::S;
    uint32_t removed = 0;
    vir::alias::SlotRange r;

    if (!f->slot_count)
        return false;
    vir::dead_stores::state_reserve();
    vir::alias::slots_escaping(f, S.escaped);
    for (uint32_t s = 0; s < f->slot_count; s++) {
        S.read_low[s] = INT64_MAX;
        S.read_high[s] = INT64_MIN;
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (f->insns[v].op != vir::Op::Load ||
            !vir::alias::slot_access(f, &f->insns[v], &r))
            continue;
        S.read_low[r.slot] = std::min(S.read_low[r.slot], r.offset);
        S.read_high[r.slot] =
            std::max(S.read_high[r.slot], vir::dead_stores::range_end(r));
    }
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        const vir::Insn &in = f->insns[v];

        /* (a zero memset is a store of its bytes: slot_access gives its range) */
        if ((in.op != vir::Op::Store && in.op != vir::Op::Memset) ||
            (in.flags & vir::VirInsnFlagVol) ||
            !vir::alias::slot_access(f, &in, &r) || S.escaped[r.slot] ||
            (f->slot[r.slot].flags & vir::VirSlotFlagPinned) ||
            /* a stored pointer may be its slot's only exposure, which the function's exposure
               flags (SPEC 6.4, M1) still claim */
            ((f->flags & vir::VirFunctionFlagExposure) &&
             f->insns[in.b].type == vir::Type::Ptr) ||
            (r.offset < S.read_high[r.slot] &&
             S.read_low[r.slot] < vir::dead_stores::range_end(r)))
            continue;
        f->insns[v] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        removed++;
    }
    if (!removed)
        return false;
    ctx->changes += removed;
    vir::function_compact(f);
    return true;
}

} // namespace vir
