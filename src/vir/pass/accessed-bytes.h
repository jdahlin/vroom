/* accessed-bytes.h: which bytes a load or a store touches, for the passes that move stores inside a
   block (pair-stores, merge-stores, wide-stores) */
#ifndef VIR_PASS_ACCESSED_BYTES_H
#define VIR_PASS_ACCESSED_BYTES_H
#include <algorithm>
#include <cstdint>

#include "../vir-internal.h"
#include "vir/alias.h"

namespace vir
{

/* the bytes of an access: a slot's when private, else from an address value */
struct Bytes {
    uint32_t root = 0;
    bool is_private = false;
    int64_t offset = 0;
    uint64_t size = 0;
};

inline Bytes accessed_bytes(const vir::Function *f, const vir::Insn &in,
                            const uint8_t *escaped)
{
    vir::alias::SlotRange range = {};
    Bytes bytes = {.root = in.a,
                   .is_private = false,
                   .offset = 0,
                   .size = vir::alias::access_bytes(f, &in)};

    if (vir::alias::slot_address(f, in.a, &range.slot, &range.offset)) {
        bytes.root = range.slot;
        bytes.offset = range.offset;
        bytes.is_private = !escaped[range.slot];
        /* (two addresses of an escaped slot are different constants: known by the slot) */
        if (!bytes.is_private)
            bytes.root += f->insn_count;
        return bytes;
    }
    uint64_t offset = 0;
    bytes.root = vir::alias::without_constants(f, in.a, &offset);
    bytes.offset = static_cast<int64_t>(offset);
    return bytes;
}

inline bool may_overlap(const Bytes &x, const Bytes &y)
{
    if (x.is_private != y.is_private)
        return false;
    if (x.root != y.root)
        return !x.is_private;
    const auto apart =
        static_cast<uint64_t>(y.offset) - static_cast<uint64_t>(x.offset);
    return apart < x.size || 0 - apart < y.size;
}

/* an address as base + index * scale + offset */
struct Address {
    uint32_t base = 0, index = 0, extension = 0;
    uint64_t scale = 0;
    uint64_t offset = 0;
};

inline bool address_integer(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn &in = f->insns[v];
    if (in.op != vir::Op::Iconst)
        return false;
    *k = in.b | static_cast<uint64_t>(in.c) << 32;
    if (in.type == vir::Type::I32)
        *k = static_cast<uint64_t>(int64_t{static_cast<int32_t>(in.b)});
    return true;
}

/* the constants of an address, those added to its index too: a[j] and a[j + 1] */
inline Address address_split(const vir::Function *f, uint32_t v)
{
    Address address;
    uint64_t k = 0;

    while (f->insns[v].op == vir::Op::Ptradd &&
           address_integer(f, f->insns[v].b, &k))
        address.offset += k, v = f->insns[v].a;
    address.base = v;
    if (f->insns[v].op != vir::Op::Ptradd)
        return address;
    uint32_t index = f->insns[v].b;
    uint32_t base = f->insns[v].a;
    while (f->insns[base].op == vir::Op::Ptradd &&
           address_integer(f, f->insns[base].b, &k))
        address.offset += k, base = f->insns[base].a;
    address.base = base;
    address.scale = 1;
    for (;;) {
        const vir::Insn &in = f->insns[index];
        const bool wraps =
            in.type == vir::Type::I32 && !(in.flags & vir::VirInsnFlagNsw);
        if (in.op == vir::Op::Add && !wraps && address_integer(f, in.b, &k)) {
            address.offset += k * address.scale;
        } else if (in.op == vir::Op::Sub && !wraps &&
                   address_integer(f, in.b, &k)) {
            address.offset -= k * address.scale;
        } else if (in.op == vir::Op::Mul && in.type == vir::Type::I64 &&
                   address_integer(f, in.b, &k)) {
            address.scale *= k;
        } else if (in.op == vir::Op::Shl && in.type == vir::Type::I64 &&
                   address_integer(f, in.b, &k) && k < 64) {
            address.scale <<= k;
        } else if (in.op == vir::Op::Ext && !address.extension &&
                   in.type == vir::Type::I64 &&
                   f->insns[in.a].type == vir::Type::I32 &&
                   (in.flags & vir::VirInsnFlagMs) &&
                   VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 2) {
            address.extension = 1;
        } else {
            break;
        }
        index = in.a;
    }
    address.index = index;
    return address;
}

/* per block the first value of its innermost loop (taken before any block is rebuilt) */
inline void loops_note(const vir::Function *f, uint32_t *loop_first)
{
    for (uint32_t b = 0; b < f->block_count; b++)
        loop_first[b] = 0;
    for (uint32_t h = 0; h < f->block_count; h++) {
        const vir::Block &k = f->blocks[h];
        uint32_t end = h;
        bool is_header = false;
        for (uint32_t j = 0; j < k.predecessor_count; j++) {
            const uint32_t from = f->extra[k.predecessor_first + j];
            is_header = is_header || from >= h;
            end = std::max(end, from);
        }
        for (uint32_t b = h; is_header && b <= end; b++)
            loop_first[b] = k.first;
    }
}

} // namespace vir

#endif
