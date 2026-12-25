/*
 * facts.c: backward value demand, independent of the target's register encoding: which results only
 * have their low 32 bits observed (vir_demand_low32_compute).
 *
 * low32[i] is 1 when no user reads more than the low half of instruction i's result, so a lowering
 * may use a 32-bit operation or skip a zero extension.  The facts only fall (1 to 0): reverse sweeps
 * settle straight-line uses at once and repeated sweeps carry full-width demand through block
 * parameters of loops, to a fixed point.  The target supplies whether its return ABI leaves the high
 * bits of a 32-bit result unused (ret32), because that is an ABI fact, not an IR one.  The array
 * is the caller's, with f->insn_count entries.  Only virtest calls it today; the lowerings do not use
 * it yet.
 */
#include <array>
#include <bit>
#include "common/attributes.h"
#include "vir-internal.h"

namespace vir
{

bool argument_is_word(const vir::Function *f, const vir::Insn &call, uint32_t k)
{
    const uint32_t *signature = &f->extra[call.b];
    const uint32_t group = signature[3 + 2 * k],
                   size = VIR_GROUP_SIZE(signature[4 + 2 * k]);

    /* (every group one value, none of them variable) */
    return VIR_SIGNATURE_GROUP_COUNT(signature[0]) == f->extra[call.c] &&
           VIR_GROUP_KIND(group) == vir::VirGroupReg &&
           VIR_GROUP_PIECE_COUNT(group) == 1 &&
           VIR_GROUP_CLASS(group, 0) == vir::VirClassInt && size && size <= 4;
}

void demand_low32_compute(vir::Function *f, bool ret32, uint8_t *low32)
{
    memset(low32, 1, f->insn_count);
    for (bool ch = true; ch;) {
        ch = false;
        for (uint32_t b = f->block_count; b-- > 0;)
            for (uint32_t i = f->blocks[b].first + f->blocks[b].insn_count;
                 i-- > f->blocks[b].first;) {
                vir::Insn x = f->insns[i];
                vir::OperandIterator it;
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
                vir::operand_iterator_init(&it, f, &x, false);
                while ((p = vir::operand_iterator_next(&it)))
                    if (low32[*p])
                        low32[*p] = 0, ch = true;
            }
    }
}

/* Possible one bits, bounded to a small local expression tree. A clear sign
 * bit proves that a signed i32 extension has the same value as zero extension. */
uint32_t value_possible_bits(const vir::Function *f, uint32_t v, unsigned depth)
{
    const vir::Insn *i = &f->insns[v];
    if (i->type != vir::Type::I32 || !depth)
        return UINT32_MAX;
    switch (i->op) {
    case vir::Op::Iconst:
        return i->b;
    case vir::Op::Load:
    case vir::Op::Ext:
        if (!(i->flags & vir::VirInsnFlagMs) &&
            VIR_INSN_FLAG_WIDTH_LOG2(i->flags) < 2)
            return VIR_INSN_FLAG_WIDTH_LOG2(i->flags) ? 0xffff : 0xff;
        return UINT32_MAX;
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
        return 1;
    case vir::Op::And:
        return vir::value_possible_bits(f, i->a, depth - 1) &
               vir::value_possible_bits(f, i->b, depth - 1);
    case vir::Op::Or:
    case vir::Op::Xor:
        return vir::value_possible_bits(f, i->a, depth - 1) |
               vir::value_possible_bits(f, i->b, depth - 1);
    case vir::Op::Shl:
    case vir::Op::Lshr: {
        const vir::Insn *shift = &f->insns[i->b];
        if (shift->op == vir::Op::Iconst && shift->b < 32 &&
            (shift->type == vir::Type::I32 || !shift->c)) {
            uint32_t k = shift->b;
            uint32_t mask = vir::value_possible_bits(f, i->a, depth - 1);
            if (i->op == vir::Op::Shl) {
                return mask << k;
            }
            return mask >> k;
        }
        return UINT32_MAX;
    }
    default:
        return UINT32_MAX;
    }
}

/* The high bits of i64 v known to be zero, over a small expression tree: zlib's crc_word
 * (`data = (data >> 8) ^ crc_table[data & 0xff]` eight times, then (z_crc_t)data) leaves
 * a value whose high 32 bits are zero, so its truncation needs no extension again. */
unsigned value_leading_zero_bits(const vir::Function *f, uint32_t v,
                                 unsigned depth)
{
    const vir::Insn *i = &f->insns[v];
    if (i->type != vir::Type::I64 || !depth)
        return 0;
    switch (i->op) {
    case vir::Op::Iconst: {
        uint64_t k = static_cast<uint64_t>(i->c) << 32 | i->b;
        return static_cast<unsigned>(std::countl_zero(k));
    }
    case vir::Op::Load:
    case vir::Op::Ext:
        if ((i->flags & vir::VirInsnFlagMs) ||
            VIR_INSN_FLAG_WIDTH_LOG2(i->flags) == 3)
            return 0;
        return 64 - (8u << VIR_INSN_FLAG_WIDTH_LOG2(i->flags));
    case vir::Op::And:
        return std::max(vir::value_leading_zero_bits(f, i->a, depth - 1),
                        vir::value_leading_zero_bits(f, i->b, depth - 1));
    case vir::Op::Or:
    case vir::Op::Xor:
        return std::min(vir::value_leading_zero_bits(f, i->a, depth - 1),
                        vir::value_leading_zero_bits(f, i->b, depth - 1));
    case vir::Op::Lshr: {
        const vir::Insn *shift = &f->insns[i->b];
        if (shift->op != vir::Op::Iconst || shift->c || shift->b >= 64)
            return 0;
        return std::min(64u, vir::value_leading_zero_bits(f, i->a, depth - 1) +
                                 shift->b);
    }
    default:
        return 0;
    }
}

/* Consecutive byte assembly. Keep this proof in VIR: targets choose
 * their unaligned load/reversal and separately check allocation edits. */
static uint32_t big_endian_address_match(const vir::Function *f, uint32_t v,
                                         uint64_t *off)
{
    for (unsigned depth = 0; depth < 8 && f->insns[v].op == vir::Op::Ptradd;
         depth++) {
        const vir::Insn *i = &f->insns[v], *k = &f->insns[i->b];
        if (k->op != vir::Op::Iconst)
            break;
        *off += static_cast<uint64_t>(k->c) << 32 | k->b;
        v = i->a;
    }
    return v;
}
static bool big_endian_word_match(const vir::Function *f, uint32_t v,
                                  uint32_t limit, unsigned width,
                                  uint32_t *last)
{
    uint32_t at = v, acc = v;
    if (limit - v < 4 * width - 3)
        return false;
    const vir::Insn *first = &f->insns[v];
    if (first->op != vir::Op::Load || first->type != vir::Type::I32 ||
        (first->flags & (vir::VirInsnFlagVol | 3)) ||
        ((first->flags & vir::VirInsnFlagMs) && width != 4))
        return false;
    /* A signed first byte is equivalent only when shifted to bit 24: its
	 * sign extension is discarded by the i32 shift. A 16-bit assembly would
	 * retain those sign bits and needs a different result extension. */
    uint64_t off = 0;
    uint32_t base = vir::big_endian_address_match(f, first->a, &off);
    for (unsigned byte = 0; byte < width; byte++) {
        uint32_t part = v;
        if (byte) {
            const vir::Insn *addr = &f->insns[++at];
            uint64_t delta = 0;
            if (addr->op != vir::Op::Ptradd ||
                vir::big_endian_address_match(f, at, &delta) != base ||
                delta - off != byte)
                return false;
            const vir::Insn *load = &f->insns[++at];
            if (load->op != vir::Op::Load || load->type != vir::Type::I32 ||
                load->a != at - 1 ||
                (load->flags & (vir::VirInsnFlagVol | vir::VirInsnFlagMs | 3)))
                return false;
            part = at;
        }
        if (byte + 1 < width) {
            const vir::Insn *shift = &f->insns[++at];
            if (shift->op != vir::Op::Shl)
                return false;
            const vir::Insn *k = &f->insns[shift->b];
            if (shift->op != vir::Op::Shl || shift->type != vir::Type::I32 ||
                shift->a != part || k->op != vir::Op::Iconst ||
                k->b != 8 * (width - byte - 1) || k->c)
                return false;
            part = at;
        }
        if (byte) {
            const vir::Insn *join = &f->insns[++at];
            if (join->op != vir::Op::Or || join->type != vir::Type::I32 ||
                !((join->a == acc && join->b == part) ||
                  (join->b == acc && join->a == part)))
                return false;
        }
        acc = at;
    }
    *last = at;
    return true;
}
unsigned big_endian_read_match(const vir::Function *f, const uint8_t *uses,
                               uint32_t first, uint32_t limit, uint32_t *last)
{
    uint32_t end = 0;
    if (first >= limit || limit > f->insn_count)
        return 0;
    unsigned width = 0;
    if (vir::big_endian_word_match(f, first, limit, 4, &end)) {
        width = 4;
    } else if (vir::big_endian_word_match(f, first, limit, 2, &end)) {
        width = 2;
    } else {
        width = 0;
    }
    if (!width)
        return 0;
    if (width == 4 && limit - end > 18) {
        const vir::Insn *ext = &f->insns[end + 1], *shift = &f->insns[end + 2],
                        *addr = &f->insns[end + 3];
        const vir::Insn *k = nullptr;
        if (shift->op == vir::Op::Shl) {
            k = &f->insns[shift->b];
        } else {
            k = &f->insns[0];
        }
        uint32_t low = 0;
        uint64_t a = 0, b = 0;
        if (ext->op == vir::Op::Ext && ext->type == vir::Type::I64 &&
            ext->flags == 2 && ext->a == end && shift->op == vir::Op::Shl &&
            shift->type == vir::Type::I64 && shift->a == end + 1 &&
            k->op == vir::Op::Iconst && k->b == 32 && !k->c &&
            addr->op == vir::Op::Ptradd &&
            vir::big_endian_address_match(f, end + 3, &b) ==
                vir::big_endian_address_match(f, f->insns[first].a, &a) &&
            b - a == 4 &&
            vir::big_endian_word_match(f, end + 4, limit, 4, &low) &&
            f->insns[end + 4].a == end + 3 && low + 2 < limit) {
            const vir::Insn *le = &f->insns[low + 1],
                            *join = &f->insns[low + 2];
            if (le->op == vir::Op::Ext && le->type == vir::Type::I64 &&
                le->flags == 2 && le->a == low && join->op == vir::Op::Or &&
                join->type == vir::Type::I64 &&
                ((join->a == end + 2 && join->b == low + 1) ||
                 (join->b == end + 2 && join->a == low + 1)))
                width = 8, end = low + 2;
        }
    }
    /* Every skipped definition is private to this expression. This also
	 * handles the second half's shared pointer without allowing outside uses. */
    std::array<uint8_t, 40> internal = {0};
    if (end - first >= sizeof internal)
        return 0;
    for (uint32_t v = first; v <= end; v++) {
        vir::Insn i = f->insns[v];
        vir::OperandIterator it;
        uint32_t *p = nullptr;
        vir::operand_iterator_init(&it, VUNCONST(vir::Function *, f), &i,
                                   false);
        while ((p = vir::operand_iterator_next(&it)))
            if (*p >= first && *p <= end)
                internal[*p - first]++;
    }
    for (uint32_t v = first; v < end; v++)
        if (uses[v] != internal[v - first])
            return 0;
    *last = end;
    return width;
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
