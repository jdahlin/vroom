/*
 * facts.c: backward value demand, independent of the target's register encoding: which results only
 * have their low 32 bits observed (vir_demand_low32_compute).
 *
 * low32[i] is 1 when no user reads more than the low half of instruction i's result, so a lowering
 * may use a 32-bit operation or skip a zero extension.  The facts only fall (1 to 0): reverse sweeps
 * settle straight-line uses at once, a walk of each block after those it goes to settles block
 * parameters outside loops, and repeated walks carry full-width demand around loops, to a fixed
 * point.  The target supplies whether its return ABI leaves the high bits of a 32-bit result unused
 * (ret32), because that is an ABI fact, not an IR one.  The array is the caller's, with
 * f->insn_count entries.
 */
#include <array>
#include <bit>
#include "common/attributes.h"
#include "common/span.h"
#include "vir-internal.h"

namespace vir
{

bool argument_is_word(const vir::Function *f, const vir::Insn &call, uint32_t k)
{
    const uint32_t *signature = &f->extra[call.b];
    const uint32_t group = signature[3 + 2 * k],
                   size = vir::group_size(signature[4 + 2 * k]);

    /* (every group one value, none of them variable) */
    return vir::signature_group_count(signature[0]) == f->extra[call.c] &&
           vir::group_kind(group) == vir::VirGroupReg &&
           vir::group_piece_count(group) == 1 &&
           vir::group_class(group, 0) == vir::VirClassInt && size && size <= 4;
}

/* an operation on i32, or a compare of the low halves (copies_bypass) */
static bool reads_low_half(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        return in.type == vir::Type::I32;
    case vir::Op::Icmp:
        return in.flags & vir::VirInsnFlagLowHalf;
    default:
        return false;
    }
}

void demand_low32_compute(vir::Function *f, bool ret32, uint8_t *low32)
{
    vir::Context *context = vir::context_get();
    uint32_t *offsets = context->bs[0], *order = context->bs[1];

    if (!vir::successors_build(f, offsets, context->sc)) {
        memset(low32, 0, f->insn_count); /* (nothing is known) */
        return;
    }
    vir::blocks_postorder(f, offsets, context->sc, order, context->bs[2],
                          context->bs[3]);
    memset(low32, 1, f->insn_count);
    for (bool ch = true; ch;) {
        ch = false;
        for (const uint32_t b : common::vspan(order, f->block_count))
            for (uint32_t i = f->blocks[b].first + f->blocks[b].insn_count;
                 i-- > f->blocks[b].first;) {
                vir::Insn x = f->insns[i];
                vir::OperandIterator it{};
                uint32_t *p = nullptr;

                if (x.op == vir::Op::Trunc ||
                    (x.op == vir::Op::Ret &&
                     ret32)) /* (a 32-bit return's upper half is unspecified) */
                    continue;
                if (x.op == vir::Op::Br) {
                    const vir::Block *t = &f->blocks[x.a];

                    for (uint32_t j = 0; j < t->parameter_count; j++) {
                        uint32_t a = f->extra[x.c + j];

                        if (!low32[t->first + j] && low32[a])
                            low32[a] = 0, ch = true;
                    }
                    continue;
                }
                if (x.op == vir::Op::Select &&
                    low32[i]) { /* its values are read as it is */
                    if (low32[x.a])
                        low32[x.a] = 0, ch = true;
                    continue;
                }
                if (x.op ==
                    vir::Op::
                        Call) { /* an integer argument of 4 bytes or less: its upper half is unspecified */
                    for (uint32_t k = 0; k < f->extra[x.c]; k++) {
                        uint32_t a = f->extra[x.c + 1 + k];

                        if (!vir::argument_is_word(f, x, k) && low32[a])
                            low32[a] = 0, ch = true;
                    }
                    if (low32[x.a])
                        low32[x.a] = 0, ch = true;
                    continue;
                }
                /* (an i64 that an operation on i32 reads: copies_bypass) */
                const bool is_low = reads_low_half(x);
                it = vir::operand_iterator(f, &x, false);
                while ((p = vir::operand_iterator_next(&it)))
                    if (low32[*p] &&
                        (!is_low || f->insns[*p].type == vir::Type::I32))
                        low32[*p] = 0, ch = true;
            }
    }
}

