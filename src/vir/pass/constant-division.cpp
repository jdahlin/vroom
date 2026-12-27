/*
 * constant-division: a division or a remainder by a constant as a product, which takes 4 cycles
 * where the divide instruction takes 10 to 40.
 *
 *     v2:i64 = sdiv v1, 24          =>      v2:i64 = smulhi v1, 3074457345618258603
 *                                           v3:i64 = ashr v2, 2
 *                                           v4:i64 = lshr v1, 63
 *                                           v5:i64 = add v3, v4
 *
 * An i32 has its product in an i64; a remainder is x - x / d * d.  An exact division, the
 * difference of two pointers, has no remainder to round away: a shift by the divisor's zeros and
 * the product with the inverse of the rest modulo 2^64.  The numbers are vir/integer-division.h's.
 *
 * A signed dividend whose sign bit is known to be clear (vir::known_bits_compute) needs neither the
 * correction by its sign nor, by a power of two, the rounding: `x % 16` of a masked x is an and.
 *
 * Both C++ analyses and C end here.  It runs behind the simplifier, whose rules for a division
 * (the dividend is below the divisor; an exact quotient times its divisor) do not know the
 * products, and in front of the passes that hoist a loop's constants.
 */
#include <bit>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/integer-division.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr vir::Type Word = vir::Type::I32, Long = vir::Type::I64;

/* the instructions in place of one division, in front of it */
struct Quotient {
    vir::Editor &ed;
    uint32_t at;
    vir::Type type;
    uint32_t bits;

    uint32_t add(vir::Op op, vir::Type t, uint32_t a, uint32_t b = 0,
                 uint16_t flags = 0) const
    {
        return ed.insert(
            vir::Insn{.op = op, .type = t, .flags = flags, .a = a, .b = b}, at);
    }
    uint32_t number(vir::Type t, uint64_t k) const
    {
        uint32_t high = 0;
        if (t == Long)
            high = static_cast<uint32_t>(k >> 32);
        return ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                   .type = t,
                                   .b = static_cast<uint32_t>(k),
                                   .c = high},
                         at);
    }
    uint32_t shifted(vir::Op op, uint32_t x, uint32_t count) const
    {
        if (!count)
            return x;
        return add(op, type, x, number(type, count));
    }
    uint32_t widened(uint32_t x, bool is_signed) const
    {
        auto flags = static_cast<uint16_t>(2); /* (of 4 bytes) */
        if (is_signed)
            flags |= vir::VirInsnFlagMs;
        return add(vir::Op::Ext, Long, x, 0, flags);
    }

    /* the high word of x * k, shifted right by `more` */
    uint32_t high_unsigned(uint32_t x, uint64_t k, uint32_t more) const
    {
        if (type == Long)
            return shifted(vir::Op::Lshr,
                           add(vir::Op::Umulhi, Long, x, number(Long, k)),
                           more);
        const uint32_t wide = widened(x, false);
        const uint32_t product = add(vir::Op::Mul, Long, wide, number(Long, k));
        const uint32_t count = number(Long, 32 + more);
        return add(vir::Op::Trunc, Word,
                   add(vir::Op::Lshr, Long, product, count));
    }
    uint32_t high_signed(uint32_t x, int64_t k, uint32_t more) const
    {
        const auto factor = static_cast<uint64_t>(k);
        if (type == Long)
            return shifted(vir::Op::Ashr,
                           add(vir::Op::Smulhi, Long, x, number(Long, factor)),
                           more);
        const uint32_t wide = widened(x, true);
        const uint32_t product =
            add(vir::Op::Mul, Long, wide, number(Long, factor));
        const uint32_t count = number(Long, 32 + more);
        return add(vir::Op::Trunc, Word,
                   add(vir::Op::Ashr, Long, product, count));
    }

    uint32_t of_unsigned(uint32_t x, uint64_t d) const
    {
        if (std::has_single_bit(d))
            return shifted(vir::Op::Lshr, x,
                           static_cast<uint32_t>(std::countr_zero(d)));
        if (d >> (bits - 1)) { /* (0 or 1) */
            const uint32_t reached =
                add(vir::Op::Icmp, Word, x, number(type, d), 9 /* uge */);
            if (type == Word)
                return reached;
            return widened(reached, false);
        }
        const vir::UnsignedDivision by = vir::unsigned_division(d, bits);
        const uint32_t dividend = shifted(vir::Op::Lshr, x, by.before);
        if (!by.wide)
            return high_unsigned(dividend, by.multiplier, by.shift);
        const uint32_t high = high_unsigned(dividend, by.multiplier, 0);
        const uint32_t rest = add(vir::Op::Sub, type, dividend, high);
        const uint32_t half = shifted(vir::Op::Lshr, rest, 1);
        return shifted(vir::Op::Lshr, add(vir::Op::Add, type, half, high),
                       by.shift);
    }

    /* by d; x, signed, is not negative */
    uint32_t of_nonnegative(uint32_t x, uint64_t d) const
    {
        if (std::has_single_bit(d))
            return of_unsigned(x, d);
        const vir::SignedDivision by = vir::signed_division(d, bits);
        if (by.added)
            return of_unsigned(x, d);
        return high_signed(x, by.multiplier, by.shift);
    }

    /* by the magnitude d, rounded towards zero */
    uint32_t of_signed(uint32_t x, uint64_t d) const
    {
        if (std::has_single_bit(d)) {
            const auto count = static_cast<uint32_t>(std::countr_zero(d));
            if (!count)
                return x;
            const uint32_t sign = shifted(vir::Op::Ashr, x, bits - 1);
            const uint32_t below = shifted(vir::Op::Lshr, sign, bits - count);
            return shifted(vir::Op::Ashr, add(vir::Op::Add, type, x, below),
                           count);
        }
        const vir::SignedDivision by = vir::signed_division(d, bits);
        uint32_t high = 0;
        if (by.added) {
            const uint32_t part = high_signed(x, by.multiplier, 0);
            high = shifted(vir::Op::Ashr, add(vir::Op::Add, type, part, x),
                           by.shift);
        } else {
            high = high_signed(x, by.multiplier, by.shift);
        }
        const uint32_t negative = shifted(vir::Op::Lshr, x, bits - 1);
        return add(vir::Op::Add, type, high, negative);
    }

    /* x is a multiple of d */
    uint32_t of_multiple(uint32_t x, uint64_t d, bool is_signed) const
    {
        const auto zeros = static_cast<uint32_t>(std::countr_zero(d));
        uint64_t odd = d >> zeros;
        uint32_t rest = x;
        if (is_signed) {
            odd = static_cast<uint64_t>(static_cast<int64_t>(d) >> zeros);
            rest = shifted(vir::Op::Ashr, x, zeros);
        } else {
            rest = shifted(vir::Op::Lshr, x, zeros);
        }
        if (odd == 1)
            return rest;
        return add(vir::Op::Mul, type, rest,
                   number(type, vir::odd_inverse(odd)));
    }
};

