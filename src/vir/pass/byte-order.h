/* byte-order.h: which byte of which value each byte of an integer is, through ors and additions whose
   bytes do not overlap, shifts by whole bytes and masks of whole bytes (byte-order, byte-loads).
   Anything else is a value of its own, and so is what has several readers, which also bounds the
   search: each value has one way to it. */
#ifndef VIR_PASS_BYTE_ORDER_H
#define VIR_PASS_BYTE_ORDER_H

#include <algorithm>
#include <array>
#include <cstdint>

#include "../vir-internal.h"
#include "vir/alias.h"

namespace vir
{

inline constexpr int8_t ZERO = -1; /* a byte that is zero */

/* operations between a swap and a byte of its source: `x << 8 | byte` eight times is 16 */
inline constexpr uint32_t DEPTH_MOST = 24;

struct ByteSources {
    /* per byte, the lowest first: the value it comes from, and which byte of that */
    std::array<uint32_t, 8> source = {};
    std::array<int8_t, 8> from = {};
};

struct ByteOrder {
    const vir::Function *f;
    const uint8_t *uses;

    ByteSources itself(uint32_t v) const;
    ByteSources find(uint32_t v, uint32_t depth) const;
    ByteSources operand(uint32_t v, uint32_t depth) const;
    static bool joined(const ByteSources &one, const ByteSources &other,
                       bool added, ByteSources *out);
    static bool shifted(const ByteSources &x, uint64_t count, bool left,
                        uint32_t size, ByteSources *out);
    static bool masked(const ByteSources &x, uint64_t mask, uint32_t size,
                       ByteSources *out);
};

/* the bytes of v above the first so many are zero */
inline uint32_t bytes_not_zero(const vir::Function *f, uint32_t v)
{
    uint32_t size = vir::type_size(f->insns[v].type);

    /* (an extension of an extension, or of a masked value) */
    while (v >= f->constant_count) {
        const vir::Insn &in = f->insns[v];
        const bool is_signed = in.flags & vir::VirInsnFlagMs;
        uint64_t mask = 0;

        if (in.op == vir::Op::Load && !is_signed)
            return std::min(size, vir::alias::access_bytes(f, &in));
        if (in.op == vir::Op::Ext && !is_signed)
            size = std::min(size, 1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags));
        else if (in.op == vir::Op::And &&
                 vir::alias::integer_constant(f, in.b, &mask) && mask == 0xff)
            size = 1;
        else if (in.op == vir::Op::And && mask == 0xffff)
            size = std::min(size, 2u);
        else
            break;
        v = in.a;
    }
    return size;
}

inline ByteSources ByteOrder::itself(uint32_t v) const
{
    const uint32_t size = bytes_not_zero(f, v);
    ByteSources out;

    for (uint32_t i = 0; i < 8; i++) {
        out.source[i] = v;
        out.from[i] = ZERO;
        if (i < size)
            out.from[i] = static_cast<int8_t>(i);
    }
    return out;
}

/* one | other, or one + other, which carries nothing where no byte is in both */
inline bool ByteOrder::joined(const ByteSources &one, const ByteSources &other,
                              bool added, ByteSources *out)
{
    *out = one;
    for (uint32_t i = 0; i < 8; i++) {
        if (one.from[i] == ZERO) {
            out->from[i] = other.from[i];
            out->source[i] = other.source[i];
        } else if (other.from[i] != ZERO &&
                   (added || other.from[i] != one.from[i] ||
                    other.source[i] != one.source[i]))
            return false;
    }
    return true;
}

inline bool ByteOrder::shifted(const ByteSources &x, uint64_t count, bool left,
                               uint32_t size, ByteSources *out)
{
    const uint64_t step = count / 8;

    if (count % 8 || step >= size)
        return false;
    *out = x;
    for (uint32_t i = 0; i < size; i++) {
        uint64_t byte = 0;

        out->from[i] = ZERO;
        if (left && i >= step)
            byte = i - step;
        else if (!left && i + step < size)
            byte = i + step;
        else
            continue;
        out->from[i] = x.from[byte];
        out->source[i] = x.source[byte];
    }
    return true;
}

inline bool ByteOrder::masked(const ByteSources &x, uint64_t mask,
                              uint32_t size, ByteSources *out)
{
    *out = x;
    for (uint32_t i = 0; i < size; i++) {
        const uint64_t byte = mask >> 8 * i & 0xff;

        if (!byte)
            out->from[i] = ZERO;
        else if (byte != 0xff)
            return false;
    }
    return true;
}

inline ByteSources ByteOrder::operand(uint32_t v, uint32_t depth) const
{
    if (uses[v] != 1 || !depth)
        return itself(v);
    return find(v, depth - 1);
}

inline ByteSources ByteOrder::find(uint32_t v, uint32_t depth) const
{
    const vir::Insn &in = f->insns[v];
    const uint32_t size = vir::type_size(in.type);
    uint64_t k = 0;
    ByteSources out = {};

    if (v < f->constant_count ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64))
        return itself(v);
    switch (in.op) {
    case vir::Op::Or:
    case vir::Op::Add: {
        const ByteSources one = operand(in.a, depth);

        if (joined(one, operand(in.b, depth), in.op == vir::Op::Add, &out))
            return out;
        break;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
        if (vir::alias::integer_constant(f, in.b, &k) &&
            shifted(operand(in.a, depth), k, in.op == vir::Op::Shl, size, &out))
            return out;
        break;
    case vir::Op::And:
        if (vir::alias::integer_constant(f, in.b, &k) &&
            masked(operand(in.a, depth), k, size, &out))
            return out;
        break;
    case vir::Op::Ext:
        if (!(in.flags & vir::VirInsnFlagMs) &&
            masked(operand(in.a, depth),
                   (1ull << (8u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags))) - 1,
                   size, &out))
            return out;
        break;
    case vir::Op::Trunc:
        if (masked(operand(in.a, depth), 0xffffffff, 8, &out))
            return out;
        break;
    default:
        break;
    }
    return itself(v);
}

} // namespace vir

#endif
