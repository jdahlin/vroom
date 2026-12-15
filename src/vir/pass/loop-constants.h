/*
 * The constants of a loop that cost instructions each time round (-fhoist-loop-constants): which
 * operands of an instruction may be made once in front of the loop, and which constants are worth
 * a register there.  hoist-loop-constants (scalar loops) and the vectorizer (its vector loops) share them.
 */
#pragma once
#include "vir/vir.h"

namespace vir
{

/* the operands of in that may be pinned: bit 0 a, 1 b, 2 c */
inline uint32_t pinnable_operands(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Load:
        if (in.flags & vir::VirInsnFlagVol)
            return 0;
        return 1;
    case vir::Op::Ptradd:
        return 1;
    case vir::Op::Store:
        if (in.flags & vir::VirInsnFlagVol)
            return 0;
        return 3;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fcmp:
        return 3;
    case vir::Op::Fma:
        return 7;
    case vir::Op::Select:
        if (in.type == vir::Type::F32 || in.type == vir::Type::F64)
            return 6;
        return 0;
    case vir::Op::Icmp:
        return 2;
    default:
        return 0;
    }
}

/* constant c, read by user, is worth a register: a symbol's address, a float but +0, a compare's
   bound that is no immediate (x86-64: a 32-bit one; arm64: add and sub take 12 bits, or 12 shifted
   by 12) */
inline bool constant_is_pinned(bool x64, const vir::Insn &user,
                               const vir::Insn &c)
{
    if (c.op == vir::Op::Iconst) {
        uint64_t u = 0;

        if (c.type == vir::Type::I32) {
            u = static_cast<uint64_t>(
                static_cast<int64_t>(static_cast<int32_t>(c.b)));
        } else {
            u = static_cast<uint64_t>(c.b) | static_cast<uint64_t>(c.c) << 32;
        }
        uint64_t a = u;

        if (static_cast<int64_t>(u) < 0)
            a = 0 - u;
        if (x64)
            return user.op == vir::Op::Icmp && c.type != vir::Type::Ptr &&
                   u != static_cast<uint64_t>(static_cast<int32_t>(u));
        return user.op == vir::Op::Icmp && c.type != vir::Type::Ptr &&
               (a & ~0xfffull) && (a & ~0xfff000ull);
    }
    if (c.op == vir::Op::Fconst)
        return c.b || c.c;
    return c.op == vir::Op::Symaddr;
}

} // namespace vir