/* the constant that v, an integer division or remainder, divides by; false: something else */
bool divides_by_constant(const vir::Function *f, uint32_t v, uint64_t *d)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op != vir::Op::Sdiv && in.op != vir::Op::Udiv &&
         in.op != vir::Op::Srem && in.op != vir::Op::Urem) ||
        (in.type != Word && in.type != Long))
        return false;
    const vir::Insn &by = f->insns[in.b];
    if (by.op != vir::Op::Iconst)
        return false;
    *d = by.b;
    if (in.type == Long)
        *d |= uint64_t{by.c} << 32;
    else if (in.op == vir::Op::Sdiv || in.op == vir::Op::Srem)
        *d = static_cast<uint64_t>(int64_t{static_cast<int32_t>(by.b)});
    return *d != 0;
}

} // namespace

bool constant_division_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *known = f->scratch;
    bool any_signed = false, any_division = false;
    uint64_t by_constant = 0;

    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        if (!divides_by_constant(f, v, &by_constant))
            continue;
        any_division = true;
        any_signed = any_signed || f->insns[v].op == vir::Op::Sdiv ||
                     f->insns[v].op == vir::Op::Srem;
    }
    if (!any_division)
        return false;
    if (any_signed && !vir::known_bits_compute(f, ctx, known))
        any_signed = false;
    vir::Editor ed(f);
    uint32_t done = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        uint64_t d = 0;
        bool any = false;

        for (uint32_t v = old.first; v < end; v++)
            any = any || divides_by_constant(f, v, &d);
        if (!any)
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < end; v++) {
            const vir::Insn in = f->insns[v];
            if (!divides_by_constant(f, v, &d)) {
                ed.copy(v);
                continue;
            }
            const Quotient by = {.ed = ed,
                                 .at = v,
                                 .type = in.type,
                                 .bits = 8 * vir::type_size(in.type)};
            const bool is_signed =
                in.op == vir::Op::Sdiv || in.op == vir::Op::Srem;
            const bool remainder =
                in.op == vir::Op::Srem || in.op == vir::Op::Urem;
            uint32_t made = 0;
            if (!remainder && (in.flags & vir::VirInsnFlagExact)) {
                made = by.of_multiple(in.a, d, is_signed);
            } else if (is_signed) {
                const bool negative = static_cast<int64_t>(d) < 0;
                if (negative)
                    d = -d;
                /* (z of the value's z | s << 8: it is below 2^z) */
                if (any_signed && (known[in.a] & 0xff) < by.bits)
                    made = by.of_nonnegative(in.a, d);
                else
                    made = by.of_signed(in.a, d);
                if (negative && !remainder)
                    made = by.add(vir::Op::Neg, in.type, made);
            } else {
                made = by.of_unsigned(in.a, d);
            }
            if (remainder) {
                const uint32_t whole =
                    by.add(vir::Op::Mul, in.type, made, by.number(in.type, d));
                made = by.add(vir::Op::Sub, in.type, in.a, whole);
            }
            ed.replace(v, made);
            done++;
        }
    }
    if (!done)
        return false;
    ctx->changes += done;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
