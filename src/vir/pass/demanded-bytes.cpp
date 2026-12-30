/*
 * demanded-bytes: an extension or a mask that changes only bytes nobody reads is its operand.
 * What redundant-extensions asks of a value's operand (what it holds), this asks of its readers.
 *
 *     v2:i32 = ext.1u v0              v4:i32 = add v0, v1
 *     v3:i32 = ext.1u v1       =>     v5:i64 = ext.4u v4
 *     v4:i32 = add v2, v3             ret v5 byte
 *     v5:i32 = ext.1u v4
 *     v6:i64 = ext.4u v5
 *     ret v6 byte
 *
 * `unsigned char f(unsigned char a, unsigned char b) { return a + b; }`: every operation on a
 * narrow type is one on int with an extension of each operand and of its result.
 *
 * Backwards, to a fixed point, in f->scratch: the bytes of each value that are read, 0, 1, 2, 4 or
 * 8.  A narrow store or return reads its own; the low bytes of a sum, a difference, a product or a
 * bitwise operation take only those of the operands, a right shift by a constant as many bits
 * more and a left shift as many fewer (`(uint64_t)mask << 32` of an int: not its sign); a call an argument's lower half, where the type has no more; an extension reads its source, a mask the bytes it has; the arguments of a jump what the
 * parameters are read for.  Any other reader reads all of it.
 *
 * An extension to 64 bits that is not needed becomes ext.4u, no instruction on either target.  An
 * operation read only in part may now wrap where its operands no longer fit: it loses nsw and
 * nuw.
 */
#include <algorithm>
#include <bit>

#include "../vir-internal.h"
#include "common/span.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t EveryByte = 8;

bool is_word(vir::Type t)
{
    return t == vir::Type::I32 || t == vir::Type::I64;
}

/* the least of 1, 2, 4 and 8 bytes that hold so many bits */
uint32_t bytes_of(uint32_t bits)
{
    if (bits > 32)
        return EveryByte;
    return std::bit_ceil(std::max(bits, 8u)) / 8;
}

/* the operand an `and` with a constant masks, and the mask */
bool masked_operand(const vir::Function *f, const vir::Insn &in, uint32_t *v,
                    uint64_t *mask)
{
    if (in.op != vir::Op::And || !is_word(in.type))
        return false;
    *v = in.a;
    if (vir::alias::integer_constant(f, in.b, mask))
        return true;
    *v = in.b;
    return vir::alias::integer_constant(f, in.a, mask);
}

struct Demand {
    vir::Function *f = nullptr;
    uint32_t *bytes = nullptr;
    bool raised = false;

    void raise(uint32_t v, uint32_t n)
    {
        if (bytes[v] >= n)
            return;
        bytes[v] = n;
        raised = true;
    }

    /* what in, read for n bytes, reads of its operands; false: all of each */
    bool of_operation(const vir::Insn &in, uint32_t n)
    {
        uint64_t k = 0;
        uint32_t v = 0;

        if (!is_word(in.type))
            return false;
        switch (in.op) {
        case vir::Op::Ext:
            raise(in.a, std::min(n, 1u << vir::insn_width_log2(in.flags)));
            return true;
        case vir::Op::Trunc:
        case vir::Op::Neg:
        case vir::Op::Not:
            raise(in.a, n);
            return true;
        case vir::Op::And:
            if (n && masked_operand(f, in, &v, &k))
                n = std::min(
                    n, bytes_of(static_cast<uint32_t>(std::bit_width(k))));
            raise(in.a, n);
            raise(in.b, n);
            return true;
        case vir::Op::Or:
        case vir::Op::Xor:
        case vir::Op::Add:
        case vir::Op::Sub:
        case vir::Op::Mul:
            raise(in.a, n);
            raise(in.b, n);
            return true;
        case vir::Op::Shl: {
            uint32_t read = n;
            if (n && vir::alias::integer_constant(f, in.b, &k) &&
                k < uint64_t{8} * n)
                read = bytes_of(8 * n - static_cast<uint32_t>(k));
            raise(in.a, read);
            raise(in.b, EveryByte);
            return true;
        }
        case vir::Op::Lshr:
        case vir::Op::Ashr:
            if (!vir::alias::integer_constant(f, in.b, &k) || k >= 64)
                return false;
            if (n)
                raise(in.a, bytes_of(8 * n + static_cast<uint32_t>(k)));
            raise(in.b, EveryByte);
            return true;
        case vir::Op::Select:
            raise(in.a, EveryByte);
            raise(in.b, n);
            raise(in.c, n);
            return true;
        default:
            return false;
        }
    }

    void of_call(const vir::Insn &in)
    {
        raise(in.a, EveryByte);
        for (uint32_t k = 0; k < f->extra[in.c]; k++) {
            uint32_t read = EveryByte;
            if (vir::argument_is_word(f, in, k))
                read = 4;
            raise(f->extra[in.c + 1 + k], read);
        }
    }

