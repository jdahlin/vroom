/*
 * shared-constants (from -O1): a floating-point constant that a block reads more than once is
 * loaded once.
 *
 *     v2 = fmul v0, 0x1.4p+1                v5 = bitcast 4612811918334230528:i64
 *     v3 = fmul v1, 0x1.4p+1          =>    v2 = fmul v0, v5
 *                                           v3 = fmul v1, v5
 *
 * Each read is a load of 8 bytes of code otherwise, and one that is not the instruction's second
 * operand an instruction of its own: a long body of such code (an unrolled loop's in a function,
 * Adobe's loop_unroll) is read from the instruction cache more slowly than it is computed.
 *
 * Between two calls, since a call keeps no such register; at most PINS_MOST at a time, those read
 * the most.  +0 is made, not loaded.  A loop's constants are in front of it already
 * (hoist-loop-constants), so the reads left there are those of loops with calls.
 *
 * As LLVM's and GCC's common subexpressions, which read a constant from the pool as any value.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "loop-constants.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the registers that the constants of a stretch may hold, and the constants looked at in one */
constexpr uint32_t PINS_MOST = 6, CONSTANTS_MOST = 32;

struct Shared {
    uint32_t constant = 0;
    uint32_t reads = 0;
    uint32_t made = 0;
};

/* the constants that a stretch of instructions without a call reads */
struct Stretch {
    std::array<Shared, CONSTANTS_MOST> shared = {};
    uint32_t count = 0;

    Shared *find(uint32_t constant)
    {
        for (uint32_t i = 0; i < count; i++)
            if (shared[i].constant == constant)
                return &shared[i];
        return nullptr;
    }
};

/* operand s of in is a constant that is loaded where it is read */
bool is_loaded(const vir::Function *f, const vir::Insn &in, uint32_t s)
{
    if (!(vir::pinnable_operands(in) >> s & 1))
        return false;
    const uint32_t v = (&in.a)[s];
    return v < f->constant_count && f->insns[v].op == vir::Op::Fconst &&
           (f->insns[v].b || f->insns[v].c);
}

/* the constants worth a register of the instructions from `from` on, up to a call or `end`, which
   it returns */
uint32_t stretch_read(const vir::Function *f, uint32_t from, uint32_t end,
                      Stretch *stretch)
{
    *stretch = {};
    uint32_t i = from;
    for (; i < end && !vir::op_is_call(f->insns[i].op); i++)
        for (uint32_t s = 0; s < 3; s++) {
            if (!is_loaded(f, f->insns[i], s))
                continue;
            const uint32_t v = (&f->insns[i].a)[s];
            Shared *known = stretch->find(v);
            if (!known && stretch->count < CONSTANTS_MOST) {
                known = &stretch->shared[stretch->count++];
                known->constant = v;
            }
            if (known)
                known->reads++;
        }
    std::sort(stretch->shared.begin(), stretch->shared.begin() + stretch->count,
              [](const Shared &x, const Shared &y) {
                  if (x.reads != y.reads)
                      return x.reads > y.reads;
                  return x.constant < y.constant;
              });
    stretch->count = std::min(stretch->count, PINS_MOST);
    while (stretch->count && stretch->shared[stretch->count - 1].reads < 2)
        stretch->count--;
    return std::min(i + 1, end);
}

/* the block written again with each stretch's constants made in front of their first read */
void block_rebuild(vir::Editor &ed, vir::Function *f, uint32_t b)
{
    const vir::Block block = f->blocks[b];
    const uint32_t end = block.first + block.insn_count;
    Stretch stretch = {};
    uint32_t stretch_end = block.first;

    ed.block_restart(b);
    for (uint32_t i = block.first; i < end; i++) {
        if (i == stretch_end)
            stretch_end = stretch_read(f, i, end, &stretch);
        std::array<uint32_t, 3> pinned = {};
        for (uint32_t s = 0; s < 3 && stretch.count; s++) {
            if (!is_loaded(f, f->insns[i], s))
                continue;
            Shared *shared = stretch.find((&f->insns[i].a)[s]);
            if (!shared)
                continue;
            if (!shared->made)
                shared->made =
                    vir::float_constant_make(ed, f->insns[shared->constant], i);
            pinned[s] = shared->made;
        }
        const uint32_t copy = ed.copy(i);
        for (uint32_t s = 0; s < 3; s++)
            if (pinned[s])
                (&f->insns[copy].a)[s] = pinned[s];
    }
}

/* whether the block has a stretch with a constant to share */
bool block_shares(const vir::Function *f, const vir::Block &block)
{
    const uint32_t end = block.first + block.insn_count;
    Stretch stretch = {};
    for (uint32_t i = block.first; i < end;) {
        i = stretch_read(f, i, end, &stretch);
        if (stretch.count)
            return true;
    }
    return false;
}

} // namespace

bool shared_constants_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint32_t blocks = f->block_count;
    common::AutoFree shares = static_cast<uint8_t *>(calloc(blocks, 1));
    if (!shares)
        common::out_of_memory();
    bool any = false;
    for (uint32_t b = 0; b < blocks; b++) {
        shares[b] = static_cast<uint8_t>(block_shares(f, f->blocks[b]));
        any = any || shares[b];
    }
    if (!any)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++)
        if (shares[b])
            block_rebuild(ed, f, b);
    ctx->changes += ed.changes;
    return ed.finish();
}

} // namespace vir
