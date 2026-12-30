/*
 * Known bits of VIR's integer values: for
 * every i32 or i64 value v of width w, two small numbers
 *
 *   z(v): v < 2^z as an unsigned w-bit number (z = w: nothing known);
 *   s(v): v is the sign extension of its low s bits (s = w: nothing known).
 *
 * Each is a claim about every execution in which the defining instruction has no immediate UB;
 * no UB flag (nsw, nuw, exact) is used.  Block parameters start optimistic (z = 0, s = 1) and
 * only rise; a parameter is late when its block has a predecessor at or after it.  Forward
 * sweeps repeat while a late parameter rose, up to ctx->budget sweeps; then every late
 * parameter is pinned at "nothing known" and one more sweep runs (SPEC-vir 10.4).
 */
#include <algorithm>
#include <array>
#include <bit>

#include "vir-internal.h"
#include "common/constant-arithmetic.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* the width of an integer type, 0 for any other */
uint32_t known_bits_width(vir::Type t)
{
    if (t == vir::Type::I32)
        return 32;
    if (t == vir::Type::I64)
        return 64;
    return 0;
}

uint32_t known_bits_pack(uint32_t z, uint32_t s, uint32_t w)
{
    z = std::min(z, w);
    s = std::clamp(s, 1u, w);
    if (z < w)
        s = std::min(s, z + 1);
    return z | s << 8;
}

/* z and s of a constant of width w */
uint32_t known_bits_constant(uint64_t k, uint32_t w)
{
    if (w == 32)
        k = static_cast<uint64_t>(
            static_cast<int64_t>(static_cast<int32_t>(k)));
    auto bits = [](uint64_t x) {
        return 64u - static_cast<uint32_t>(std::countl_zero(x));
    };
    uint64_t unsigned_value = k, magnitude = k;

    if (w == 32)
        unsigned_value &= 0xffffffffu;
    if (static_cast<int64_t>(k) < 0)
        magnitude = ~k;
    uint32_t z = bits(unsigned_value);
    uint32_t s = bits(magnitude) + 1;
    return known_bits_pack(z, s, w);
}

struct KnownBitsSweep {
    vir::Function *f;
    uint32_t *out;
    static constexpr uint32_t pinned =
        1u << 31; /* a late parameter held at "nothing known" */

    uint32_t z(uint32_t v) const
    {
        return out[v] & 0xff;
    }
    uint32_t s(uint32_t v) const
    {
        return (out[v] >> 8) & 0xff;
    }

    /* whether block b has a predecessor at or after it */
    bool late(uint32_t b) const
    {
        const vir::Block *kb = &f->blocks[b];

        for (uint32_t j = 0; j < kb->predecessor_count; j++)
            if (f->extra[kb->predecessor_first + j] >= b)
                return true;
        return false;
    }

    /* the parameter k of block b: the most over what each br into it passes */
    uint32_t parameter(uint32_t b, uint32_t k, uint32_t w) const
    {
        const vir::Block *kb = &f->blocks[b];
        uint32_t zz = 0, ss = 1;

        for (uint32_t j = 0; j < kb->predecessor_count; j++) {
            uint32_t p = f->extra[kb->predecessor_first + j];
            uint32_t t = vir::block_terminator(f, p);
            const vir::Insn *y = &f->insns[t];

            if (!t || y->op != vir::Op::Br || y->a != b)
                return known_bits_pack(w, w, w);
            uint32_t a = f->extra[y->c + k];
            zz = std::max(zz, z(a));
            ss = std::max(ss, s(a));
        }
        return known_bits_pack(zz, ss, w);
    }

