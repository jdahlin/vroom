/*
 * byte-swap: shifts, masks and ors that put the bytes of a value in the opposite order are one
 * bswap, as clang finds them (C has no other way to write it).
 *
 *     (x >> 24) | (x >> 8 & 0xff00) | (x << 8 & 0xff0000) | (x << 24)    =>    bswap x
 *
 * For each `or`, which byte of which value each of its bytes is (byte-order.h).  The instructions
 * left unread go.
 */
#include <array>

#include "common/scoped-cleanup.h"

#include "../vir-internal.h"
#include "vir/pass.h"
#include "byte-order.h"

namespace vir
{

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
        const ByteSources bytes = order.find(q, DEPTH_MOST);
        const uint32_t size = vir::type_size(in.type);
        const uint32_t source = bytes.source[0];
        bool swapped = f->insns[source].type == in.type;

        for (uint32_t i = 0; i < size; i++)
            swapped = swapped && bytes.source[i] == source &&
                      bytes.from[i] == static_cast<int8_t>(size - 1 - i);
        if (!swapped)
            continue;
        in = vir::Insn{.op = vir::Op::Bswap, .type = in.type, .a = source};
        made++;
    }
    if (!made)
        return false;
    ctx->changes += made;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
