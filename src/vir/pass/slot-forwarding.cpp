/*
 * slot-forwarding (doc/PLAN-vir-passes.md P5): a load of a frame slot's bytes that the last store
 * to them wrote is that store's value.  On vir/alias.cpp's rules, at every level: it replaces the
 * builder's store table, which answered such loads while the walker emitted them.
 *
 * One forward sweep over the blocks in canon's order with a table of the stores still known:
 * (slot range, value).  A block with a single predecessor that comes before it starts with that
 * predecessor's table at its end; any other block starts empty.  In a block:
 *
 *   - a store to a slot range (not volatile, slot not pinned) is entered; the entries it
 *     overlaps go;
 *   - any other access of a slot range that may write it (a volatile store, a memset) removes
 *     the entries it overlaps;
 *   - anything else that may write memory (a call, a store through a pointer, an atomic, asm,
 *     a barrier) removes the entries of slots whose address escapes: what it writes there is
 *     not known.  A slot that does not escape is written only by its own accesses;
 *   - a load (not volatile) of exactly an entry's bytes becomes the entry's value: in place, as
 *     itself when the types agree, as a trunc or ext when the load narrows or extends it, a
 *     bitcast between an integer and a float of its size, a p2i of a stored pointer (the pointer
 *     itself when the load is only a call's argument word, as a call takes either).
 *
 * A p2i whose value is only call arguments is its pointer too: the walker's call words are i64,
 * and promotion reads a stored pointer back as one.
 *
 * The loads that became values are renamed in every operand, then vir::function_compact.
 */
