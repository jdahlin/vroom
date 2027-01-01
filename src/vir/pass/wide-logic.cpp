/*
 * wide-logic: bytes side by side that are each the and, or or xor of two others side by side are done
 * 4, 8 or 16 at once.
 *
 *     v1:i32 = load.1u p                      v1:i64x2 = load p
 *     v2:i32 = load.1u q                      v2:i64x2 = load q
 *     v3:i32 = xor v1, v2              =>     v3:i64x2 = xor v1, v2
 *     store.1 p, v3                           store p, v3
 *     ... p + 1, q + 1 to p + 15, q + 15
 *
 * A block of a cipher and its key, which a loop of 16 rounds joins that `unroll` wrote out.  One byte a time
 * is not only 16 times the work: each `xor %cl, 48(%rsp)` reads what a function wrote by another address,
 * which the processor (Zen 5) guesses wrong by the name of the address, and starts again.
 *
 * Also of halves of 2 bytes, and with constants in place of one side, 8 bytes at most then.  Numbers of 4
 * and 8 bytes are slp's.
 *
 * All of it is done where the last of the stores was.  So what is between the first load and that may not
 * write what is loaded or touch what is stored, but for the stores themselves, each behind the loads of its
 * bytes.  Bytes that the block has just stored in smaller pieces are left: the processor cannot hand those
 * to one load.  Nor is anything done with a private slot, whose bytes may become values yet, or under
 * -mstrict-align where the alignment is not known.
 *
 * As GCC's store merging, which knows the same operations.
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
#include "accessed-bytes.h"

namespace vir
{

namespace
{

constexpr uint32_t STORES_MAX = 64, /* looked at together */
    PARTS_MAX = 16, WINDOW_MAX = 256,
                   BEFORE_MAX = 64; /* instructions looked at in front */

/* one side of an operation: a load, or a constant */
struct Side {
    uint32_t load = 0; /* 0: the constant */
    uint64_t number = 0;
    Bytes bytes;
};

struct LogicStore {
    uint32_t insn = 0;
    vir::Op op = vir::Op::Nop;
    Bytes bytes;
    std::array<Side, 2> side;
};

/* the stores of one wide operation, by address */
struct Group {
    std::array<LogicStore, PARTS_MAX> part;
    uint32_t count = 0, size = 0;
    uint32_t first = 0, last = 0; /* the first load, the last store */
};

struct WideLogic {
    const vir::Function *f = nullptr;
    const uint8_t *uses = nullptr;
    const uint8_t *escaped = nullptr;
    vir::alias::Pointers pointers;
    bool no_vectors = false;
    bool aligned_accesses = false;

    bool side_read(uint32_t v, uint64_t width, Side *side) const;
    bool store_read(uint32_t i, LogicStore *store) const;
    bool distinct(uint32_t lowest, uint64_t size, uint32_t other) const;
    bool is_aligned(uint32_t lowest, uint32_t size) const;
    bool may_be_moved(const Group &group) const;
    bool group_find(const LogicStore *run, uint32_t n, Group *group) const;
};

bool WideLogic::side_read(uint32_t v, uint64_t width, Side *side) const
{
    const vir::Insn &in = f->insns[v];

    if (in.op == vir::Op::Iconst) {
        side->number = in.b | static_cast<uint64_t>(in.c) << 32;
        return true;
    }
    if (in.op != vir::Op::Load || in.flags & vir::VirInsnFlagVol ||
        uses[v] != 1)
        return false;
    side->load = v;
    side->bytes = accessed_bytes(f, in, escaped);
    return side->bytes.size == width;
}

bool WideLogic::store_read(uint32_t i, LogicStore *store) const
{
    const vir::Insn &in = f->insns[i];

    if (in.op != vir::Op::Store || in.flags & vir::VirInsnFlagVol)
        return false;
    const vir::Insn &made = f->insns[in.b];
    *store = {.insn = i,
              .op = made.op,
              .bytes = accessed_bytes(f, in, escaped),
              .side = {}};
    if (store->bytes.size > 2 || store->bytes.is_private || uses[in.b] != 1 ||
        (made.op != vir::Op::And && made.op != vir::Op::Or &&
         made.op != vir::Op::Xor) ||
        (made.type != vir::Type::I32 && made.type != vir::Type::I64) ||
        !side_read(made.a, store->bytes.size, &store->side[0]) ||
        !side_read(made.b, store->bytes.size, &store->side[1]))
        return false;
    if (!store->side[0].load)
        std::swap(store->side[0], store->side[1]);
    return store->side[0].load != 0;
}

/* y is as far from x as `distance`, of the same kind */
bool is_next(const Side &x, const Side &y, int64_t distance)
{
    if (!x.load || !y.load)
        return !x.load && !y.load;
    return x.bytes.root == y.bytes.root &&
           x.bytes.is_private == y.bytes.is_private &&
           y.bytes.offset - x.bytes.offset == distance;
}

