/*
 * byte-loads: a number put together from bytes loaded side by side is one load, and a bswap when
 * they are in the opposite order, as clang makes of them.
 *
 *     v1:i32 = load.1u p                      v1:i32 = load.4u p
 *     v2:i32 = load.1u p + 1
 *     v3:i32 = shl v2, 8              =>
 *     v4:i32 = or v1, v3
 *     ... p + 2, p + 3
 *
 * How C reads a number of a file or a message whose byte order it knows (MiBench's md5, all of
 * whose rounds had such a load of 11 instructions in front).  Also of halves loaded two or four
 * bytes at a time, and of the low bytes of a wider number.
 *
 * The loads are read by nothing else and in one block; the one load stands where the last of them
 * was, so nothing between the first and that may write what it reads.  Not where an access has to
 * be aligned (-mstrict-align) and is not known to be.
 */
#include <stdlib.h>

#include <algorithm>
#include <array>
#include <bit>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "byte-order.h"

namespace vir
{

namespace
{

/* a number of `bytes` bytes at the address of load `lowest` */
struct JoinedLoad {
    uint32_t root = 0; /* the or that is the number */
    uint32_t lowest = 0, first = 0, last = 0;
    uint32_t bytes = 0;
    bool swapped = false;
};

struct ByteLoads {
    const vir::Function *f = nullptr;
    const uint8_t *uses = nullptr;
    vir::alias::Pointers pointers;
    bool aligned = false; /* an access has to be */

    bool address_of(const ByteSources &bytes, uint32_t i, uint32_t *root,
                    uint64_t *offset) const;
    bool find(uint32_t q, uint32_t block_first, JoinedLoad *out) const;
    bool written_between(const JoinedLoad &load) const;
};

/* where byte i was loaded from; false: it was not, or its load has another reader */
bool ByteLoads::address_of(const ByteSources &bytes, uint32_t i, uint32_t *root,
                           uint64_t *offset) const
{
    const uint32_t v = bytes.source[i];
    const vir::Insn &in = f->insns[v];

    if (bytes.from[i] == ZERO || v < f->constant_count ||
        in.op != vir::Op::Load || in.flags & vir::VirInsnFlagVol ||
        uses[v] != 1 ||
        static_cast<uint32_t>(bytes.from[i]) >=
            vir::alias::access_bytes(f, &in))
        return false;
    *offset = 0;
    *root = vir::alias::without_constants(f, in.a, offset);
    *offset += static_cast<uint64_t>(bytes.from[i]);
    return true;
}

bool ByteLoads::written_between(const JoinedLoad &load) const
{
    const vir::alias::Access read = {
        .address = f->insns[load.lowest].a, .bytes = load.bytes, .offset = 0};

    for (uint32_t i = load.first + 1; i < load.last; i++) {
        const vir::Insn &in = f->insns[i];

        if (!vir::alias::may_write(in.op))
            continue;
        if (in.op != vir::Op::Store ||
            !vir::alias::accesses_distinct(
                pointers, read,
                {.address = in.a,
                 .bytes = vir::alias::access_bytes(f, &in),
                 .offset = 0}))
            return true;
    }
    return false;
}

bool ByteLoads::find(uint32_t q, uint32_t block_first, JoinedLoad *out) const
{
    const ByteOrder order = {.f = f, .uses = uses};
    const ByteSources bytes = order.find(q, DEPTH_MOST);
    const uint32_t size = vir::type_size(f->insns[q].type);
    uint32_t count = 0, root = 0, root_next = 0;
    uint64_t offset = 0, offset_next = 0;

    while (count < size && bytes.from[count] != ZERO)
        count++;
    for (uint32_t i = count; i < size; i++)
        if (bytes.from[i] != ZERO)
            return false;
    if (count < 2 || !std::has_single_bit(count) ||
        !address_of(bytes, 0, &root, &offset) ||
        !address_of(bytes, 1, &root_next, &offset_next))
        return false;
    const uint64_t step = offset_next - offset;
    if (step != 1 && step != ~uint64_t{0})
        return false;
    *out = {.root = q,
            .lowest = bytes.source[0],
            .first = bytes.source[0],
            .last = bytes.source[0],
            .bytes = count,
            .swapped = step != 1};
    for (uint32_t i = 1; i < count; i++) {
        if (!address_of(bytes, i, &root_next, &offset_next) ||
            root_next != root || offset_next != offset + i * step)
            return false;
        out->first = std::min(out->first, bytes.source[i]);
        out->last = std::max(out->last, bytes.source[i]);
    }
    uint32_t low = 0;
    if (out->swapped)
        low = count - 1;
    out->lowest = bytes.source[low];
    return out->first != out->last && out->first >= block_first &&
           bytes.from[low] == 0 &&
           (!aligned ||
            1u << VIR_INSN_FLAG_ALIGN_LOG2(f->insns[out->lowest].flags) >=
                count) &&
           !written_between(*out);
}

/* the number, from its load v; one with its bytes the other way round is swapped in 32 bits when
   it has no more */
uint32_t number_make(vir::Editor *ed, const JoinedLoad &load, vir::Type type,
                     uint32_t v, uint32_t at)
{
    if (!load.swapped)
        return v;
    const vir::Type loaded = ed->f->insns[v].type;
    uint32_t number =
        ed->insert({.op = vir::Op::Bswap, .type = loaded, .a = v}, at);
    if (load.bytes == 2) {
        const uint32_t count =
            ed->insert({.op = vir::Op::Iconst, .type = loaded, .b = 16}, at);
        number = ed->insert(
            {.op = vir::Op::Lshr, .type = loaded, .a = number, .b = count}, at);
    }
    if (loaded == type)
        return number;
    return ed->insert(
        {.op = vir::Op::Ext, .type = type, .flags = 2, .a = number}, at);
}

} // namespace

bool byte_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    uint32_t *mark = f->scratch; /* by a last load or a root: 1 + its number */
    common::Owned<common::vector<JoinedLoad>> loads;

