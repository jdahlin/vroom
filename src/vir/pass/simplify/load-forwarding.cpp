/*
 * The simplifier's loads across blocks (ported from the pre-IR's, removed with its simplifier).
 *
 * The memory state of value numbering ends at every join and at every store.  A second table
 * keeps each load by base and constant offset for the blocks it dominates; a later load of the
 * same bytes is that value when nothing that may write them lies between the two.  "Between" is
 * by position in block order (canon's, which the pre-IR's was): a path from the first load L1
 * (after its last execution) to the second, L2, never visits a block before L1's (one that L1's
 * block does not dominate leads back through L1), and it passes L2's position only inside a
 * loop that holds L2 and not L1, since it must come back by a retreating edge.  So the positions
 * to check are those after L1 up to L2, or up to the end of the outermost such loop: a load in a
 * loop is the one before the loop when the loop writes nothing there, which is what hoisting it
 * would give.  Loops are the ranges of retreating edges; ranges that overlap without nesting
 * become one loop (`loop_is_merged`), which is always checked whole.
 *
 * What may write: a store, unless it is to the same base at an offset range apart from the
 * load's (the same value plus different constants are different addresses), and everything
 * else that starts a new memory state, which may write anything.  A store of another alias tag
 * than both loads' (SPEC 7.2: both the same nonzero tag; `vir::may_alias`) does not write the
 * bytes either, unless it is volatile.  A writer in a block that no
 * path from L1's block to L2's passes does not count (far_load_find).
 *
 * A store of a whole value is an entry as a load is: the value it wrote, with the store as the
 * position the range starts at (far_store_note).  Only a plain Op::Store is: an atomic store is
 * Op::Astore, a writer like any other, and a volatile one is not noted.
 */
#include <algorithm>
#include "common/keep-extremum.h"
#include "vir/alias.h"

#include "simplify-internal.h"