/* the `size` bytes from where access `lowest` begins are none of access `other`'s */
bool WideLogic::distinct(uint32_t lowest, uint64_t size, uint32_t other) const
{
    Bytes x = accessed_bytes(f, f->insns[lowest], escaped);
    const Bytes y = accessed_bytes(f, f->insns[other], escaped);

    x.size = size;
    if (!may_overlap(x, y))
        return true;
    return (x.root != y.root || x.is_private != y.is_private) &&
           vir::alias::accesses_distinct(
               pointers,
               {.address = f->insns[lowest].a,
                .bytes = static_cast<uint32_t>(size),
                .offset = 0},
               {.address = f->insns[other].a,
                .bytes = static_cast<uint32_t>(y.size),
                .offset = 0});
}

bool WideLogic::is_aligned(uint32_t lowest, uint32_t size) const
{
    return !aligned_accesses ||
           1u << vir::insn_align_log2(f->insns[lowest].flags) >= size;
}

bool WideLogic::may_be_moved(const Group &group) const
{
    const uint32_t size = group.size;
    const LogicStore &low = group.part[0];
    const uint32_t block_first =
        f->blocks[vir::block_holding(f, group.last)].first;

    if (group.first < block_first || group.last - group.first > WINDOW_MAX)
        return false;
    for (uint32_t i = group.first; i < group.last; i++) {
        const vir::Insn &in = f->insns[i];
        if (in.op != vir::Op::Load && in.op != vir::Op::Store) {
            const uint32_t effects = vir::opcode_info(in.op).effects &
                                     static_cast<uint32_t>(~vir::VirEffectUf);
            if (effects != vir::VirEffectP || in.op == vir::Op::X86)
                return false;
            continue;
        }
        if (in.flags & vir::VirInsnFlagVol)
            return false;
        uint32_t of_store = group.count, of_load = group.count;
        for (uint32_t k = 0; k < group.count; k++) {
            const LogicStore &part = group.part[k];
            if (part.insn == i)
                of_store = k;
            if (part.side[0].load == i || part.side[1].load == i)
                of_load = k;
        }
        if (of_load < group.count)
            continue; /* (the stores in front of it are asked below) */
        if (of_store == group.count) {
            if (!distinct(low.insn, size, i))
                return false;
            if (in.op == vir::Op::Load)
                continue;
            for (const Side &side : low.side)
                if (side.load && !distinct(side.load, size, i))
                    return false;
            continue;
        }
        for (uint32_t k = 0; k < group.count; k++)
            for (const Side &side : group.part[k].side)
                if (side.load > i && !distinct(side.load, side.bytes.size, i))
                    return false;
    }
    /* just stored in smaller pieces */
    for (uint32_t i = group.first;
         i-- > block_first && group.first - i <= BEFORE_MAX;) {
        const vir::Insn &in = f->insns[i];
        if (in.op != vir::Op::Store) {
            if (vir::alias::may_write(in.op))
                break;
            continue;
        }
        const Bytes stored = accessed_bytes(f, in, escaped);
        for (const Side &side : low.side) {
            Bytes read = side.bytes;
            read.size = size;
            if (side.load && stored.size < size && stored.root == read.root &&
                may_overlap(stored, read))
                return false;
        }
    }
    return true;
}

/* the widest operation that the first of the n stores, by address, begins */
bool WideLogic::group_find(const LogicStore *run, uint32_t n,
                           Group *group) const
{
    const auto width = static_cast<uint32_t>(run[0].bytes.size);
    uint32_t alike = 1;

    *group = {};
    group->part[0] = run[0];
    for (; alike < n && alike < PARTS_MAX; alike++) {
        LogicStore next = run[alike];
        const int64_t distance = int64_t{alike} * width;
        if (next.op != run[0].op || next.bytes.size != width ||
            next.bytes.root != run[0].bytes.root ||
            next.bytes.offset - run[0].bytes.offset != distance)
            break;
        if (!is_next(run[0].side[0], next.side[0], distance))
            std::swap(next.side[0], next.side[1]);
        if (!is_next(run[0].side[0], next.side[0], distance) ||
            !is_next(run[0].side[1], next.side[1], distance))
            break;
        group->part[alike] = next;
    }
    uint32_t most = 16;
    if (no_vectors || !run[0].side[1].load)
        most = 8;
    for (uint32_t size = most; size >= 4 * width; size /= 2) {
        if (size > alike * width || !is_aligned(run[0].insn, size) ||
            !is_aligned(run[0].side[0].load, size) ||
            (run[0].side[1].load && !is_aligned(run[0].side[1].load, size)))
            continue;
        group->count = size / width;
        group->size = size;
        group->first = UINT32_MAX;
        group->last = 0;
        for (uint32_t i = 0; i < group->count; i++) {
            const LogicStore &part = group->part[i];
            group->last = std::max(group->last, part.insn);
            for (const Side &side : part.side)
                if (side.load)
                    group->first = std::min(group->first, side.load);
        }
        if (may_be_moved(*group))
            return true;
    }
    return false;
}