    /* the facts of instruction i (not a parameter) */
    uint32_t transfer(uint32_t i) const
    {
        const vir::Insn *y = &f->insns[i];
        uint32_t w = known_bits_width(y->type);

        if (!w) /* (before packing: clamp's bounds need w >= 1) */
            return known_bits_pack(64, 64, 64);
        uint32_t none = known_bits_pack(w, w, w);
        auto count = [&](uint32_t v, uint32_t *k) {
            const vir::Insn *c = &f->insns[v];
            uint64_t x = c->b | static_cast<uint64_t>(c->c) << 32;

            if (c->op != vir::Op::Iconst || x >= w)
                return false;
            *k = static_cast<uint32_t>(x);
            return true;
        };
        uint32_t k = 0;

        switch (y->op) {
        case vir::Op::Iconst:
            return known_bits_constant(y->b | static_cast<uint64_t>(y->c) << 32,
                                       w);
        case vir::Op::Load: {
            uint32_t n = 8u << vir::insn_width_log2(y->flags);

            if (y->flags & vir::VirInsnFlagMs)
                return known_bits_pack(w, n, w);
            if (const uint32_t said = vir::load_facts(y->c).bits)
                n = std::min(n, said);
            if (n < w)
                return known_bits_pack(n, n + 1, w);
            return none;
        }
        case vir::Op::Ext: {
            uint32_t n = 8u << (y->flags & 3), a = y->a;

            if (!known_bits_width(f->insns[a].type))
                return none;
            if (y->flags & vir::VirInsnFlagMs) {
                uint32_t zz = w;

                if (z(a) < n)
                    zz = z(a);
                return known_bits_pack(zz, std::min(n, s(a)), w);
            }
            uint32_t zz = std::min(n, z(a));
            return known_bits_pack(zz, zz + 1, w);
        }
        case vir::Op::Trunc: {
            uint32_t ss = 32;
            const vir::Insn &from = f->insns[y->a];
            const uint32_t passed = from.flags & 3;

            /* (extended by the caller to these 32 bits, no further) */
            if (from.op == vir::Op::Param && passed) {
                if (from.flags & vir::VirInsnFlagMs)
                    return known_bits_pack(w, 8 * passed, w);
                return known_bits_pack(8 * passed, 8 * passed + 1, w);
            }

            if (s(y->a) <= 32)
                ss = s(y->a);
            return known_bits_pack(std::min(z(y->a), 32u), ss, w);
        }
        case vir::Op::Icmp:
        case vir::Op::Fcmp:
        case vir::Op::Carry:
            return known_bits_pack(1, 2, w);
        case vir::Op::And:
            return known_bits_pack(std::min(z(y->a), z(y->b)),
                                   std::max(s(y->a), s(y->b)), w);
        case vir::Op::Or:
        case vir::Op::Xor:
            return known_bits_pack(std::max(z(y->a), z(y->b)),
                                   std::max(s(y->a), s(y->b)), w);
        case vir::Op::Shl:
            if (!count(y->b, &k))
                return none;
            return known_bits_pack(z(y->a) + k, s(y->a) + k, w);
        case vir::Op::Lshr: {
            if (!count(y->b, &k))
                return none;
            uint32_t zz = w - k;

            if (z(y->a) < w)
                zz = z(y->a) - std::min(k, z(y->a));
            return known_bits_pack(zz, zz + 1, w);
        }
        case vir::Op::Ashr: {
            if (!count(y->b, &k))
                return none;
            uint32_t zz = w;

            if (z(y->a) < w)
                zz = z(y->a) - std::min(k, z(y->a));
            return known_bits_pack(zz, s(y->a) - std::min(k, s(y->a) - 1), w);
        }
        case vir::Op::Add:
            return known_bits_pack(std::max(z(y->a), z(y->b)) + 1,
                                   std::max(s(y->a), s(y->b)) + 1, w);
        case vir::Op::Sub:
            return known_bits_pack(w, std::max(s(y->a), s(y->b)) + 1, w);
        case vir::Op::Mul:
            return known_bits_pack(z(y->a) + z(y->b), w, w);
        case vir::Op::Udiv:
            return known_bits_pack(z(y->a), z(y->a) + 1, w);
        case vir::Op::Urem: {
            uint32_t zz = std::min(z(y->a), z(y->b));
            return known_bits_pack(zz, zz + 1, w);
        }
        case vir::Op::Clz:
        case vir::Op::Ctz:
        case vir::Op::Popcnt:
            return known_bits_pack(7, 8, w);
        case vir::Op::Select:
            return known_bits_pack(std::max(z(y->b), z(y->c)),
                                   std::max(s(y->b), s(y->c)), w);
        default:
            return none;
        }
    }

