/*
 * byte-swap: shifts, masks and ors that put the bytes of a value in the opposite order are one
 * bswap, as clang finds them (C has no other way to write it).
 *
 *     (x >> 24) | (x >> 8 & 0xff00) | (x << 8 & 0xff0000) | (x << 24)    =>    bswap x
 *
 * For each `or`, which byte of which value each of its bytes is: through ors whose bytes do not
 * overlap, shifts by whole bytes and masks of whole bytes.  Anything else is a value of its own, and
 * so is what has several readers (which also bounds the search: each value has one way to it).
 * The instructions left unread go.
 */
#include <array>

#include "common/scoped-cleanup.h"

#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr int8_t ZERO = -1; /* a byte that is zero */

/* operations between a swap and a byte of its source: `x << 8 | byte` eight times is 16 */
constexpr uint32_t DEPTH_MOST = 24;

struct Bytes {
    uint32_t source = 0; /* the value they come from */
    std::array<int8_t, 8> from =
        {}; /* per byte, the lowest first: which byte of source */
};

struct ByteOrder {
    const vir::Function *f;
    const uint8_t *uses;

    bool constant(uint32_t v, uint64_t *k) const
    {
        const vir::Insn &in = f->insns[v];

        if (v >= f->constant_count || in.op != vir::Op::Iconst)
            return false;
        *k = in.b | static_cast<uint64_t>(in.c) << 32;
        return true;
    }
    Bytes itself(uint32_t v) const;
    Bytes find(uint32_t v, uint32_t depth) const;
    Bytes operand(uint32_t v, uint32_t depth) const;
    bool joined(const Bytes &one, const Bytes &other, Bytes *out) const;
    static bool shifted(const Bytes &x, uint64_t count, bool left,
                        uint32_t size, Bytes *out);
    static bool masked(const Bytes &x, uint64_t mask, uint32_t size,
                       Bytes *out);
};

Bytes ByteOrder::itself(uint32_t v) const
{
    const uint32_t size = vir::type_size(f->insns[v].type);
    Bytes out = {.source = v};

    for (uint32_t i = 0; i < 8; i++) {
        out.from[i] = ZERO;
        if (i < size)
            out.from[i] = static_cast<int8_t>(i);
    }
    return out;
}

bool ByteOrder::joined(const Bytes &one, const Bytes &other, Bytes *out) const
{
    if (one.source != other.source)
        return false;
    *out = one;
    for (uint32_t i = 0; i < 8; i++) {
        if (one.from[i] == ZERO)
            out->from[i] = other.from[i];
        else if (other.from[i] != ZERO && other.from[i] != one.from[i])
            return false;
    }
    return true;
}

bool ByteOrder::shifted(const Bytes &x, uint64_t count, bool left,
                        uint32_t size, Bytes *out)
{
    const uint64_t step = count / 8;

    if (count % 8 || step >= size)
        return false;
    *out = x;
    for (uint32_t i = 0; i < size; i++) {
        out->from[i] = ZERO;
        if (left && i >= step)
            out->from[i] = x.from[i - step];
        else if (!left && i + step < size)
            out->from[i] = x.from[i + step];
    }
    return true;
}

bool ByteOrder::masked(const Bytes &x, uint64_t mask, uint32_t size, Bytes *out)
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

Bytes ByteOrder::operand(uint32_t v, uint32_t depth) const
{
    if (uses[v] != 1 || !depth)
        return itself(v);
    return find(v, depth - 1);
}

Bytes ByteOrder::find(uint32_t v, uint32_t depth) const
{
    const vir::Insn &in = f->insns[v];
    const uint32_t size = vir::type_size(in.type);
    uint64_t k = 0;
    Bytes out = {};

    if (v < f->constant_count ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64))
        return itself(v);
    switch (in.op) {
    case vir::Op::Or: {
        const Bytes one = operand(in.a, depth);

        if (joined(one, operand(in.b, depth), &out))
            return out;
        break;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
        if (constant(in.b, &k) &&
            shifted(operand(in.a, depth), k, in.op == vir::Op::Shl, size, &out))
            return out;
        break;
    case vir::Op::And:
        if (constant(in.b, &k) && masked(operand(in.a, depth), k, size, &out))
            return out;
        break;
    default:
        break;
    }
    return itself(v);
}

} // namespace

bool byte_swap_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t made = 0;
    common::AutoFree uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));

    if (!uses)
        return false;
    vir::uses_count(f, uses.get());
    const ByteOrder order = {.f = f, .uses = uses.get()};

    for (uint32_t q = f->constant_count; q < f->insn_count; q++) {
        vir::Insn &in = f->insns[q];

        if (in.op != vir::Op::Or ||
            (in.type != vir::Type::I32 && in.type != vir::Type::I64))
            continue;
        const Bytes bytes = order.find(q, DEPTH_MOST);
        const uint32_t size = vir::type_size(in.type);
        bool swapped = f->insns[bytes.source].type == in.type;

        for (uint32_t i = 0; i < size; i++)
            swapped =
                swapped && bytes.from[i] == static_cast<int8_t>(size - 1 - i);
        if (!swapped)
            continue;
        in =
            vir::Insn{.op = vir::Op::Bswap, .type = in.type, .a = bytes.source};
        made++;
    }
    if (!made)
        return false;
    ctx->changes += made;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