    if (!uses)
        return false;
    vir::uses_count(f, uses.get());
    const ByteLoads finder = {.f = f,
                              .uses = uses.get(),
                              .pointers = vir::alias::pointers_describe(f, ctx),
                              .aligned = ctx->aligned_accesses};
    for (uint32_t i = 0; i < f->insn_count; i++)
        mark[i] = 0;
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block &k = f->blocks[b];

        /* from the end: the widest number first, whose parts then are no numbers of their own */
        for (uint32_t q = k.first + k.insn_count; q-- > k.first;) {
            const vir::Insn &in = f->insns[q];
            JoinedLoad load;

            if ((in.op != vir::Op::Or && in.op != vir::Op::Add) ||
                (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
                !finder.find(q, k.first, &load) || mark[load.last])
                continue;
            loads.push_back(load);
            mark[load.last] = mark[q] = loads.size();
        }
    }
    if (loads.empty())
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool has = false;

        for (uint32_t i = old.first; i < old.first + old.insn_count; i++)
            has = has || mark[i];
        if (!has)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (!mark[i]) {
                ed.copy(i);
                continue;
            }
            const JoinedLoad &load = loads[mark[i] - 1];
            const vir::Type type = f->insns[load.root].type;
            if (i == load.root) {
                ed.replace(i, ed.resolve(load.last));
                continue;
            }
            const vir::Insn low = f->insns[load.lowest];
            vir::Type loaded = type;
            if (load.swapped && load.bytes <= 4)
                loaded = vir::Type::I32;
            const uint32_t v = ed.insert(
                {.op = vir::Op::Load,
                 .type = loaded,
                 .flags = static_cast<uint16_t>(
                     static_cast<uint32_t>(std::countr_zero(load.bytes)) |
                     (low.flags & 15u << 4)),
                 .a = ed.resolve(low.a)},
                i);
            ed.replace(i, number_make(&ed, load, type, v, i));
        }
    }
    ctx->changes += loads.size();
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
