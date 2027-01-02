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
 *     overlaps go, except a zero fill's, which only loses the bytes the store writes;
 *   - a zero memset of a slot range (of at most 64 bytes) is entered as a zero fill: a load of
 *     bytes it still holds is 0 (in place an iconst, which vir::canon then moves), when the
 *     simplifier runs later to fold it (ctx->simplifies_after: at -O1 the constant would only
 *     be materialized and masked where the load was);
 *   - any other access of a slot range that may write it (a volatile store, a memset) removes
 *     the entries it overlaps;
 *   - anything else that may write memory (a call, a store through a pointer, an atomic, asm,
 *     a barrier) removes the entries of slots whose address escapes: what it writes there is
 *     not known.  A slot that does not escape is written only by its own accesses;
 *   - a load (not volatile) of exactly an entry's bytes becomes the entry's value: in place, as
 *     itself when the types agree, as a trunc or ext when the load narrows or extends it, a
 *     bitcast between an integer and a float of its size, a p2i of a stored pointer (the pointer
 *     itself when the load is only a call's argument word, as a call takes either),
 *     the pointer of a stored p2i (a class with a pointer in it, copied as integers).
 *
 * A copy of a slot whose bytes the table has, every one, is a store of each value (from -O2): a
 * small class made on the stack for a call that is inlined and copies it on, as in push_back(P{a, b}).
 * The copy reads several fields at once, which the processor cannot do before the stores of the
 * fields have reached the cache, some 15 cycles.
 *
 *     store.4 $s, v0                     store.4 $s, v0
 *     store.4 $s+4, v1              =>   store.4 $s+4, v1
 *     memcpy p, $s, 8                    store.4 p, v0
 *                                        store.4 p+4, v1
 *
 * The slot's own stores stay when its address escapes (to the call that makes the vector larger).
 *
 * A p2i whose value is only call arguments is its pointer too: the walker's call words are i64,
 * and promotion reads a stored pointer back as one.
 *
 * The loads that became values are renamed in every operand, then vir::function_compact.
 */
#include <algorithm>
#include <array>
#include <bit>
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
    uint64_t
        zero_bytes; /* a zero fill: a bit per byte of range still 0 (value unused) */
};

constexpr int64_t ZERO_FILL_BYTES_MAX = 64;

/* the bits of bytes [offset, offset + size) of a zero fill starting at base, clipped to it */
uint64_t byte_bits(int64_t base, int64_t offset, uint64_t size)
{
    int64_t from = std::max<int64_t>(offset - base, 0);
    int64_t to = std::min<int64_t>(offset - base + static_cast<int64_t>(size),
                                   ZERO_FILL_BYTES_MAX);
    if (from >= to)
        return 0;
    auto width = static_cast<uint64_t>(to - from);
    uint64_t bits = ~uint64_t{0};
    if (width < 64)
        bits = (uint64_t{1} << width) - 1;
    return bits << from;
}

/* how a value is used, for the call-argument rules */
enum class CallUses : uint8_t {
    Other, /* by anything but a call's argument word */
    None,  /* by nothing */
    Only   /* only as call arguments */
};

constexpr uint32_t ENTRIES_MAX = 64; /* per table: the oldest goes beyond it */
constexpr uint64_t POOL_BYTES = 1ull << 32;
constexpr uint32_t COPIES_MAX = 256; /* of a function */
constexpr uint32_t COPY_STORES_MAX = 8;

/* a memcpy that becomes stores, by offset */
struct Copy {
    uint32_t insn = 0, count = 0;
    std::array<uint32_t, COPY_STORES_MAX> value = {};
    std::array<uint8_t, COPY_STORES_MAX> offset = {}, width_log2 = {};
};

struct State {
    uint8_t *escaped; /* per slot */
    Entry *pool; /* the tables at the end of each block, one after another */
    uint32_t *table_at; /* per block: its table's first entry in pool */
    uint32_t
        *table_size; /* per block: its entries; vir::BLOCK_NONE not swept yet */
    uint32_t *rep;   /* per value: the value that replaces it */
    CallUses *call_args_only; /* per value */
    uint8_t *
        stored_only; /* per value: used, and only as the value a store writes */
};

