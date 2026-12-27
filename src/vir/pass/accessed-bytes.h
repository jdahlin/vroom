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