    /* one forward sweep (late parameters from what the last sweep left on their back edges,
       or "nothing known" when pinned) */
    void run()
    {
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block *kb = &f->blocks[b];

            for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
                const vir::Insn *y = &f->insns[i];
                uint32_t w = known_bits_width(y->type);

                if (y->op == vir::Op::Nop)
                    continue;
                if (y->op != vir::Op::Bparam) {
                    out[i] = transfer(i);
                } else if (!w) {
                    out[i] = known_bits_pack(64, 64, 64);
                } else if (out[i] & pinned) {
                    continue;
                } else {
                    out[i] = parameter(b, i - kb->first, w);
                }
            }
        }
    }

    /* the late parameters that differ from what their edges now pass (not a fixed point yet);
       with pin, each of them is held at "nothing known" from now on */
    uint32_t unsettled(bool pin) const
    {
        uint32_t n = 0;

        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block *kb = &f->blocks[b];

            if (!kb->parameter_count || !late(b))
                continue;
            for (uint32_t k = 0; k < kb->parameter_count; k++) {
                uint32_t i = kb->first + k,
                         w = known_bits_width(f->insns[i].type);

                if (!w || (out[i] & pinned) || parameter(b, k, w) == out[i])
                    continue;
                n++;
                if (pin)
                    out[i] = known_bits_pack(w, w, w) | pinned;
            }
        }
        return n;
    }

    /* the late parameters taken from their edges again */
    void unpin() const
    {
        for (uint32_t i = f->constant_count; i < f->insn_count; i++)
            out[i] &= ~pinned;
    }
};

} // namespace

bool known_bits_compute(vir::Function *f, vir::PassContext *ctx, uint32_t *out)
{
    /* no sweep at all would leave the optimistic start, which holds for nothing */
    if (!ctx->budget || !vir::cfg_build(f))
        return false;
    for (uint32_t v = 1; v < f->constant_count; v++) {
        const vir::Insn *c = &f->insns[v];
        uint32_t w = known_bits_width(c->type);

        if (c->op == vir::Op::Iconst && w) {
            out[v] = known_bits_constant(
                c->b | static_cast<uint64_t>(c->c) << 32, w);
        } else {
            out[v] = known_bits_pack(64, 64, 64);
        }
    }
    out[0] = known_bits_pack(64, 64, 64);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        out[i] = known_bits_pack(0, 1, 64); /* optimistic: no value yet */
    KnownBitsSweep sweep = {.f = f, .out = out};
    uint32_t round = 0;

    /* 1. optimistic: from "no value yet" up to a fixed point, if it takes at most budget sweeps */
    for (; round < ctx->budget; round++) {
        sweep.run();
        if (!sweep.unsettled(false))
            return true;
    }
    /* 2. the parameters still rising are held at "nothing known", more each sweep, until the rest
       settle (at most budget sweeps, then all of them): a fixed point of the equations with
       those parameters at the top, so every fact holds */
    for (round = 0; sweep.unsettled(true); round++) {
        if (round == ctx->budget)
            for (uint32_t b = 0; b < f->block_count; b++)
                if (f->blocks[b].parameter_count && sweep.late(b))
                    for (uint32_t k = 0; k < f->blocks[b].parameter_count;
                         k++) {
                        uint32_t i = f->blocks[b].first + k,
                                 w = known_bits_width(f->insns[i].type);

                        if (w)
                            out[i] = known_bits_pack(w, w, w) |
                                     KnownBitsSweep::pinned;
                    }
        sweep.run();
    }
    /* 3. down from there: the held parameters from their edges again, up to budget sweeps.  Each
       sweep reads only facts that hold, so its own hold too (SPEC-vir 10.4) */
    sweep.unpin();
    for (round = 0; round < ctx->budget && sweep.unsettled(false); round++)
        sweep.run();
    return true;
}

/* icmp's condition cc (eq ne slt sle sgt sge ult ule ugt uge) of two constants of type ty,
   through the shared constant arithmetic (common/constant-arithmetic.h) */
bool compare_constants(uint32_t cc, vir::Type ty, int64_t a, int64_t b)
{
    static constexpr std::array<common::Comparison, 10> comparisons = {
        common::Comparison::Equal,   common::Comparison::NotEqual,
        common::Comparison::Less,    common::Comparison::LessEqual,
        common::Comparison::Greater, common::Comparison::GreaterEqual,
        common::Comparison::Less,    common::Comparison::LessEqual,
        common::Comparison::Greater, common::Comparison::GreaterEqual};
    cc = std::min<uint32_t>(cc, 9); /* (as before: anything past uge is uge) */
    bool is_signed = cc >= 2 && cc <= 5;
    common::IntegerType type{.bits = 8 * vir::type_size(ty),
                             .is_signed = is_signed};

    return common::integer_compare(
        comparisons[cc], is_signed,
        common::integer_extend(type, static_cast<uint64_t>(a)),
        common::integer_extend(type, static_cast<uint64_t>(b)));
}

} // namespace vir
