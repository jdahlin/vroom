/*
 * unread-stores (from -O1): a store to a frame slot whose bytes no path from it reads before they
 * are written again, or the function ends, goes.
 *
 *     store.4 $s, v1                    store.4 $s, v1
 *     br b3                             br b3
 *   b2:                               b2:
 *     store.1 $s, 0            =>       br b4
 *     br b4                           b3:
 *   b3:                                 v2 = load.4 $s
 *     v2 = load.4 $s                    ...
 *
 * An empty std::optional sets a byte of the place its value would have; the one that asks for the
 * value has seen that there is none.  The byte's width kept the slot from being promoted.
 *
 * dead-stores asks whether anything in the function reads the bytes, overwritten-stores looks
 * inside a block.  Here the bytes that are read later are followed backwards through the blocks, a
 * slot at a time, for slots of at most 64 bytes whose address goes nowhere (vir/alias.h); a copy or
 * a zero fill of a constant length reads or writes its bytes.  Only the blocks between a read and
 * its stores are visited.
 */
#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

constexpr uint32_t SLOT_BYTES_MAX = 64, VISITS_PER_BLOCK = 16;

struct Access {
    uint64_t bytes = 0; /* bit i: byte i of the slot */
    uint32_t insn = 0, block = 0;
    uint32_t next =
        0; /* the slot's access before this one, by place + 1; 0: none */
    bool reads = false, removable = false;
};

/* a block, while one slot is looked at */
struct Bytes {
    uint64_t in = 0, out = 0;       /* read behind its start, behind its end */
    uint64_t read = 0, written = 0; /* before it writes them; at all */
};

struct UnreadStores {
    vir::Function *f = nullptr;
    const uint8_t *escaped = nullptr;
    Access *access = nullptr;
    uint32_t access_count = 0;
    uint32_t *last = nullptr; /* per slot: its last access, by place + 1 */
    Bytes *bytes = nullptr;   /* per block, 0 between two slots */
    uint32_t *work = nullptr, *seen = nullptr;
    uint8_t *waits = nullptr; /* per block: in work */
    uint32_t work_count = 0, seen_count = 0;
    uint32_t visits = 0;

    bool is_followed(uint32_t slot) const
    {
        return slot < f->slot_count && !escaped[slot] &&
               f->slot[slot].size <= SLOT_BYTES_MAX &&
               !(f->slot[slot].flags & vir::VirSlotFlagPinned);
    }
    void access_add(uint32_t block, uint32_t insn,
                    const vir::alias::SlotRange &range, bool reads,
                    bool removable)
    {
        if (!is_followed(range.slot) || !range.size)
            return;
        Access a = {.bytes = ~uint64_t{0},
                    .insn = insn,
                    .block = block,
                    .next = last[range.slot],
                    .reads = reads,
                    .removable = removable};
        const bool inside =
            range.offset >= 0 && range.offset < SLOT_BYTES_MAX &&
            range.size <= SLOT_BYTES_MAX - static_cast<uint64_t>(range.offset);
        if (inside)
            a.bytes = ~uint64_t{0} >> (SLOT_BYTES_MAX - range.size)
                                          << range.offset;
        else if (!reads)
            return; /* (past the slot: it writes none of the bytes for sure) */
        access[access_count++] = a;
        last[range.slot] = access_count;
    }
    /* at most two for each instruction */
    void accesses_find();
    void see(uint32_t b)
    {
        if (!bytes[b].in && !bytes[b].out && !bytes[b].read &&
            !bytes[b].written)
            seen[seen_count++] = b;
    }
    void wait(uint32_t b)
    {
        if (waits[b])
            return;
        waits[b] = 1;
        work[work_count++] = b;
    }
    bool followed(uint32_t slot);
    uint32_t slot_run(uint32_t slot);
};

void UnreadStores::accesses_find()
{
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];

        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            const vir::Insn &in = f->insns[i];
            vir::alias::SlotRange range = {};
            int64_t length = 0;

            if (vir::alias::memcpy_length(f, &in, &length)) {
                range.size = static_cast<uint64_t>(length);
                if (vir::alias::slot_address(f, in.b, &range.slot,
                                             &range.offset))
                    access_add(b, i, range, true, false);
                if (vir::alias::slot_address(f, in.a, &range.slot,
                                             &range.offset))
                    access_add(b, i, range, false, true);
                continue;
            }
            if (!vir::alias::slot_access(f, &in, &range))
                continue;
            /* (a stored pointer may be its slot's only exposure, which the function's flags
               (SPEC 6.4, M1) still claim) */
            const bool stays = (in.flags & vir::VirInsnFlagVol) ||
                               ((f->flags & vir::VirFunctionFlagExposure) &&
                                in.op == vir::Op::Store &&
                                f->insns[in.b].type == vir::Type::Ptr);
            access_add(b, i, range, in.op == vir::Op::Load, !stays);
        }
    }
}