thread_local State state;
thread_local std::array<Copy, COPIES_MAX> copies;

/* *p reserved unless an earlier job already did (one that failed between two reservations
   leaves the rest unset, for the next job on the thread) */
template <typename T> void reserve(T **p, uint64_t bytes)
{
    if (!*p)
        *p = static_cast<T *>(port::vreserve(bytes, "vir: slot-forwarding"));
}

void state_reserve()
{
    reserve(&state.escaped, vir::MAX_SLOT);
    reserve(&state.pool, POOL_BYTES);
    reserve(&state.table_at, sizeof(uint32_t) * vir::MAX_BLK);
    reserve(&state.table_size, sizeof(uint32_t) * vir::MAX_BLK);
    reserve(&state.rep, sizeof(uint32_t) * vir::MAX_INS);
    reserve(&state.call_args_only, vir::MAX_INS);
    reserve(&state.stored_only, vir::MAX_INS);
}

uint32_t resolve(uint32_t v)
{
    while (state.rep[v] != v)
        v = state.rep[v];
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

/* what load reads where x was stored: the pointer when x is its p2i */
uint32_t pointer_stored(const vir::Function *f, uint32_t load, uint32_t x)
{
    if (f->insns[load].type == vir::Type::Ptr && f->insns[x].op == vir::Op::P2i)
        return resolve(f->insns[x].a);
    return x;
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

        /* (a float's bits only stored again, a complex copied out of its temporary: the
           float itself, a store's width being its value's) */
        if (whole && bitcast_pair(xt, ty) && state.stored_only[load]) {
            *same = true;
            return true;
        }
        if (whole && bitcast_pair(xt, ty))
            return rewrite(vir::Op::Bitcast, 0);
        if (xt == vir::Type::Ptr && ty == vir::Type::I64 && width == 3) {
            /* a call takes the pointer as its argument word as it is */
            if (state.call_args_only[load] != CallUses::Other) {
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

/* each copy becomes its stores */
void copies_replace(vir::Function *f, uint32_t copy_count)
{
    vir::Editor ed(f);
    uint32_t next = 0;

    for (uint32_t b = 0; b < f->block_count && next < copy_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;

        if (copies[next].insn < old.first || copies[next].insn >= end)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < end; i++) {
            if (next == copy_count || copies[next].insn != i) {
                ed.copy(i);
                continue;
            }
            const Copy &copy = copies[next++];
            const vir::Insn in = f->insns[i];
            for (uint32_t k = 0; k < copy.count; k++) {
                uint32_t align = vir::insn_align_log2(in.flags);
                if (copy.offset[k])
                    align = std::min<uint32_t>(
                        align, static_cast<uint32_t>(
                                   std::countr_zero(copy.offset[k])));
                const uint32_t value = ed.resolve(resolve(copy.value[k]));
                const vir::Type type = f->insns[value].type;
                /* (a vector's width is its lanes') */
                const uint32_t width_log2 =
                    vir::type_is_vector(type)
                        ? static_cast<uint32_t>(
                              std::countr_zero(vir::type_lane_size(type)))
                        : copy.width_log2[k];
                ed.insert(vir::Insn{.op = vir::Op::Store,
                                    .type = vir::Type::Void,
                                    .flags = static_cast<uint16_t>(width_log2 |
                                                                   align << 4),
                                    .a = vir::address_past(ed, ed.resolve(in.a),
                                                           copy.offset[k], i),
                                    .b = value},
                          i);
            }
        }
    }
    ed.finish();
}

class Table
{
  public:
    Entry *entries{};
    uint32_t size = 0;

    /* the entries r overlaps go; a zero fill only loses r's bytes when store_into says r is
       a store's */
    void remove_overlapping(const vir::alias::SlotRange &r,
                            bool store_into = false)
    {
        keep_if([&](Entry &e) {
            if (!vir::alias::overlap(e.range, r))
                return true;
            if (store_into && e.zero_bytes)
                e.zero_bytes &= ~byte_bits(e.range.offset, r.offset, r.size);
            return store_into && e.zero_bytes != 0;
        });
    }
    void remove_escaped()
    {
        keep_if([](const Entry &e) { return !state.escaped[e.range.slot]; });
    }
    void add(const vir::alias::SlotRange &r, uint32_t value)
    {
        remove_overlapping(r, true);
        append(Entry{.range = r, .value = value, .zero_bytes = 0});
    }
    void add_zero_fill(const vir::alias::SlotRange &r)
    {
        remove_overlapping(r);
        append(Entry{.range = r,
                     .value = 0,
                     .zero_bytes = byte_bits(r.offset, r.offset, r.size)});
    }
    /* the store entry of exactly r's bytes */
    const Entry *find(const vir::alias::SlotRange &r) const
    {
        for (uint32_t i = 0; i < size; i++)
            if (!entries[i].zero_bytes && entries[i].range.slot == r.slot &&
                entries[i].range.offset == r.offset &&
                entries[i].range.size == r.size)
                return &entries[i];
        return nullptr;
    }
    /* the stores that memcpy i is, of the slot bytes r; false: not every byte is known, or one store
       has all of them */
    bool copy_find(const vir::alias::SlotRange &r, uint32_t i, Copy *copy) const
    {
        *copy = Copy{.insn = i};
        for (uint64_t at = 0; at < r.size;) {
            const Entry *next = nullptr;
            for (uint32_t k = 0; k < size && !next; k++)
                if (!entries[k].zero_bytes && entries[k].range.slot == r.slot &&
                    entries[k].range.offset ==
                        r.offset + static_cast<int64_t>(at))
                    next = &entries[k];
            if (!next || copy->count == COPY_STORES_MAX ||
                next->range.size > r.size - at)
                return false;
            copy->value[copy->count] = next->value;
            copy->offset[copy->count] = static_cast<uint8_t>(at);
            copy->width_log2[copy->count] =
                static_cast<uint8_t>(std::countr_zero(next->range.size));
            copy->count++;
            at += next->range.size;
        }
        return copy->count > 1;
    }
    /* whether a zero fill still holds 0 in every byte of r */
    bool zero(const vir::alias::SlotRange &r) const
    {
        for (uint32_t i = 0; i < size; i++) {
            const Entry &e = entries[i];
            if (!e.zero_bytes || !vir::alias::covers(e.range, r))
                continue;
            uint64_t want = byte_bits(e.range.offset, r.offset, r.size);
            if (want && (e.zero_bytes & want) == want &&
                r.offset + static_cast<int64_t>(r.size) - e.range.offset <=
                    ZERO_FILL_BYTES_MAX)
                return true;
        }
        return false;
    }

  private:
    /* the entries keep(e) keeps, in their order (the oldest is the one append drops) */
    template <typename Keep> void keep_if(Keep keep)
    {
        uint32_t n = 0;
        for (uint32_t i = 0; i < size; i++)
            if (keep(entries[i]))
                entries[n++] = entries[i];
        size = n;
    }
    void append(const Entry &e)
    {
        if (size == ENTRIES_MAX) {
            for (uint32_t i = 1; i < size; i++)
                entries[i - 1] = entries[i];
            size--;
        }
        entries[size++] = e;
    }
};

} // namespace

} // namespace vir::slot_forwarding

namespace vir
{

bool slot_forwarding_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::slot_forwarding::Entry;
    using vir::slot_forwarding::state;
    uint64_t pool_used = 0, removed = 0, zeros = 0;
    uint32_t copy_count = 0;
    std::array<Entry, vir::slot_forwarding::ENTRIES_MAX> scratch;

    /* what there is to do: a load of a slot (forwarding), a pointer stored (its loads may be
       call words) or a p2i */
    bool slot_loads = false, pointer_words = false, slot_copies = false;
    uint32_t any_slot = 0;
    int64_t any_offset = 0;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];

        if (in.op == vir::Op::Load &&
            vir::alias::slot_address(f, in.a, &any_slot, &any_offset))
            slot_loads = true;
        else if (in.op == vir::Op::Memcpy &&
                 vir::alias::slot_address(f, in.b, &any_slot, &any_offset))
            slot_copies = ctx->simplifies_after && !ctx->for_size;
        else if (in.op == vir::Op::P2i ||
                 (in.op == vir::Op::Store &&
                  f->insns[in.b].type == vir::Type::Ptr))
            pointer_words = true;
    }
    if (!slot_loads && !pointer_words && !slot_copies)
        return false;
    if (!vir::cfg_build(f))
        return false;
    vir::slot_forwarding::state_reserve();
    vir::alias::slots_escaping(f, state.escaped);
    for (uint32_t v = 0; v < f->insn_count; v++)
        state.rep[v] = v;
    for (uint32_t b = 0; b < f->block_count; b++)
        state.table_size[b] = vir::BLOCK_NONE;
    for (uint32_t v = 0; pointer_words && v < f->insn_count; v++)
        state.call_args_only[v] = vir::slot_forwarding::CallUses::None;
    for (uint32_t i = f->constant_count; pointer_words && i < f->insn_count;
         i++) {
        uint32_t *p = nullptr;
        bool call = vir::op_is_call(f->insns[i].op);

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        while ((p = vir::operand_iterator_next(&it))) {
            if (!call || it.pos != 3)
                state.call_args_only[*p] =
                    vir::slot_forwarding::CallUses::Other;
            else if (state.call_args_only[*p] ==
                     vir::slot_forwarding::CallUses::None)
                state.call_args_only[*p] = vir::slot_forwarding::CallUses::Only;
        }
    }
    for (uint32_t v = 0; slot_loads && v < f->insn_count; v++)
        state.stored_only[v] = 2; /* (2: no use yet) */
    for (uint32_t i = f->constant_count; slot_loads && i < f->insn_count; i++) {
        uint32_t *p = nullptr;
        /* (a store of the value's whole width: a narrower one keeps an integer operand) */
        bool store = f->insns[i].op == vir::Op::Store &&
                     f->insns[i].b < f->insn_count &&
                     (1u << vir::insn_width_log2(f->insns[i].flags)) ==
                         vir::type_size(f->insns[f->insns[i].b].type);

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        while ((p = vir::operand_iterator_next(&it)))
            state.stored_only[*p] = static_cast<uint8_t>(store && it.pos == 1 &&
                                                         state.stored_only[*p]);
    }
    for (uint32_t v = 0; slot_loads && v < f->insn_count; v++)
        state.stored_only[v] = state.stored_only[v] == 1;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *kb = &f->blocks[b];
        vir::slot_forwarding::Table t{.entries = scratch.data()};

        if (kb->predecessor_count == 1) {
            uint32_t p = f->extra[kb->predecessor_first];

            if (p < b && state.table_size[p] != vir::BLOCK_NONE) {
                t.size = state.table_size[p];
                for (uint32_t i = 0; i < t.size; i++)
                    t.entries[i] = state.pool[state.table_at[p] + i];
            }
        }
        for (uint32_t i = kb->first; i < kb->first + kb->insn_count; i++) {
            vir::Insn *in = &f->insns[i];
            vir::alias::SlotRange r{};
            vir::OperandIterator it{};
            uint32_t *p = nullptr;

            /* operands first: a store's size is its value's type, and the value may be a load
               already replaced */
            if (removed) {
                it = vir::operand_iterator(f, in, false);
                while ((p = vir::operand_iterator_next(&it)))
                    *p = vir::slot_forwarding::resolve(*p);
            }
            /* (an unused one stays: it may be its slot's only exposure, SPEC 6.4) */
            if (in->op == vir::Op::P2i &&
                state.call_args_only[i] ==
                    vir::slot_forwarding::CallUses::Only) {
                /* a call's argument word from a pointer (promotion read a pointer field as
                   one): the pointer itself */
                state.rep[i] = in->a;
                *in = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                removed++;
                continue;
            }
            vir::alias::SlotRange from = {};
            int64_t copied = 0;
            if (slot_copies && vir::alias::memcpy_length(f, in, &copied) &&
                copy_count < vir::slot_forwarding::COPIES_MAX &&
                vir::alias::slot_address(f, in->b, &from.slot, &from.offset) &&
                !(f->slot[from.slot].flags & vir::VirSlotFlagPinned) &&
                copied <= vir::slot_forwarding::ZERO_FILL_BYTES_MAX) {
                from.size = static_cast<uint64_t>(copied);
                if (t.copy_find(from, i,
                                &vir::slot_forwarding::copies[copy_count]))
                    copy_count++;
            }
            bool slot = vir::alias::slot_access(f, in, &r);
            bool vol = in->flags & vir::VirInsnFlagVol;

            if (in->op == vir::Op::Load) {
                const Entry *e = nullptr;
                bool same = false;

                if (slot &&
                    !vol) /* (a pinned slot's stores are never entered) */
                    e = t.find(r);
                if (!e && slot && !vol &&
                    (in->type == vir::Type::I32 ||
                     in->type == vir::Type::I64) &&
                    ctx->simplifies_after && t.zero(r)) {
                    /* (an iconst in the block: vir::canon moves it) */
                    *in = vir::Insn{.op = vir::Op::Iconst, .type = in->type};
                    zeros++;
                    continue;
                }
                if (!e)
                    continue;
                uint32_t x = vir::slot_forwarding::pointer_stored(
                    f, i, vir::slot_forwarding::resolve(e->value));

                if (!vir::slot_forwarding::load_rewrite(f, i, x, &same))
                    continue;
                removed++;
                if (same) {
                    state.rep[i] = x;
                    *in =
                        vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
                }
                continue;
            }
            if (slot) {
                int64_t length = 0;
                bool pinned = f->slot[r.slot].flags & vir::VirSlotFlagPinned;
                if (in->op == vir::Op::Store && !vol && !pinned)
                    t.add(r, in->b);
                else if (!vol && !pinned &&
                         vir::alias::memset_zero_length(f, in, &length) &&
                         length <= vir::slot_forwarding::ZERO_FILL_BYTES_MAX)
                    t.add_zero_fill(r);
                else
                    t.remove_overlapping(r);
                continue;
            }
            /* a second return from setjmp finds memory as a later longjmp left it: nothing
               known before it holds after (a slot not pinned is VIR from elsewhere) */
            if (in->op == vir::Op::Setjmp)
                t.size = 0;
            else if (vir::alias::may_write(in->op))
                t.remove_escaped();
        }
        if (pool_used + t.size <=
            vir::slot_forwarding::POOL_BYTES / sizeof(Entry)) {
            state.table_at[b] = static_cast<uint32_t>(pool_used);
            state.table_size[b] = t.size;
            for (uint32_t i = 0; i < t.size; i++)
                state.pool[pool_used++] = t.entries[i];
        }
    }
    if (!removed && !zeros && !copy_count)
        return false;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        uint32_t *p = nullptr;

        if (f->insns[i].op == vir::Op::Nop)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
        while ((p = vir::operand_iterator_next(&it)))
            *p = vir::slot_forwarding::resolve(*p);
    }
    ctx->changes += removed + zeros + copy_count;
    if (copy_count)
        vir::slot_forwarding::copies_replace(f, copy_count);
    if (zeros) {
        if (!vir::canon(f))
            return true;
    } else {
        vir::function_compact(f);
    }
    vir::slot_forwarding::pointer_bitcasts_split(f, ctx);
    return true;
}

} // namespace vir
