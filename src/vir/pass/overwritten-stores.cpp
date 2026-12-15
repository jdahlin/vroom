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
 * two (Dhrystone's BoolGlob): clang's instcombine and DSE drop the first.  Only the address value
 * itself counts (two instructions that compute the same address are one after value numbering);
 * a store to another address does not read, so it does not end the first one's chance.
 *
 * An instruction ends the pending stores when it reads memory, calls, is atomic, traps, or is
 * a target instruction; pure ones and other stores do not.  A volatile store is never dropped.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t OVERWRITTEN_MAX = 32;

struct Pending {
    uint32_t insn, address, width;
};

} // namespace

bool overwritten_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t removed = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        std::array<Pending, OVERWRITTEN_MAX> pending = {};
        uint32_t count = 0;

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            const vir::Insn &in = f->insns[i];

            if (in.op == vir::Op::Store) {
                /* (bytes, a vector store's whole size: its width flag is one lane's) */
                uint32_t width = vir::alias::access_bytes(f, &in);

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
                for (uint32_t j = 0; j < count; j++) {
                    if (pending[j].address != in.a || pending[j].width > width)
                        continue;
                    f->insns[pending[j].insn] =
                        vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                    removed++;
                    pending[j] = pending[--count];
                    j--;
                }
                if (count < OVERWRITTEN_MAX)
                    pending[count++] = {
                        .insn = i, .address = in.a, .width = width};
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
