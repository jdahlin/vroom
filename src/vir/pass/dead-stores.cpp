/*
 * dead-stores (doc/PLAN-vir-passes.md P5): a store to a frame slot that nothing reads is dead.
 * On vir/alias.cpp's rules: a slot whose address does not escape (every use the address of a
 * load, a store or a zero memset) and that no load reads; its non-volatile stores go, unless
 * the slot is pinned (SPEC 6.4a: memory as the source wrote it).  The slots then named by
 * nothing are dropped by the row (codegen/vir/pass-table.cpp), so the frame is as if they never
 * were.  Required, at every level: it replaces the stores to-vir used to leave out as it emitted
 * (a slot that no load read).
 */
#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir::dead_stores
{

namespace
{

struct State {
    uint8_t *escaped; /* per slot */
    uint8_t *read;    /* per slot: a load reads it */
};

thread_local State S;

void state_reserve()
{
    if (!S.escaped) {
        S.escaped = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, MAP_NORESERVE, "vir: dead-stores"));
        S.read = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, MAP_NORESERVE, "vir: dead-stores"));
    }
}

} // namespace

} // namespace vir::dead_stores

namespace vir
{

bool dead_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::dead_stores::S;
    uint32_t slot = 0, removed = 0;
    int64_t offset;

    if (!f->slot_count)
        return false;
    vir::dead_stores::state_reserve();
    vir::alias::slots_escaping(f, S.escaped);
    for (uint32_t s = 0; s < f->slot_count; s++)
        S.read[s] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++)
        if (f->insns[v].op == vir::Op::Load &&
            vir::alias::slot_address(f, f->insns[v].a, &slot, &offset))
            S.read[slot] = 1;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        const vir::Insn &in = f->insns[v];

        if (in.op != vir::Op::Store || (in.flags & vir::VirInsnFlagVol) ||
            !vir::alias::slot_address(f, in.a, &slot, &offset) ||
            S.escaped[slot] || S.read[slot] ||
            (f->slot[slot].flags & vir::VirSlotFlagPinned))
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
