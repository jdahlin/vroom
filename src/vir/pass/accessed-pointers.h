/*
 * accessed-pointers.h: the pointers that a load, a store or a copy says are not null (null-checks.cpp has the
 * reasons).
 */
#ifndef VCC_VIR_PASS_ACCESSED_POINTERS_H
#define VCC_VIR_PASS_ACCESSED_POINTERS_H

#include <array>
#include "vir/alias.h"
#include "vir/vir.h"

namespace vir
{

inline constexpr int64_t NULL_PAGE = 4096;

/* pointer v without the constants added to it; 0 when they lead farther than a page away */
inline uint32_t pointer_root(const vir::Function *f, uint32_t v)
{
    int64_t offset = 0;
    int64_t k = 0;

    while (v < f->insn_count) {
        const vir::Insn &in = f->insns[v];
        if (in.op == vir::Op::Ptradd &&
            vir::alias::integer_constant(f, in.b, &k)) {
            if (k <= -NULL_PAGE || k >= NULL_PAGE)
                return 0;
            offset += k;
            v = in.a;
        } else if (in.op == vir::Op::I2p || in.op == vir::Op::P2i) {
            v = in.a;
        } else {
            break;
        }
    }
    if (v < f->constant_count || v >= f->insn_count || offset <= -NULL_PAGE ||
        offset >= NULL_PAGE)
        return 0;
    return v;
}

/* the pointers that instruction in accesses for certain, into to; how many */
inline uint32_t accessed_pointers(const vir::Function *f, const vir::Insn &in,
                                  std::array<uint32_t, 2> *to)
{
    int64_t length = 0;

    if ((in.op == vir::Op::Load || in.op == vir::Op::Store) &&
        !(in.flags & vir::VirInsnFlagVol)) {
        (*to)[0] = in.a;
        return 1;
    }
    if (vir::alias::memcpy_length(f, &in, &length) && length > 0) {
        *to = {in.a, in.b};
        return 2;
    }
    return 0;
}

} // namespace vir

#endif
