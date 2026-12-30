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
 * A signed dividend whose sign bit is known to be clear (vir::known_bits_compute, is_nonnegative:
 * a loop's counter) needs neither the
 * correction by its sign nor, by a power of two, the rounding: `x % 16` of a masked x is an and.
 *
 * `x / d` and `x % d` in one place or one behind the other take one quotient, whatever d is: the
 * remainder is x - x / d * d (clang's div-rem-pairs; Misc-C++/bigfib's digits).
 *
 * A divisor that is a power of two on every way to it (`size / width`, of a width that is 1, 2 or 4)
 * is a shift by its zeros, of an unsigned dividend or one that is not negative, and the remainder an
 * and, as LLVM's takeLog2 and isKnownToBeAPowerOfTwo.
 *
 * Both C++ analyses and C end here.  It runs behind the simplifier, whose rules for a division
 * (the dividend is below the divisor; an exact quotient times its divisor) do not know the
 * products, and in front of the passes that hoist a loop's constants.
 */
#include <algorithm>
#include <array>
#include <bit>

#include "../vir-internal.h"
#include "nonnegative.h"
#include "vir/alias.h"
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
        if (by.added) {
            /* (the high half of x times the multiplier less 2^bits, and x: the unsigned product) */
            auto multiplier = static_cast<uint64_t>(by.multiplier);
            if (type == Word)
                multiplier &= UINT32_MAX;
            return high_unsigned(x, multiplier, by.shift);
        }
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

bool is_division(const vir::Insn &in)
{
    return (in.op == vir::Op::Sdiv || in.op == vir::Op::Udiv ||
            in.op == vir::Op::Srem || in.op == vir::Op::Urem) &&
           (in.type == Word || in.type == Long);
}

bool is_remainder(const vir::Insn &in)
{
    return in.op == vir::Op::Srem || in.op == vir::Op::Urem;
}

bool is_signed_division(const vir::Insn &in)
{
    return in.op == vir::Op::Sdiv || in.op == vir::Op::Srem;
}

/* x and y divide the same two numbers in the same way (an exact division of a multiple is another
   product) */
bool divide_alike(const vir::Insn &x, const vir::Insn &y)
{
    return x.a == y.a && x.b == y.b && x.type == y.type &&
           is_signed_division(x) == is_signed_division(y) &&
           !((x.flags | y.flags) & vir::VirInsnFlagExact);
}

/* the last quotients made, in the order of the blocks */
struct Quotients {
    struct Made {
        vir::Insn of;
        uint32_t block, value;
    };
    std::array<Made, 16> made = {};
    uint32_t count = 0;

    void add(const vir::Insn &in, uint32_t block, uint32_t value)
    {
        made[count++ % made.size()] = {
            .of = in, .block = block, .value = value};
    }
    /* the quotient of `in`'s numbers where block runs, 0 */
    uint32_t find(const vir::Function *f, const vir::Insn &in,
                  uint32_t block) const
    {
        for (uint32_t i = 0; i < std::min<size_t>(count, made.size()); i++)
            if (divide_alike(made[i].of, in) &&
                (made[i].block == block ||
                 vir::block_dominates(f, made[i].block, block)))
                return made[i].value;
        return 0;
    }
};

/* the constant that v, an integer division or remainder, divides by; false: something else */
bool divides_by_constant(const vir::Function *f, uint32_t v, uint64_t *d)
{
    const vir::Insn &in = f->insns[v];

    if (!is_division(in))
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

/* v is a power of two, positive as a signed number too: a constant, or a choice between such */
bool is_power_of_two(const vir::Function *f, uint32_t v, uint32_t depth)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (vir::alias::signed_constant(f, v, &k))
        return k > 0 && std::has_single_bit(static_cast<uint64_t>(k));
    if (!depth)
        return false;
    if (in.op == vir::Op::Select)
        return is_power_of_two(f, in.b, depth - 1) &&
               is_power_of_two(f, in.c, depth - 1);
    if (in.op != vir::Op::Bparam)
        return false;
    constexpr uint32_t WAYS_MAX = 8;
    const vir::Block &block = f->blocks[vir::block_holding(f, v)];
    if (!block.predecessor_count || block.predecessor_count > WAYS_MAX)
        return false;
    for (uint32_t i = 0; i < block.predecessor_count; i++) {
        const uint32_t t =
            vir::block_terminator(f, f->extra[block.predecessor_first + i]);
        if (!t || f->insns[t].op != vir::Op::Br ||
            !is_power_of_two(f, f->extra[f->insns[t].c + v - block.first],
                             depth - 1))
            return false;
    }
    return true;
}

/* division `in` is a shift by the zeros of what it divides by, or the bits below that */
bool divides_by_power(const vir::Function *f, const vir::Insn &in)
{
    constexpr uint32_t DEPTH_MAX = 4;

    return f->insns[in.b].op != vir::Op::Iconst &&
           is_power_of_two(f, in.b, DEPTH_MAX) &&
           (!is_signed_division(in) || vir::is_nonnegative(f, in.a));
}

/* a division behind v in its block, which ends at `end`, of the numbers v takes the remainder of */
bool is_divided_later(const vir::Function *f, uint32_t v, uint32_t end)
{
    constexpr uint32_t reach = 32;

    for (uint32_t w = v + 1; w < std::min(end, v + reach); w++)
        if (is_division(f->insns[w]) && !is_remainder(f->insns[w]) &&
            divide_alike(f->insns[v], f->insns[w]))
            return true;
    return false;
}

/* the quotient of `in` by constant d; nonnegative: in.a is */
uint32_t quotient_by(const Quotient &by, const vir::Insn &in, uint64_t d,
                     bool nonnegative)
{
    if (in.flags & vir::VirInsnFlagExact && !is_remainder(in))
        return by.of_multiple(in.a, d, is_signed_division(in));
    if (!is_signed_division(in))
        return by.of_unsigned(in.a, d);
    const bool negative = static_cast<int64_t>(d) < 0;
    if (negative)
        d = -d;
    uint32_t made = 0;
    if (nonnegative)
        made = by.of_nonnegative(in.a, d);
    else
        made = by.of_signed(in.a, d);
    if (negative)
        made = by.add(vir::Op::Neg, in.type, made);
    return made;
}

} // namespace