namespace vir::simplify
{

/* a = base + off: a value or a slot, and the constant offsets added to it */
void address_decompose(const State *state, uint32_t a, Address *address)
{
    const vir::Function *f = state->f;
    uint64_t off = 0;
    int64_t k = 0;

    a = state->resolve(a);
    for (int hop = 0; hop < 16; hop++) {
        const vir::Insn *in = &f->insns[a];

        if (in->op != vir::Op::Ptradd || state->is_constant(a) ||
            !value_integer_constant(state, state->resolve(in->b), &k))
            break;
        off += static_cast<uint64_t>(k);
        a = state->resolve(in->a);
    }
    address->slot =
        f->insns[a].op == vir::Op::Slotaddr && state->is_constant(a);
    if (address->slot) {
        off += static_cast<uint64_t>(f->insns[a].b) |
               static_cast<uint64_t>(f->insns[a].c) << 32;
        a = f->insns[a].a;
    }
    address->base = a;
    address->off = static_cast<int64_t>(off);
}

namespace
{

/* whether address a is a call of malloc's result plus constants: memory no earlier value
   points to */
bool is_fresh_allocation(const State *state, uint32_t *base_in)
{
    uint32_t base = *base_in;

    const vir::Function *f = state->f;

    for (int hop = 0; hop < 4 && f->insns[base].op == vir::Op::I2p; hop++)
        base = state->resolve(f->insns[base].a);
    const vir::Insn &in = f->insns[base];

    *base_in = base;
    if (vir::op_is_call(in.op) && in.type != vir::Type::Void &&
        (in.flags & vir::VirInsnFlagCallAllocation))
        return true;
    return in.op == vir::Op::Call && state->host &&
           state->host->library_function &&
           state->host->library_function(state->host->host, &f->insns[in.a]) ==
               vir::LibraryFunction::Malloc;
}

/* a value that cannot be a fresh allocation: one that exists before any call does (a parameter,
   an address, a block parameter of a block that dominates the call), or made before the call in
   its block */
bool is_older_than_allocations(const State *state, uint32_t base, uint32_t call)
{
    const vir::Function *f = state->f;
    vir::Op op = f->insns[base].op;

    if (op == vir::Op::Bparam) {
        /* (a join after the call may hand on its result: one that dominates the call holds what
           reached it before, or a trip's pointer that is still reachable, not malloc's) */
        const vir::Block &bb = f->blocks[state->block_of[base]];
        const vir::Block &cb = f->blocks[state->block_of[call]];

        return state->block_of[base] != state->block_of[call] &&
               bb.preorder <= cb.preorder && cb.preorder <= bb.preorder_last;
    }
    return op == vir::Op::Param || op == vir::Op::Symaddr ||
           (state->block_of[base] == state->block_of[call] && base < call);
}

/* the Symaddr, Slotaddr or memory argument's Param of the object that address a is an index into (a plus any offsets, the
   variable ones too: in bounds, as the language says), else NONE */
static uint32_t object_root(const State *state, uint32_t a)
{
    const vir::Function *f = state->f;

    for (int hop = 0; hop < 16; hop++) {
        a = state->resolve(a);
        if (f->insns[a].op == vir::Op::Symaddr ||
            f->insns[a].op == vir::Op::Slotaddr ||
            vir::alias::is_memory_argument(f, a))
            return a;
        if (f->insns[a].op != vir::Op::Ptradd)
            return NONE;
        a = f->insns[a].a;
    }
    return NONE;
}

/* the roots are two objects: slots, arguments in memory, globals, or two of these (symbols that name storage of
   their own: an asm label may make two names one) */
static bool are_two_objects(const State *state, uint32_t one, uint32_t other)
{
    if (one == NONE || other == NONE)
        return false;
    const vir::Insn &a = state->f->insns[one], &b = state->f->insns[other];

    if (a.op != b.op)
        return true;
    if (a.a == b.a)
        return false;
    return a.op == vir::Op::Slotaddr || a.op == vir::Op::Param ||
           (state->host && state->host->symbol_owns_storage &&
            state->host->symbol_owns_storage(state->host->host, a.a) &&
            state->host->symbol_owns_storage(state->host->host, b.a));
}

/* nothing at positions (lo, hi] may write the w bytes at A, read with alias tag tag (0: any) */
bool bytes_are_unwritten(const State *state, uint32_t lo, uint32_t hi,
                         const Address *address, int64_t w, bool on_paths,
                         uint32_t tag)
{
    const vir::Function *f = state->f;
    uint32_t i = 0, n = state->writer_count, root = NONE;

    if (!address->slot)
        root = object_root(state, address->base);

    while (i < n) { /* the first writer after lo */
        uint32_t m = i + (n - i) / 2;

        if (state->positions[state->writers[m]] <= lo)
            i = m + 1;
        else
            n = m;
    }
    for (n = 0;
         i < state->writer_count && state->positions[state->writers[i]] <= hi;
         i++, n++) {
        const vir::Insn *in = &f->insns[state->writers[i]];
        Address b{};

        if (on_paths && state->path_marks[state->block_of[state->writers[i]]] !=
                            state->path_stamp)
            continue; /* (a block no path between the two passes through) */
        if (in->op == vir::Op::Nop)
            continue; /* (a store that was dropped) */
        if (n == FAR_LOAD_WRITERS_MAX)
            return false;
        if (in->op ==
            vir::Op::Store) { /* (a store into memory malloc just gave) */
            Address w_address{};

            address_decompose(state, in->a, &w_address);
            uint32_t call = w_address.base;

            if (!w_address.slot && is_fresh_allocation(state, &call) &&
                (address->slot ||
                 is_older_than_allocations(state, address->base, call)))
                continue;
        }
        if (address->slot) {
            /* a slot's bytes: vir/alias.h decides (a call or a store elsewhere does not reach
               a slot whose address does not escape) */
            if (vir::alias::slot_may_be_written(
                    f, state->escaped, in,
                    vir::alias::SlotRange{.slot = address->base,
                                          .offset = address->off,
                                          .size = static_cast<uint64_t>(w)}))
                return false;
            continue;
        }
        /* (what is stored, copied or filled is in another object, whatever the offset into either) */
        if ((in->op == vir::Op::Store || in->op == vir::Op::Memcpy ||
             in->op == vir::Op::Memset) &&
            are_two_objects(state, root, object_root(state, in->a)))
            continue;
        if (in->op != vir::Op::Store)
            return false;
        /* (a plain store of another alias tag than the bytes' own does not write them; to the same
           address, a program that reads them as two types, it does, as in LLVM) */
        address_decompose(state, in->a, &b);
        if (!(in->flags & vir::VirInsnFlagVol) &&
            !vir::may_alias(tag, vir::access_tag(in)) &&
            (b.base != address->base || b.slot != address->slot ||
             b.off != address->off))
            continue;
        auto sw = static_cast<int64_t>(access_bytes(f, in));
        /* (a wider access than the scalar global is not inside it: an int store through a
           pointer leaves a char global alone) */
        if (!address->slot && f->insns[address->base].op == vir::Op::Symaddr &&
            state->host && state->host->symbol_size &&
            b.base != address->base) {
            uint64_t size = state->host->symbol_size(state->host->host,
                                                     f->insns[address->base].a);

            if (size && static_cast<uint64_t>(sw) > size)
                continue;
        }
        if (b.base != address->base || b.slot != address->slot ||
            b.off <= -FAR_LOAD_OFFSET_MAX || b.off >= FAR_LOAD_OFFSET_MAX ||
            !(b.off + sw <= address->off || address->off + w <= b.off))
            return false;
    }
    return true;
}

/* the blocks on a path from block from to block to (from dominates to), marked with a new
   S->path_stamp; false when there are more than a few, and nothing is to be skipped */
bool path_blocks_mark(State *state, uint32_t from, uint32_t to)
{
    constexpr uint32_t limit = 64;
    const vir::Function *f = state->f;
    uint32_t n = 0;

    state->path_stamp++;
    state->path_marks[to] = state->path_stamp;
    state->path_queue[n++] = to;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t b = state->path_queue[i];

        if (b == from)
            continue;
        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t r = f->extra[f->blocks[b].predecessor_first + j];

            if (state->path_marks[r] == state->path_stamp)
                continue;
            if (n == limit)
                return false;
            state->path_marks[r] = state->path_stamp;
            state->path_queue[n++] = r;
        }
    }
    return true;
}