/* one side of the group's operation, in front of instruction `at` */
uint32_t side_make(vir::Editor &ed, const Group &group, uint32_t k,
                   vir::Type type, uint32_t at)
{
    const Side &low = group.part[0].side[k];

    if (!low.load) {
        const uint32_t width = group.size / group.count;
        uint64_t number = 0;
        for (uint32_t i = 0; i < group.count; i++)
            number |= (group.part[i].side[k].number &
                       ((uint64_t{1} << width * 8) - 1))
                      << i * width * 8;
        return ed.insert({.op = vir::Op::Iconst,
                          .type = type,
                          .b = static_cast<uint32_t>(number),
                          .c = static_cast<uint32_t>(number >> 32)},
                         at);
    }
    const vir::Insn in = ed.f->insns[low.load];
    const uint32_t lane = std::min(group.size, 8u);
    return ed.insert({.op = vir::Op::Load,
                      .type = type,
                      .flags = static_cast<uint16_t>(
                          static_cast<uint32_t>(std::countr_zero(lane)) |
                          (in.flags & 15u << 4)),
                      .a = ed.resolve(in.a)},
                     at);
}

void group_make(vir::Editor &ed, const Group &group)
{
    const vir::Insn low = ed.f->insns[group.part[0].insn];
    const uint32_t at = group.last, lane = std::min(group.size, 8u);
    vir::Type type = vir::Type::I32;

    if (group.size == 16)
        type = vir::Type::I64x2;
    else if (group.size == 8)
        type = vir::Type::I64;
    const uint32_t x = side_make(ed, group, 0, type, at);
    const uint32_t y = side_make(ed, group, 1, type, at);
    const uint32_t v =
        ed.insert({.op = group.part[0].op, .type = type, .a = x, .b = y}, at);
    ed.insert({.op = vir::Op::Store,
               .type = vir::Type::Void,
               .flags = static_cast<uint16_t>(
                   static_cast<uint32_t>(std::countr_zero(lane)) |
                   (low.flags & 15u << 4)),
               .a = ed.resolve(low.a),
               .b = v},
              at);
}

/* enough stores of bytes or halves for one operation: most functions have none */
bool has_narrow_stores(const vir::Function *f)
{
    uint32_t count = 0;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        count += f->insns[i].op == vir::Op::Store &&
                 vir::insn_width_log2(f->insns[i].flags) < 2;
    return count >= 4;
}

bool is_before(const LogicStore &x, const LogicStore &y)
{
    if (x.bytes.root != y.bytes.root)
        return x.bytes.root < y.bytes.root;
    if (x.bytes.offset != y.bytes.offset)
        return x.bytes.offset < y.bytes.offset;
    return x.insn < y.insn;
}

} // namespace

bool wide_logic_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!has_narrow_stores(f))
        return false;
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    constexpr uint32_t GONE = UINT32_MAX;
    uint32_t *mark =
        f->scratch; /* GONE, or by a last store 1 + its group's number */
    common::Owned<common::vector<Group>> groups;

    if (!uses || !vir::cfg_build(f))
        return false;
    vir::uses_count(f, uses.get());
    const WideLogic finder = {.f = f,
                              .uses = uses.get(),
                              .escaped = vir::alias::slots_escaping(f),
                              .pointers = vir::alias::pointers_describe(f, ctx),
                              .no_vectors = ctx->no_vectors,
                              .aligned_accesses = ctx->aligned_accesses};
    for (uint32_t i = 0; i < f->insn_count; i++)
        mark[i] = 0;
    const uint32_t block_count = f->block_count;
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block &k = f->blocks[b];
        const uint32_t end = k.first + k.insn_count;

        for (uint32_t i = k.first; i < end;) {
            std::array<LogicStore, STORES_MAX> stores;
            uint32_t count = 0;

            for (; i < end && count < STORES_MAX; i++)
                if (finder.store_read(i, &stores[count]))
                    count++;
            if (count < 4)
                continue;
            std::sort(stores.begin(), stores.begin() + count, is_before);
            for (uint32_t at = 0; at < count;) {
                Group group;
                if (!finder.group_find(&stores[at], count - at, &group)) {
                    at++;
                    continue;
                }
                for (uint32_t j = 0; j < group.count; j++)
                    mark[group.part[j].insn] = GONE;
                groups.push_back(group);
                mark[group.last] = groups.size();
                at += group.count;
            }
        }
    }
    if (groups.empty())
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
            if (!mark[i])
                ed.copy(i);
            else if (mark[i] != GONE)
                group_make(ed, groups[mark[i] - 1]);
        }
    }
    ctx->changes += groups.size();
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
