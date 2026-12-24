/*
 * lane-division: the unsigned division of eight 16-bit lanes, `udiv` on i16x8, which no x86-64
 * instruction does, becomes what one does.
 *
 *     v2:i16x8 = vsplat 255                 v2:i16x8 = vsplat 32897
 *     v3:i16x8 = udiv v1, v2        =>      v3:i16x8 = umulhi v1, v2
 *                                           v4:i16x8 = lshr v3, 7
 *
 * By one constant in every lane: a shift, or the high half of a product (vir/word-division.h).
 * By anything else: lane by lane, as the front end would have made it.  The front end leaves the
 * division whole because `x / divisor` of a vector class has a divisor that is only a constant
 * once the class's operator and constructor are inlined and the slots between them are gone
 * (Skia's `(x + 127) / 255` of skvx vectors: sixteen `div` instructions).
 *
 * The x86-64 lowering has no `udiv` of lanes: the row is required.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/word-division.h"

namespace vir
{

namespace
{

/* the 16-bit constant in all eight lanes of v; 0: none, or not one */
uint32_t one_divisor(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    const vir::Insn &in = f->insns[v];
    std::array<uint32_t, 4> words = {};

    if (in.op == vir::Op::Vconst && vir::type_size(in.type) == 16) {
        for (uint32_t i = 0; i < 4; i++)
            words[i] = f->extra[in.a + i];
    } else if (in.op == vir::Op::Vsplat &&
               f->insns[in.a].op == vir::Op::Iconst) {
        const vir::Insn &lane = f->insns[in.a];
        words[0] = words[1] = lane.b;
        if (in.type == vir::Type::I64x2)
            words[1] = lane.c;
        else if (in.type == vir::Type::I16x8)
            words[0] = words[1] = (lane.b & 0xffff) * 0x10001;
        words[2] = words[0];
        words[3] = words[1];
    }
    const uint32_t divisor = words[0] & 0xffff;
    for (const uint32_t word : words)
        if (word != divisor * 0x10001)
            return 0;
    return divisor;
}

struct Division {
    vir::Editor &ed;
    uint32_t
        at; /* the division, whose source location the new instructions have */

    uint32_t add(vir::Op op, vir::Type type, uint32_t a, uint32_t b,
                 uint32_t c = 0) const
    {
        return ed.insert(
            vir::Insn{.op = op, .type = type, .a = a, .b = b, .c = c}, at);
    }
    uint32_t number(uint32_t k) const
    {
        return add(vir::Op::Iconst, vir::Type::I32, 0, k);
    }
    uint32_t shifted(uint32_t x, uint32_t count) const
    {
        if (!count)
            return x;
        return add(vir::Op::Lshr, vir::Type::I16x8, x, number(count));
    }

    uint32_t by_constant(uint32_t x, uint32_t divisor) const
    {
        const vir::WordDivision by = vir::word_division(divisor);
        constexpr vir::Type lanes = vir::Type::I16x8;
        if (!by.multiplier)
            return shifted(x, by.shift);
        const uint32_t factor =
            add(vir::Op::Vsplat, lanes, number(by.multiplier), 0);
        uint32_t high = add(vir::Op::Umulhi, lanes, x, factor);
        if (by.wide) {
            const uint32_t rest = add(vir::Op::Sub, lanes, x, high);
            high = add(vir::Op::Add, lanes, shifted(rest, 1), high);
        }
        return shifted(high, by.shift);
    }

    /* two lanes from each 32-bit one */
    uint32_t by_lanes(uint32_t x, uint32_t y) const
    {
        constexpr vir::Type words = vir::Type::I32x4;
        const uint32_t dividends = add(vir::Op::Bitcast, words, x, 0);
        const uint32_t divisors = add(vir::Op::Bitcast, words, y, 0);
        const uint32_t half = number(16), low = number(0xffff);
        uint32_t made = add(vir::Op::Vsplat, words, number(0), 0);
        for (uint32_t i = 0; i < 4; i++) {
            constexpr vir::Type word = vir::Type::I32;
            const uint32_t a = add(vir::Op::Vextract, word, dividends, i);
            const uint32_t b = add(vir::Op::Vextract, word, divisors, i);
            /* (each in a statement: the order of a call's arguments is the host compiler's) */
            const uint32_t low_a = add(vir::Op::And, word, a, low);
            const uint32_t low_b = add(vir::Op::And, word, b, low);
            const uint32_t first = add(vir::Op::Udiv, word, low_a, low_b);
            const uint32_t high_a = add(vir::Op::Lshr, word, a, half);
            const uint32_t high_b = add(vir::Op::Lshr, word, b, half);
            const uint32_t second = add(vir::Op::Udiv, word, high_a, high_b);
            const uint32_t both = add(vir::Op::Or, word, first,
                                      add(vir::Op::Shl, word, second, half));
            made = add(vir::Op::Vinsert, words, made, both, i);
        }
        return add(vir::Op::Bitcast, vir::Type::I16x8, made, 0);
    }
};

bool divides_lanes(const vir::Insn &in)
{
    return in.op == vir::Op::Udiv && in.type == vir::Type::I16x8;
}

} // namespace

bool lane_division_run(vir::Function *f, vir::PassContext *ctx)
{
    vir::Editor ed(f);
    uint32_t done = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        bool any = false;

        for (uint32_t v = old.first; v < end; v++)
            any = any || divides_lanes(f->insns[v]);
        if (!any)
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < end; v++) {
            const vir::Insn in = f->insns[v];
            if (!divides_lanes(in)) {
                ed.copy(v);
                continue;
            }
            const Division division = {.ed = ed, .at = v};
            const uint32_t divisor = one_divisor(f, in.b);
            if (divisor)
                ed.replace(v, division.by_constant(in.a, divisor));
            else
                ed.replace(v, division.by_lanes(in.a, in.b));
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