/* nothing writes the `bytes` bytes at `address` on the way from the access l1 to q, which it
   dominates */
bool bytes_hold_since(State *state, uint32_t l1, uint32_t q,
                      const Address *address, int64_t bytes, uint32_t tag)
{
    const uint32_t ia = state->block_of[l1];
    uint32_t hi = state->positions[q] - 1; /* (q may be a store itself) */

    for (uint32_t l = state->loop_innermost[state->block_of[q]]; l != NONE;
         l = state->loop_parent[l]) {
        if (state->loop_start[l] <= ia && !state->loop_is_merged[l])
            break; /* it holds l1 too: round it is through l1 again */
        common::keep_max(hi, state->block_end_positions[state->loop_end[l]]);
    }
    /* (a writer between the two in block order that no path from l1 to q passes, a sibling
       branch's, does not count: zlib's send_bits) */
    const bool on_paths =
        path_blocks_mark(state, state->block_of[l1], state->block_of[q]);

    return bytes_are_unwritten(state, state->positions[l1], hi, address, bytes,
                               on_paths, tag);
}

} // namespace

/* positions, writers and loops for far_load_find (the blocks in their order) */
void far_load_init(State *state)
{
    const vir::Function *f = state->f;

    if (f->slot_count) /* (read only for a load of a slot) */
        vir::alias::slots_escaping(f, state->escaped);
    uint32_t n = f->block_count, pos = 0, sp = 0, nl = 0, *stk = state->stack;
    uint32_t *iend = stk + n;

    for (uint32_t b = 0; b < n; b++) {
        uint32_t terminator = vir::block_terminator(f, b);

        for (uint32_t q = state->first[b];; q = state->next[q]) {
            uint32_t x = q;

            if (!q)
                x = terminator;
            if (!x)
                break;
            if (state->resolve(x) == x) {
                state->positions[x] = ++pos;
                if (vir::alias::may_write(f->insns[x].op))
                    state->writers[state->writer_count++] = x;
            }
            if (!q)
                break;
        }
        state->block_end_positions[b] = pos;
        /* the last block a retreating edge comes from */
        iend[b] = NONE;
        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t r = f->extra[f->blocks[b].predecessor_first + j];

            if (r >= b && (iend[b] == NONE || r > iend[b]))
                iend[b] = r;
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        while (sp && state->loop_end[stk[sp - 1]] < i)
            sp--;
        if (iend[i] != NONE) {
            if (sp && state->loop_end[stk[sp - 1]] < iend[i]) {
                /* it leaves the open loops it ends after: one loop with each of them */
                for (uint32_t k = sp;
                     k-- > 0 && state->loop_end[stk[k]] < iend[i];)
                    state->loop_end[stk[k]] = iend[i],
                    state->loop_is_merged[stk[k]] = 1;
            } else {
                state->loop_start[nl] = i, state->loop_end[nl] = iend[i];
                state->loop_is_merged[nl] = 0;
                state->loop_parent[nl] = NONE;
                if (sp)
                    state->loop_parent[nl] = stk[sp - 1];
                stk[sp++] = nl++;
            }
        }
        state->loop_innermost[i] = NONE;
        if (sp)
            state->loop_innermost[i] = stk[sp - 1];
    }
}

