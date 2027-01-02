/*
 * The constants of a loop that cost instructions each time round (-fhoist-loop-constants): which
 * operands of an instruction may be made once in front of the loop, and which constants are worth
 * a register there.  hoist-loop-constants (scalar loops) and the vectorizer (its vector loops) share them.
 */
#pragma once
#include <bit>

#include "vir/edit.h"
#include "vir/target-traits.h"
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
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::Smulhi: /* (a 64-bit division's, constant-division) */
    case vir::Op::Umulhi:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return 2;
    default:
        return 0;
    }
}

/* arm64's and, orr and eor take u: a run of ones, rotated, repeated in each 2, 4, ... 64 bits */
inline bool is_repeated_run(uint64_t u, bool is_word)
{
    if (is_word)
        u = (u & UINT32_MAX) | u << 32;
    int period = 64;
    while (period > 2 && u == std::rotl(u, period / 2))
        period /= 2;
    /* (each run has two ends) */
    return std::popcount(u ^ std::rotl(u, 1)) == 2 * (64 / period);
}

/* constant c, read by user, is worth a register: a symbol's address, a float but +0, a number that
   is no immediate of user (x86-64: a 32-bit one,
   and 2^31 where it is added or subtracted.  arm64: compares, additions and subtractions
   take 12 bits, or 12 shifted by 12, the bitwise ones repeated runs of ones; a multiplier and
   what is stored are made in a register each time.  Of these, one that a single movz makes, what is
   stored and the bitwise ones only with `small`: the passes in front look for such a constant as
   an operand) */
inline bool constant_is_pinned(const vir::Function *f, const vir::Insn &user,
                               const vir::Insn &c, bool small = false)
{
    if (c.op == vir::Op::Iconst) {
        const bool is_wide = vir::target_traits(f).wide_immediates;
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
        if (c.type == vir::Type::Ptr)
            return false;
        /* (2^31 added is -2^31 subtracted: x86-operators) */
        if (is_wide && u == uint64_t{1} << 31 &&
            (user.op == vir::Op::Add || user.op == vir::Op::Sub))
            return false;
        if (is_wide)
            return u != static_cast<uint64_t>(static_cast<int32_t>(u));
        if (user.op == vir::Op::Mul)
            return (small || u & ~0xffffull) && !std::has_single_bit(u) &&
                   a > 1;
        if (small && user.op == vir::Op::Store)
            return u != 0;
        if (small && (user.op == vir::Op::And || user.op == vir::Op::Or ||
                      user.op == vir::Op::Xor))
            return a > 1 && !vir::is_repeated_run(u, c.type == vir::Type::I32);
        return (user.op == vir::Op::Icmp || user.op == vir::Op::Add ||
                user.op == vir::Op::Sub) &&
               (a & ~0xfffull) && (a & ~0xfff000ull);
    }
    if (c.op == vir::Op::Fconst)
        return c.b || c.c;
    return c.op == vir::Op::Symaddr;
}

/* the value of the Fconst k, made in a register before instruction at */
inline uint32_t float_constant_make(vir::Editor &ed, vir::Insn k, uint32_t at)
{
    vir::Type bits = vir::Type::I64;
    if (k.type == vir::Type::F32)
        bits = vir::Type::I32;
    const uint32_t made = ed.insert(
        vir::Insn{.op = vir::Op::Iconst, .type = bits, .b = k.b, .c = k.c}, at);
    return ed.insert(
        vir::Insn{.op = vir::Op::Bitcast, .type = k.type, .a = made}, at);
}

} // namespace vir
