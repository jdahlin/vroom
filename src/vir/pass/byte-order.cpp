/*
 * byte-order: shifts, masks and ors that put a number together from bytes of another are that
 * number, its bswap, or a byte repeated by a product.
 *
 *     (x >> 24) | (x >> 8 & 0xff00) | (x << 8 & 0xff0000) | (x << 24)    =>    bswap x
 *     (x & 0xffff) | (x >> 16 & 0xffff) << 16                            =>    x
 *     b | b << 8 | b << 16 | b << 24                                     =>    b * 0x01010101
 *
 * C has no other way to write the first; the others are what promotion makes of a struct whose
 * small members are written one by one and read as one number.
 *
 * For each `or`, which byte of which value each of its bytes is (byte-order.h).  Two numbers of
 * four equal bytes in one of eight are two products.  The instructions left unread go.
 */
#include <array>

#include "common/scoped-cleanup.h"

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "byte-order.h"

namespace vir
{

namespace
{

enum class Shape : uint8_t { None, Same, Swapped, Repeated };

struct Number {
    Shape shape = Shape::None;
    ByteSources bytes;
    uint32_t unit = 0;   /* bytes that repeat */
    uint32_t length = 0; /* of the number, or its halves, made by one product */
};

/* bytes [first, first + length) are the lowest `unit` bytes of one value, over and over */
bool is_repeated(const ByteSources &bytes, uint32_t first, uint32_t length,
                 uint32_t unit)
{
    for (uint32_t i = 0; i < length; i++)
        if (bytes.source[first + i] != bytes.source[first] ||
            bytes.from[first + i] != static_cast<int8_t>(i % unit))
            return false;
    return true;
}

bool is_zero(const ByteSources &bytes, uint32_t first, uint32_t length)
{
    for (uint32_t i = 0; i < length; i++)
        if (bytes.from[first + i] != ZERO)
            return false;
    return true;
}

Number number_of(const vir::Function *f, const ByteOrder &order, uint32_t q)
{
    const uint32_t size = vir::type_size(f->insns[q].type);
    Number n = {.bytes = order.find(q, DEPTH_MOST)};
    const uint32_t source = n.bytes.source[0];
    bool same = source != q, swapped = same;

    for (uint32_t i = 0; i < size; i++) {
        if (n.bytes.from[i] != ZERO) {
            const vir::Type type = f->insns[n.bytes.source[i]].type;
            if (type != vir::Type::I32 && type != vir::Type::I64)
                return n;
        }
        same = same && n.bytes.source[i] == source &&
               n.bytes.from[i] == static_cast<int8_t>(i);
        swapped = swapped && n.bytes.source[i] == source &&
                  n.bytes.from[i] == static_cast<int8_t>(size - 1 - i);
    }
    if (same)
        n.shape = Shape::Same;
    else if (swapped)
        n.shape = Shape::Swapped;
    if (n.shape != Shape::None)
        return n;
    /* (four at least: two are a shift and an or) */
    n.unit = 1;
    n.length = size;
    if (size == 8 && is_repeated(n.bytes, 0, 8, 2))
        n.unit = 2;
    else if (size == 8 && !is_repeated(n.bytes, 0, 8, 1))
        n.length = 4;
    bool product = false;
    for (uint32_t at = 0; at < size; at += n.length) {
        if (is_zero(n.bytes, at, n.length))
            continue;
        if (!is_repeated(n.bytes, at, n.length, n.unit))
            return n;
        product = true;
    }
    if (product)
        n.shape = Shape::Repeated;
    return n;
}

uint32_t constant(vir::Editor &ed, vir::Type type, uint64_t k, uint32_t at)
{
    uint32_t high = 0;
    if (type == vir::Type::I64)
        high = static_cast<uint32_t>(k >> 32);
    return ed.insert({.op = vir::Op::Iconst,
                      .type = type,
                      .b = static_cast<uint32_t>(k),
                      .c = high},
                     at);
}

/* old value v as a number of `type` */
uint32_t source_make(vir::Editor &ed, uint32_t v, vir::Type type, uint32_t at)
{
    const vir::Type have = ed.f->insns[v].type;

    v = ed.resolve(v);
    if (have == type)
        return v;
    if (type == vir::Type::I32)
        return ed.insert({.op = vir::Op::Trunc, .type = type, .a = v}, at);
    return ed.insert({.op = vir::Op::Ext, .type = type, .flags = 2, .a = v},
                     at);
}

uint32_t product_make(vir::Editor &ed, const ByteOrder &order, const Number &n,
                      uint32_t first, vir::Type type, uint32_t at)
{
    const uint32_t source = n.bytes.source[first];
    uint64_t factor = 0;

    for (uint32_t i = 0; i < n.length; i += n.unit)
        factor |= uint64_t{1} << 8 * i;
    uint32_t v = source_make(ed, source, type, at);
    if (!is_zero(order.itself(source), n.unit, 8 - n.unit))
        v = ed.insert(
            {.op = vir::Op::And,
             .type = type,
             .a = v,
             .b = constant(ed, type, (uint64_t{1} << 8 * n.unit) - 1, at)},
            at);
    return ed.insert({.op = vir::Op::Mul,
                      .type = type,
                      .a = v,
                      .b = constant(ed, type, factor, at)},
                     at);
}

uint32_t number_make(vir::Editor &ed, const ByteOrder &order, const Number &n,
                     vir::Type type, uint32_t at)
{
    if (n.shape != Shape::Repeated) {
        const uint32_t v = source_make(ed, n.bytes.source[0], type, at);
        if (n.shape == Shape::Same)
            return v;
        return ed.insert({.op = vir::Op::Bswap, .type = type, .a = v}, at);
    }
    uint32_t number = 0;
    for (uint32_t first = 0; first < vir::type_size(type); first += n.length) {
        if (is_zero(n.bytes, first, n.length))
            continue;
        uint32_t v = product_make(ed, order, n, first, type, at);
        if (first)
            v = ed.insert({.op = vir::Op::Shl,
                           .type = type,
                           .a = v,
                           .b = constant(ed, type, uint64_t{8} * first, at)},
                          at);
        if (number)
            v = ed.insert(
                {.op = vir::Op::Or, .type = type, .a = number, .b = v}, at);
        number = v;
    }
    return number;
}

} // namespace

bool byte_order_run(vir::Function *f, vir::PassContext *ctx)
{
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));

    if (!uses)
        return false;
    vir::uses_count(f, uses.get());
    const ByteOrder order = {.f = f, .uses = uses.get()};
    const uint32_t block_count = f->block_count;
    bool changed = false;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        bool restarted = false;

        for (uint32_t q = old.first; q < end; q++) {
            const vir::Insn in = f->insns[q];
            Number n;

            if ((in.op == vir::Op::Or || in.op == vir::Op::Add) &&
                (in.type == vir::Type::I32 || in.type == vir::Type::I64))
                n = number_of(f, order, q);
            if (n.shape == Shape::None) {
                if (restarted)
                    ed.copy(q);
                continue;
            }
            if (!restarted) {
                ed.block_restart(b);
                for (uint32_t i = old.first; i < q; i++)
                    ed.copy(i);
                restarted = changed = true;
            }
            ed.replace(q, number_make(ed, order, n, in.type, q));
            ctx->changes++;
        }
    }
    if (!changed || !ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