bool constant_division_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *known = f->scratch;
    bool any_signed = false;
    uint32_t constants = 0, divisions = 0;
    bool any_power = false;
    uint64_t d = 0;

    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        divisions += is_division(f->insns[v]);
        if (!divides_by_constant(f, v, &d))
            continue;
        constants++;
        any_signed = any_signed || is_signed_division(f->insns[v]);
    }
    if (!divisions || !vir::cfg_build(f))
        return false;
    for (uint32_t v = f->constant_count; v < f->insn_count && !any_power; v++)
        any_power =
            is_division(f->insns[v]) && divides_by_power(f, f->insns[v]);
    if (!constants && divisions < 2 && !any_power)
        return false;
    if (!vir::dominators_build(f))
        return false;
    if (any_signed && !vir::known_bits_compute(f, ctx, known))
        any_signed = false;
    /* (a loop's counter too: by what enters the loop and what a round adds) */
    for (uint32_t v = f->constant_count; any_signed && v < f->insn_count; v++) {
        const vir::Insn &in = f->insns[v];
        const uint32_t sign = 8 * vir::type_size(in.type) - 1;
        if (is_division(in) && is_signed_division(in) &&
            divides_by_constant(f, v, &d) && (known[in.a] & 0xff) > sign &&
            vir::is_nonnegative(f, in.a))
            known[in.a] = (known[in.a] & ~0xffu) | sign;
    }
    vir::Editor ed(f);
    Quotients quotients;
    uint32_t done = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        bool any = false;

        for (uint32_t v = old.first; v < end; v++)
            any = any || is_division(f->insns[v]);
        if (!any)
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < end; v++) {
            vir::Insn in = f->insns[v];
            if (!is_division(in)) {
                ed.copy(v);
                continue;
            }
            const Quotient by = {.ed = ed,
                                 .at = v,
                                 .type = in.type,
                                 .bits = 8 * vir::type_size(in.type)};
            if (any_power && divides_by_power(f, in)) {
                uint32_t made = 0;
                if (is_remainder(in))
                    made = by.add(vir::Op::And, in.type, in.a,
                                  by.add(vir::Op::Sub, in.type, in.b,
                                         by.number(in.type, 1)));
                else
                    made = by.add(vir::Op::Lshr, in.type, in.a,
                                  by.add(vir::Op::Ctz, in.type, in.b, 0,
                                         vir::VirInsnFlagNz));
                ed.replace(v, made);
                done++;
                continue;
            }
            const bool by_constant = divides_by_constant(f, v, &d);
            uint32_t made = quotients.find(f, in, b);
            if (!made && by_constant && is_remainder(in) &&
                is_signed_division(in) && static_cast<int64_t>(d) < 0) {
                /* (x % -d is x % d) */
                d = -d;
                in.b = by.number(in.type, d);
            }
            if (!made) {
                if (by_constant) {
                    /* (z of the value's z | s << 8: it is below 2^z) */
                    made = quotient_by(by, in, d,
                                       any_signed &&
                                           (known[in.a] & 0xff) < by.bits);
                } else if (!is_remainder(in)) {
                    quotients.add(in, b, ed.copy(v));
                    continue;
                } else if (is_divided_later(f, v, end)) {
                    auto op = vir::Op::Udiv;
                    if (is_signed_division(in))
                        op = vir::Op::Sdiv;
                    made = by.add(op, in.type, in.a, in.b);
                } else {
                    ed.copy(v);
                    continue;
                }
                quotients.add(in, b, made);
            }
            if (is_remainder(in)) {
                const uint32_t whole =
                    by.add(vir::Op::Mul, in.type, made, in.b);
                made = by.add(vir::Op::Sub, in.type, in.a, whole);
            }
            ed.replace(v, made);
            done++;
        }
    }
    if (!ed.finish())
        return done != 0;
    if (!done)
        return false;
    ctx->changes += done;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