/* load q of the bytes at A: the table's entry for them, and whether its load (an earlier one in
 * a dominating block) still holds at q */
ValueEntry *far_load_find(State *state, uint32_t q, const Address *address,
                          bool *ok)
{
    const vir::Function *f = state->f;
    const vir::Insn *in = &f->insns[q];
    uint32_t slot = 0;

    if (address->slot)
        slot = 0x100;
    ValueEntry key = {
        .opcode = vir::Op::Load,
        .type = load_key_type(in->type),
        .flags = (in->flags & (3 | vir::VirInsnFlagMs)) | slot,
        .a = address->base,
        .b = static_cast<uint32_t>(static_cast<uint64_t>(address->off)),
        .c = static_cast<uint32_t>(static_cast<uint64_t>(address->off) >> 32),
        .generation = 0,
        .value = 0,
        .far_load = true,
        .source = q};
    ValueEntry *t = value_table_lookup(state, &key);
    const uint32_t l1 = t->source;

    *ok = false;
    if (!t->value) {
        *t = key; /* (the caller sets the value and logs it) */
        return t;
    }
    if (!state->positions[l1] || state->positions[l1] >= state->positions[q] ||
        state->resolve(l1) != l1 ||
        (f->insns[l1].op != vir::Op::Load && f->insns[l1].op != vir::Op::Store))
        return t;
    /* (both accesses of one tag: the bytes are an object of that type) */
    uint32_t tag = vir::access_tag(in);

    if (vir::access_tag(&f->insns[l1]) != tag)
        tag = 0;
    *ok = bytes_hold_since(state, l1, q, address,
                           static_cast<int64_t>(access_bytes(f, in)), tag);
    return t;
}

/* load q extends an i32 at `address` to an i64 (`a[J]` of an int J): the i32 that a dominating
   store or load left there, 0: none, or something may have written the bytes since.  An i32 has
   another entry than the load's own */
uint32_t far_word_find(State *state, uint32_t q, const Address *address)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[q];
    constexpr uint32_t word = 2; /* (log2 of 4 bytes) */
    uint32_t flags = word;

    if (in.type != vir::Type::I64 || vir::insn_width_log2(in.flags) != word)
        return 0;
    if (address->slot)
        flags |= 0x100;
    ValueEntry key = {
        .opcode = vir::Op::Load,
        .type = load_key_type(vir::Type::I32),
        .flags = flags,
        .a = address->base,
        .b = static_cast<uint32_t>(static_cast<uint64_t>(address->off)),
        .c = static_cast<uint32_t>(static_cast<uint64_t>(address->off) >> 32),
        .generation = 0,
        .value = 0,
        .far_load = true,
        .source = q};
    const ValueEntry *t = value_table_lookup(state, &key);
    if (!t->value)
        return 0;
    const uint32_t from = t->source, value = state->resolve(t->value);
    if (!state->positions[from] ||
        state->positions[from] >= state->positions[q] ||
        state->resolve(from) != from ||
        f->insns[value].type != vir::Type::I32 ||
        (f->insns[from].op != vir::Op::Load &&
         f->insns[from].op != vir::Op::Store))
        return 0;
    uint32_t tag = vir::access_tag(&in);
    if (vir::access_tag(&f->insns[from]) != tag)
        tag = 0;
    if (!bytes_hold_since(state, from, q, address, 4, tag))
        return 0;
    return value;
}

/* store q writes back what a load read from the same bytes, and nothing wrote them since
   (c -= c >> 8 of a byte c).  Without an alias tag: a store between of another type makes the
   bytes an object of that type, and q makes them one of its own again.  So does q itself
   where its tag is not the load's: it writes no new bytes, but a later access of its type is
   then of this object, and must not move in front of the store that made the other type. */