#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::slot_forwarding
{

namespace
{

struct Entry {
    vir::alias::SlotRange range;
    uint32_t value;
};

constexpr uint32_t ENTRIES_MAX = 64; /* per table: the oldest goes beyond it */
constexpr uint64_t POOL_BYTES = 1ull << 32;

struct State {
    uint8_t *escaped; /* per slot */
    Entry *pool; /* the tables at the end of each block, one after another */
    uint32_t *table_at; /* per block: its table's first entry in pool */
    uint32_t
        *table_size; /* per block: its entries; VIR_BLOCK_NONE not swept yet */
    uint32_t *rep;   /* per value: the value that replaces it */
    uint8_t *call_args_only; /* per value: used only as a call's argument */
};

thread_local State S;

template <typename T> T *reserve(uint64_t bytes)
{
    return static_cast<T *>(
        port::vreserve(bytes, MAP_NORESERVE, "vir: slot-forwarding"));
}

void state_reserve()
{
    if (S.escaped)
        return;
    S.escaped = reserve<uint8_t>(VIR_MAX_SLOT);
    S.pool = reserve<Entry>(POOL_BYTES);
    S.table_at = reserve<uint32_t>(sizeof(uint32_t) * VIR_MAX_BLK);
    S.table_size = reserve<uint32_t>(sizeof(uint32_t) * VIR_MAX_BLK);
    S.rep = reserve<uint32_t>(sizeof(uint32_t) * VIR_MAX_INS);
    S.call_args_only = reserve<uint8_t>(VIR_MAX_INS);
}

bool may_write(vir::Op op)
{
    return (vir::opcode_info(op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) ||
           op == vir::Op::Barrier || op == vir::Op::VaArg ||
           op == vir::Op::VaStart;
}

uint32_t resolve(uint32_t v)
{
    while (S.rep[v] != v)
        v = S.rep[v];
    return v;
}

/* x of type from is read back as to: a bitcast (SPEC-vir.md 7: i32 with f32, i64 with f64) */
bool bitcast_pair(vir::Type from, vir::Type to)
{
    return (from == vir::Type::F32 && to == vir::Type::I32) ||
           (from == vir::Type::I32 && to == vir::Type::F32) ||
           (from == vir::Type::F64 && to == vir::Type::I64) ||
           (from == vir::Type::I64 && to == vir::Type::F64);
}

/* the instruction load becomes, given the value x stored to its bytes: x itself (returns true
   with *same), a conversion of it written over the load, or false (left as a load) */
bool load_rewrite(vir::Function *f, uint32_t load, uint32_t x, bool *same)
{
    vir::Insn *in = &f->insns[load];
    vir::Type ty = in->type, xt = f->insns[x].type;
    uint32_t width = in->flags & 3;
    bool sign = in->flags & vir::VirInsnFlagMs;
    auto rewrite = [&](vir::Op op, uint16_t flags) {
        *in = vir::Insn{.op = op, .type = ty, .flags = flags, .a = x};
        return true;
    };

    *same = false;
    if (ty != vir::Type::I32 &&
        ty != vir::Type::I64) { /* float, pointer, vector */
        if (xt == ty) {
            *same = true;
            return true;
        }
        if (bitcast_pair(xt, ty))
            return rewrite(vir::Op::Bitcast, 0);
        /* a stored pointer read as a double: p2i, then the bits as one; the bitcast of a
           pointer marks it until pointer_bitcasts_split inserts the p2i */
        if (xt == vir::Type::Ptr && ty == vir::Type::F64)
            return rewrite(vir::Op::Bitcast, 0);
        return false;
    }
    if (xt != vir::Type::I32 && xt != vir::Type::I64) {
        bool whole = (ty == vir::Type::I32 && width == 2) ||
                     (ty == vir::Type::I64 && width == 3);

        if (whole && bitcast_pair(xt, ty))
            return rewrite(vir::Op::Bitcast, 0);
        if (xt == vir::Type::Ptr && ty == vir::Type::I64 && width == 3) {
            /* a call takes the pointer as its argument word as it is */
            if (S.call_args_only[load]) {
                *same = true;
                return true;
            }
            return rewrite(vir::Op::P2i, 0);
        }
        return false;
    }
    if (width == 3) {
        *same = xt == vir::Type::I64;
        return *same;
    }
    if (width == 2 && ty == vir::Type::I32 && !sign) {
        if (xt == vir::Type::I32) {
            *same = true;
            return true;
        }
        return rewrite(vir::Op::Trunc, 0);
    }
    return rewrite(vir::Op::Ext, static_cast<uint16_t>(
                                     width | (in->flags & vir::VirInsnFlagMs)));
}

/* each bitcast of a pointer (load_rewrite's mark) becomes p2i and a bitcast of that */
void pointer_bitcasts_split(vir::Function *f, vir::PassContext *ctx)
{
    auto marked = [&](uint32_t i) {
        return f->insns[i].op == vir::Op::Bitcast &&
               f->insns[f->insns[i].a].type == vir::Type::Ptr;
    };
    bool any = false;

    for (uint32_t i = f->constant_count; i < f->insn_count && !any; i++)
        any = marked(i);
    if (!any)
        return;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t first = f->blocks[b].first, n = f->blocks[b].insn_count;
        bool marks = false;

        for (uint32_t i = first; i < first + n && !marks; i++)
            marks = marked(i);
        if (!marks)
            continue;
        ed.block_restart(b);
        for (uint32_t i = first; i < first + n; i++) {
            if (!marked(i)) {
                ed.copy(i);
                continue;
            }
            vir::Insn mark = f->insns[i];
            uint32_t word = ed.insert(vir::Insn{.op = vir::Op::P2i,
                                                .type = vir::Type::I64,
                                                .a = mark.a},
                                      i);

            ed.replace(i, ed.insert(vir::Insn{.op = vir::Op::Bitcast,
                                              .type = mark.type,
                                              .a = word},
                                    i));
        }
    }
    ctx->changes += ed.changes;
    ed.finish();
}

class Table
{
  public:
    Entry *entries;
    uint32_t size = 0;

    void remove_overlapping(const vir::alias::SlotRange &r)
    {
        for (uint32_t i = 0; i < size;)
            if (vir::alias::overlap(entries[i].range, r))
                entries[i] = entries[--size];
            else
                i++;
    }
    void remove_escaped()
    {
        for (uint32_t i = 0; i < size;)
            if (S.escaped[entries[i].range.slot])
                entries[i] = entries[--size];
            else
                i++;
    }
    void add(const vir::alias::SlotRange &r, uint32_t value)
    {
        remove_overlapping(r);
        if (size == ENTRIES_MAX) {
            for (uint32_t i = 1; i < size; i++)
                entries[i - 1] = entries[i];
            size--;
        }
        entries[size++] = Entry{.range = r, .value = value};
    }
    const Entry *find(const vir::alias::SlotRange &r) const
    {
        for (uint32_t i = 0; i < size; i++)
            if (entries[i].range.slot == r.slot &&
                entries[i].range.offset == r.offset &&
                entries[i].range.size == r.size)
                return &entries[i];
        return nullptr;
    }
};

} // namespace

} // namespace vir::slot_forwarding

namespace vir
{

bool slot_forwarding_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::slot_forwarding::Entry;
    using vir::slot_forwarding::S;
    uint64_t pool_used = 0, removed = 0;
    Entry scratch[vir::slot_forwarding::ENTRIES_MAX];