/* Possible one bits, bounded to a small local expression tree. A clear sign
 * bit proves that a signed i32 extension has the same value as zero extension. */
uint64_t value_possible_bits(const vir::Function *f, uint32_t v, unsigned depth)
{
    const vir::Insn &in = f->insns[v];
    const uint64_t all = in.type == vir::Type::I32 ? UINT32_MAX : UINT64_MAX;
    const unsigned width = vir::insn_width_log2(in.flags);

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) || !depth)
        return all;
    switch (in.op) {
    case vir::Op::Iconst:
        return (in.b | static_cast<uint64_t>(in.c) << 32) & all;
    case vir::Op::Load:
        if (const uint32_t bits = vir::load_facts(in.c).bits)
            return UINT64_MAX >> (64 - bits) & all;
        if ((in.flags & vir::VirInsnFlagMs) || width == 3)
            return all;
        return UINT64_MAX >> (64 - (8u << width)) & all;
    case vir::Op::Ext:
        if ((in.flags & vir::VirInsnFlagMs) || width == 3)
            return all;
        return UINT64_MAX >> (64 - (8u << width)) & all &
               vir::value_possible_bits(f, in.a, depth - 1);
    case vir::Op::Trunc: {
        const vir::Insn &from = f->insns[in.a];
        const uint32_t passed = from.flags & 3;

        /* (a narrow unsigned argument, extended by the caller) */
        if (from.op == vir::Op::Param && passed &&
            !(from.flags & vir::VirInsnFlagMs))
            return (1u << 8 * passed) - 1;
        return vir::value_possible_bits(f, in.a, depth - 1) & all;
    }
    case vir::Op::Select:
        return vir::value_possible_bits(f, in.b, depth - 1) |
               vir::value_possible_bits(f, in.c, depth - 1);
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
    case vir::Op::Carry:
        return 1;
    case vir::Op::And:
        return vir::value_possible_bits(f, in.a, depth - 1) &
               vir::value_possible_bits(f, in.b, depth - 1);
    case vir::Op::Or:
    case vir::Op::Xor:
        return vir::value_possible_bits(f, in.a, depth - 1) |
               vir::value_possible_bits(f, in.b, depth - 1);
    case vir::Op::Shl:
    case vir::Op::Lshr: {
        const vir::Insn &count = f->insns[in.b];
        /* (a count beyond the width is taken modulo it) */
        if (count.op != vir::Op::Iconst ||
            count.b >= 8 * vir::type_size(in.type) ||
            (count.type == vir::Type::I64 && count.c))
            return all;
        const uint64_t bits = vir::value_possible_bits(f, in.a, depth - 1);
        return in.op == vir::Op::Shl ? bits << count.b & all : bits >> count.b;
    }
    default:
        return all;
    }
}

/* sext(shl.nsw.i32 x,k) == shl.i64(sext(x),k) on every defined input.
 * Allocation, use counts, block boundaries and legal hardware scales belong
 * to the consumer; this rule adds no lifetime or new IR definition. */
bool sign_extend_shift_match(const vir::Function *f, uint32_t v,
                             unsigned *count)
{
    if (v >= f->insn_count || f->insn_count - v < 2)
        return false;
    const vir::Insn *shift = &f->insns[v], *ext = &f->insns[v + 1];
    if (shift->op != vir::Op::Shl || shift->type != vir::Type::I32 ||
        !(shift->flags & vir::VirInsnFlagNsw) || ext->op != vir::Op::Ext ||
        ext->type != vir::Type::I64 || ext->flags != (2 | vir::VirInsnFlagMs) ||
        ext->a != v)
        return false;
    const vir::Insn *k = &f->insns[shift->b];
    if (k->op != vir::Op::Iconst || k->b >= 32 || k->c)
        return false;
    *count = k->b;
    return true;
}

} // namespace vir