    void of(uint32_t i)
    {
        vir::Insn in = f->insns[i];

        if (in.op == vir::Op::Br) {
            const vir::Block &to = f->blocks[in.a];
            for (uint32_t k = 0; k < to.parameter_count; k++)
                raise(f->extra[in.c + k], bytes[to.first + k]);
            return;
        }
        if (in.op == vir::Op::Ret && (in.flags & 3)) {
            raise(f->extra[in.c + 1], in.flags & 3);
            return;
        }
        if (in.op == vir::Op::Store && is_word(f->insns[in.b].type)) {
            raise(in.a, EveryByte);
            raise(in.b, 1u << vir::insn_width_log2(in.flags));
            return;
        }
        if (in.op == vir::Op::Call) {
            of_call(in);
            return;
        }
        if (of_operation(in, bytes[i]))
            return;
        const uint32_t *p = nullptr;
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while ((p = vir::operand_iterator_next(&it)))
            raise(*p, EveryByte);
    }

    /* false: the blocks have no order (a bad function) */
    bool compute()
    {
        vir::Context *x = vir::context_get();
        uint32_t *off = x->bs[0], *order = x->bs[1];

        if (!vir::successors_build(f, off, x->sc))
            return false;
        vir::blocks_postorder(f, off, x->sc, order, x->bs[2], x->bs[3]);
        memset(bytes, 0, f->insn_count * sizeof *bytes);
        do {
            raised = false;
            for (const uint32_t b : common::vspan(order, f->block_count)) {
                const vir::Block &k = f->blocks[b];
                for (uint32_t i = k.first + k.insn_count; i-- > k.first;)
                    of(i);
            }
        } while (raised);
        return true;
    }

    /* the operand that i, an extension or a mask, equals in the bytes that are read, or i */
    uint32_t same_in_demand(uint32_t i) const
    {
        const vir::Insn &in = f->insns[i];
        uint64_t mask = 0;
        uint32_t v = 0;

        if (in.op == vir::Op::Ext && f->insns[in.a].type == in.type &&
            bytes[i] <= 1u << vir::insn_width_log2(in.flags))
            return in.a;
        /* (the register a word was taken from) */
        if (in.op == vir::Op::Ext && bytes[i] <= 4 &&
            bytes[i] <= 1u << vir::insn_width_log2(in.flags) &&
            f->insns[in.a].op == vir::Op::Trunc &&
            f->insns[f->insns[in.a].a].type == in.type)
            return f->insns[in.a].a;
        if (masked_operand(f, in, &v, &mask) &&
            static_cast<uint32_t>(std::countr_one(mask)) >= 8 * bytes[i])
            return v;
        return i;
    }

    /* i extends an i32 to 64 bits, and what it puts above its source is not read */
    bool extends_unread(uint32_t i) const
    {
        const vir::Insn &in = f->insns[i];

        return in.op == vir::Op::Ext && in.type == vir::Type::I64 &&
               f->insns[in.a].type == vir::Type::I32 && in.flags != 2 &&
               bytes[i] <= 1u << vir::insn_width_log2(in.flags);
    }
};

bool may_be_marked_no_wrap(vir::Op op)
{
    return op == vir::Op::Add || op == vir::Op::Sub || op == vir::Op::Mul ||
           op == vir::Op::Shl || op == vir::Op::Neg;
}

} // namespace

bool demanded_bytes_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t *same = vir::context_get()->auxiliary;
    Demand demand = {.f = f, .bytes = f->scratch};
    uint64_t changes = 0;

    if (!demand.compute())
        return false;
    for (uint32_t i = 0; i < f->constant_count; i++)
        same[i] = i;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        same[i] = demand.same_in_demand(i);
        if (same[i] != i) {
            changes++;
        } else if (demand.extends_unread(i)) {
            f->insns[i].flags = 2; /* ext.4u */
            changes++;
        }
    }
    if (!changes)
        return false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        uint32_t *p = nullptr;

        if (same[i] != i) {
            in = vir::Insn{.op = vir::Op::Nop,
                           .type = vir::Type::Void,
                           .flags = 0,
                           .a = 0,
                           .b = 0,
                           .c = 0};
            continue;
        }
        if (may_be_marked_no_wrap(in.op) && is_word(in.type) &&
            (demand.bytes[i] < vir::type_size(in.type) ||
             (in.op == vir::Op::Shl &&
              demand.bytes[in.a] < vir::type_size(in.type))))
            in.flags = 0;
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while ((p = vir::operand_iterator_next(&it)))
            while (same[*p] != *p)
                *p = same[*p];
    }
    ctx->changes += changes + vir::function_compact(f);
    vir::dead_values_remove(f); /* the conversions the extensions read */
    return true;
}

} // namespace vir