bool store_is_of_loaded(State *state, uint32_t q)
{
    const vir::Function *f = state->f;
    const vir::Insn &store = f->insns[q];
    const uint32_t v = state->resolve(store.b);
    const vir::Insn &load = f->insns[v];
    Address to = {}, from = {};

    if (load.op != vir::Op::Load ||
        ((load.flags | store.flags) & vir::VirInsnFlagVol) ||
        vir::insn_width_log2(load.flags) != vir::insn_width_log2(store.flags) ||
        vir::access_tag(&load) != vir::access_tag(&store) ||
        !state->positions[v] || !state->positions[q] ||
        state->positions[v] >= state->positions[q])
        return false;
    address_decompose(state, store.a, &to);
    address_decompose(state, load.a, &from);
    if (to.base != from.base || to.slot != from.slot || to.off != from.off ||
        to.off <= -FAR_LOAD_OFFSET_MAX || to.off >= FAR_LOAD_OFFSET_MAX)
        return false;
    return bytes_hold_since(state, v, q, &to,
                            static_cast<int64_t>(access_bytes(f, &store)), 0);
}

/* the far table's entry for `flags`' bytes at A: value, written by store q in block b.  An
   entry of a dominating block is shadowed for b's subtree, and b's own is replaced. */
static void far_entry_set(State *state, uint32_t q, uint32_t b,
                          const Address *address, uint32_t flags,
                          uint32_t value)
{
    if (address->slot)
        flags |= 0x100;
    ValueEntry key = {
        .opcode = vir::Op::Load,
        .type = load_key_type(state->f->insns[value].type),
        .flags = flags,
        .a = address->base,
        .b = static_cast<uint32_t>(static_cast<uint64_t>(address->off)),
        .c = static_cast<uint32_t>(static_cast<uint64_t>(address->off) >> 32),
        .generation = 0,
        .value = value,
        .far_load = true,
        .source = q};
    ValueEntry *t = value_table_lookup(state, &key);

    if (!t->value) {
        state->value_add(t);
        *t = key;
    } else if (state->block_of[t->source] == b) {
        *t = key; /* (b's own entry: it goes when b's subtree is left) */
    } else {
        *state->value_shadow() =
            key; /* (an outer block's: back when b's is left) */
    }
}

/* store q (in block b) of a whole value: the far table's entry for its bytes is the value it
   wrote, for the loads it dominates (far_load_find checks what lies between).  A store of the
   low bytes of a constant is two entries, the constant as a zero- and as a sign-extending load
   reads it (char c = 65; later loads of c). */
void far_store_note(State *state, uint32_t q, uint32_t b)
{
    const vir::Insn *in = &state->f->insns[q];
    uint32_t value = state->resolve(in->b);
    vir::Type vt = state->f->insns[value].type;
    uint32_t width = vir::insn_width_log2(in->flags);
    int64_t k = 0;
    Address address = {};

    if (!state->positions[q] || (in->flags & vir::VirInsnFlagVol) ||
        vir::type_is_vector(vt) || !vir::type_size(vt))
        return;
    bool narrow = (vt == vir::Type::I32 || vt == vir::Type::I64) && width < 3 &&
                  1u << width < vir::type_size(vt) &&
                  value_integer_constant(state, value, &k);

    if (1u << width != vir::type_size(vt) && !narrow)
        return;
    address_decompose(state, in->a, &address);
    if (address.off <= -FAR_LOAD_OFFSET_MAX ||
        address.off >= FAR_LOAD_OFFSET_MAX)
        return;
    if (!narrow) {
        far_entry_set(state, q, b, &address, width, value);
        return;
    }
    unsigned bits = 8u << width;
    uint64_t low = static_cast<uint64_t>(k) & ((1ull << bits) - 1);
    auto signed_low = static_cast<int64_t>(low);

    if (low >> (bits - 1))
        signed_low -= static_cast<int64_t>(1ull << bits);
    far_entry_set(state, q, b, &address, width,
                  constant_integer(state, vt, static_cast<int64_t>(low)));
    far_entry_set(state, q, b, &address, width | vir::VirInsnFlagMs,
                  constant_integer(state, vt, signed_low));
}

} // namespace vir::simplify