    /* what there is to do: a load of a slot (forwarding), a pointer stored (its loads may be
       call words) or a p2i */
    bool slot_loads = false, pointer_words = false;
    uint32_t any_slot;
    int64_t any_offset;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];

        if (in.op == vir::Op::Load &&
            vir::alias::slot_address(f, in.a, &any_slot, &any_offset))
            slot_loads = true;
        else if (in.op == vir::Op::P2i ||
                 (in.op == vir::Op::Store &&
                  f->insns[in.b].type == vir::Type::Ptr))
            pointer_words = true;
    }
    if (!slot_loads && !pointer_words)
        return false;
    if (!vir::cfg_build(f))
        return false;
    vir::slot_forwarding::state_reserve();
    vir::alias::slots_escaping(f, S.escaped);
    for (uint32_t v = 0; v < f->insn_count; v++)
        S.rep[v] = v;
    for (uint32_t b = 0; b < f->block_count; b++)
        S.table_size[b] = VIR_BLOCK_NONE;
    for (uint32_t v = 0; pointer_words && v < f->insn_count; v++)
        S.call_args_only[v] = 1;
    for (uint32_t i = f->constant_count; pointer_words && i < f->insn_count;
         i++) {
        vir::OperandIterator it;
        uint32_t *p;
        bool call = vir::op_is_call(f->insns[i].op);

        vir::operand_iterator_init(&it, f, &f->insns[i], false);
        while ((p = vir::operand_iterator_next(&it)))
            if (!call || it.pos != 3)
                S.call_args_only[*p] = 0;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];
        vir::slot_forwarding::Table t{.entries = scratch};

        if (kb->predecessor_count == 1) {
            uint32_t p = f->extra[kb->predecessor_first];

            if (p < b && S.table_size[p] != VIR_BLOCK_NONE) {
                t.size = S.table_size[p];
                for (uint32_t i = 0; i < t.size; i++)
                    t.entries[i] = S.pool[S.table_at[p] + i];
            }
        }
        for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
            vir::Insn *in = &f->insns[i];
            vir::alias::SlotRange r;
            vir::OperandIterator it;
            uint32_t *p;

            /* operands first: a store's size is its value's type, and the value may be a load
               already replaced */
            if (removed) {
                vir::operand_iterator_init(&it, f, in, false);
                while ((p = vir::operand_iterator_next(&it)))
                    *p = vir::slot_forwarding::resolve(*p);
            }
            if (in->op == vir::Op::P2i && S.call_args_only[i]) {
                /* a call's argument word from a pointer (promotion read a pointer field as
                   one): the pointer itself */
                S.rep[i] = in->a;
                *in = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                removed++;
                continue;
            }
            bool slot = vir::alias::slot_access(f, in, &r);
            bool vol = in->flags & vir::VirInsnFlagVol;

            if (in->op == vir::Op::Load) {
                const Entry *e = nullptr;
                bool same;

                if (slot &&
                    !vol) /* (a pinned slot's stores are never entered) */
                    e = t.find(r);
                if (!e)
                    continue;
                uint32_t x = vir::slot_forwarding::resolve(e->value);

                if (!vir::slot_forwarding::load_rewrite(f, i, x, &same))
                    continue;
                removed++;
                if (same) {
                    S.rep[i] = x;
                    *in =
                        vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                }
                continue;
            }
            if (slot) {
                if (in->op == vir::Op::Store && !vol &&
                    !(f->slot[r.slot].flags & vir::VirSlotFlagPinned))
                    t.add(r, in->b);
                else
                    t.remove_overlapping(r);
                continue;
            }
            if (vir::slot_forwarding::may_write(in->op))
                t.remove_escaped();
        }
        if (pool_used + t.size <=
            vir::slot_forwarding::POOL_BYTES / sizeof(Entry)) {
            S.table_at[b] = static_cast<uint32_t>(pool_used);
            S.table_size[b] = t.size;
            for (uint32_t i = 0; i < t.size; i++)
                S.pool[pool_used++] = t.entries[i];
        }
    }
    if (!removed)
        return false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::OperandIterator it;
        uint32_t *p;

        if (f->insns[i].op == vir::Op::Nop)
            continue;
        vir::operand_iterator_init(&it, f, &f->insns[i], false);
        while ((p = vir::operand_iterator_next(&it)))
            *p = vir::slot_forwarding::resolve(*p);
    }
    ctx->changes += removed;
    vir::function_compact(f);
    vir::slot_forwarding::pointer_bitcasts_split(f, ctx);
    return true;
}

} // namespace vir