/* fills in `bytes` for the slot; false: too many blocks to go through */
bool UnreadStores::followed(uint32_t slot)
{
    for (uint32_t a = last[slot]; a; a = access[a - 1].next) {
        const Access &at = access[a - 1];
        Bytes &block = bytes[at.block];

        /* (from the last access to the first) */
        see(at.block);
        if (at.reads) {
            block.read |= at.bytes;
        } else {
            block.read &= ~at.bytes;
            block.written |= at.bytes;
        }
    }
    const uint32_t touched = seen_count;
    for (uint32_t i = 0; i < touched; i++) {
        bytes[seen[i]].in = bytes[seen[i]].read;
        if (bytes[seen[i]].in)
            wait(seen[i]);
    }
    while (work_count) {
        const uint32_t b = work[--work_count];
        const vir::Block &k = f->blocks[b];

        waits[b] = 0;
        if (!visits)
            return false;
        visits--;
        for (uint32_t i = 0; i < k.predecessor_count; i++) {
            const uint32_t p = f->extra[k.predecessor_first + i];
            Bytes &before = bytes[p];

            if (!(bytes[b].in & ~before.out))
                continue;
            see(p);
            before.out |= bytes[b].in;
            const uint64_t in = before.read | (before.out & ~before.written);
            if (in == before.in)
                continue;
            before.in = in;
            wait(p);
        }
    }
    return true;
}

/* the slot's stores that nothing reads go: how many */
uint32_t UnreadStores::slot_run(uint32_t slot)
{
    uint32_t removed = 0;

    if (followed(slot)) {
        uint32_t block = vir::BLOCK_NONE;
        uint64_t read = 0;

        for (uint32_t a = last[slot]; a; a = access[a - 1].next) {
            const Access &at = access[a - 1];

            if (at.block != block) {
                block = at.block;
                read = bytes[block].out;
            }
            if (at.reads) {
                read |= at.bytes;
            } else if (at.bytes & read) {
                read &= ~at.bytes;
            } else if (at.removable) {
                f->insns[at.insn] =
                    vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                removed++;
            }
        }
    }
    while (work_count)
        waits[work[--work_count]] = 0;
    while (seen_count)
        bytes[seen[--seen_count]] = Bytes{};
    return removed;
}

} // namespace

bool unread_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!f->slot_count || !vir::cfg_build(f))
        return false;
    common::AutoFree escaped = static_cast<uint8_t *>(malloc(f->slot_count));
    if (!escaped)
        return false;
    vir::alias::slots_escaping(f, escaped, true);
    UnreadStores pass = {.f = f, .escaped = escaped};
    uint32_t accesses = 0;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Op op = f->insns[i].op;
        if (op == vir::Op::Load || op == vir::Op::Store ||
            op == vir::Op::Memset || op == vir::Op::Memcpy)
            accesses++;
    }
    const size_t blocks = f->block_count;
    common::AutoFree access = static_cast<Access *>(
        malloc((size_t{2} * accesses + 1) * sizeof(Access)));
    common::AutoFree last =
        static_cast<uint32_t *>(calloc(f->slot_count, sizeof(uint32_t)));
    common::AutoFree bytes =
        static_cast<Bytes *>(calloc(blocks, sizeof(Bytes)));
    common::AutoFree lists =
        static_cast<uint32_t *>(malloc(2 * blocks * sizeof(uint32_t)));
    common::AutoFree waits = static_cast<uint8_t *>(calloc(blocks, 1));
    if (!access || !last || !bytes || !lists || !waits)
        return false;
    pass.access = access;
    pass.last = last;
    pass.bytes = bytes;
    pass.work = lists;
    pass.seen = pass.work + blocks;
    pass.waits = waits;
    pass.visits = f->block_count * VISITS_PER_BLOCK;
    pass.accesses_find();
    uint32_t removed = 0;
    for (uint32_t s = 0; s < f->slot_count; s++)
        removed += pass.slot_run(s);
    if (!removed)
        return false;
    ctx->changes += removed;
    vir::function_compact(f);
    return true;
}

} // namespace vir
