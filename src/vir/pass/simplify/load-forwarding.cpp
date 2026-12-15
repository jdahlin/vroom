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

#include "simplify-internal.h"

namespace vir::simplify
{

/* a = base + off: a value or a slot, and the constant offsets added to it */
void address_decompose(const State *S, uint32_t a, Address *A)
{
    const vir::Function *f = S->f;
    uint64_t off = 0;
    int64_t k = 0;

    a = S->resolve(a);
    for (int hop = 0; hop < 16; hop++) {
        const vir::Insn *in = &f->insns[a];

        if (in->op != vir::Op::Ptradd || S->is_constant(a) ||
            !value_integer_constant(S, S->resolve(in->b), &k))
            break;
        off += static_cast<uint64_t>(k);
        a = S->resolve(in->a);
    }
    A->slot = f->insns[a].op == vir::Op::Slotaddr && S->is_constant(a);
    if (A->slot) {
        off += static_cast<uint64_t>(f->insns[a].b) |
               static_cast<uint64_t>(f->insns[a].c) << 32;
        a = f->insns[a].a;
    }
    A->base = a;
    A->off = static_cast<int64_t>(off);
}

namespace
{

/* whether address a is a call of malloc's result plus constants: memory no earlier value
   points to */
bool is_fresh_allocation(const State *S, uint32_t *base_in)
{
    uint32_t base = *base_in;

    const vir::Function *f = S->f;

    for (int hop = 0; hop < 4 && f->insns[base].op == vir::Op::I2p; hop++)
        base = S->resolve(f->insns[base].a);
    const vir::Insn &in = f->insns[base];

    *base_in = base;
    return in.op == vir::Op::Call && S->host && S->host->library_function &&
           S->host->library_function(S->host->host, &f->insns[in.a]) ==
               vir::LibraryFunction::Malloc;
}

/* a value that cannot be a fresh allocation: one that exists before any call does (a parameter,
   an address, a block parameter of a block that dominates the call), or made before the call in
   its block */
bool is_older_than_allocations(const State *S, uint32_t base, uint32_t call)
{
    const vir::Function *f = S->f;
    vir::Op op = f->insns[base].op;

    if (op == vir::Op::Bparam) {
        /* (a join after the call may hand on its result: one that dominates the call holds what
           reached it before, or a trip's pointer that is still reachable, not malloc's) */
        const vir::Block &bb = f->blocks[S->block_of[base]];
        const vir::Block &cb = f->blocks[S->block_of[call]];

        return S->block_of[base] != S->block_of[call] &&
               bb.preorder <= cb.preorder && cb.preorder <= bb.preorder_last;
    }
    return op == vir::Op::Param || op == vir::Op::Symaddr ||
           (S->block_of[base] == S->block_of[call] && base < call);
}

/* the Symaddr (a symbol plus a constant) of the global object that address a is an index into (a plus any offsets, the
   variable ones too: in bounds, as the language says), else NONE */
static uint32_t global_root(const State *S, uint32_t a)
{
    const vir::Function *f = S->f;

    for (int hop = 0; hop < 16; hop++) {
        a = S->resolve(a);
        if (f->insns[a].op == vir::Op::Symaddr)
            return a;
        if (f->insns[a].op != vir::Op::Ptradd)
            return NONE;
        a = f->insns[a].a;
    }
    return NONE;
}

/* nothing at positions (lo, hi] may write the w bytes at A, read with alias tag tag (0: any) */
bool bytes_are_unwritten(const State *S, uint32_t lo, uint32_t hi,
                         const Address *A, int64_t w, bool on_paths,
                         uint32_t tag)
{
    const vir::Function *f = S->f;
    uint32_t i = 0, n = S->writer_count;

    while (i < n) { /* the first writer after lo */
        uint32_t m = i + (n - i) / 2;

        if (S->positions[S->writers[m]] <= lo)
            i = m + 1;
        else
            n = m;
    }
    for (n = 0; i < S->writer_count && S->positions[S->writers[i]] <= hi;
         i++, n++) {
        const vir::Insn *in = &f->insns[S->writers[i]];
        Address B;

        if (on_paths &&
            S->path_marks[S->block_of[S->writers[i]]] != S->path_stamp)
            continue; /* (a block no path between the two passes through) */
        if (n == FAR_LOAD_WRITERS_MAX)
            return false;
        if (in->op ==
            vir::Op::Store) { /* (a store into memory malloc just gave) */
            Address W;

            address_decompose(S, in->a, &W);
            uint32_t call = W.base;

            if (!W.slot && is_fresh_allocation(S, &call) &&
                (A->slot || is_older_than_allocations(S, A->base, call)))
                continue;
        }
        if (A->slot) {
            /* a slot's bytes: vir/alias.h decides (a call or a store elsewhere does not reach
               a slot whose address does not escape) */
            if (vir::alias::slot_may_be_written(
                    f, S->escaped, in,
                    vir::alias::SlotRange{.slot = A->base,
                                          .offset = A->off,
                                          .size = static_cast<uint64_t>(w)}))
                return false;
            continue;
        }
        /* (a global is never in the frame: a copy or a fill of a slot, or a store to one, leaves
           it alone) */
        if (!A->slot && f->insns[A->base].op == vir::Op::Symaddr &&
            (in->op == vir::Op::Store || in->op == vir::Op::Memcpy ||
             in->op == vir::Op::Memset)) {
            uint32_t destination = 0;
            int64_t offset = 0;

            if (vir::alias::slot_address(f, S->resolve(in->a), &destination,
                                         &offset))
                continue;
        }
        if (in->op != vir::Op::Store)
            return false;
        /* (a plain store of another alias tag than the bytes' own does not write them) */
        if (!(in->flags & vir::VirInsnFlagVol) &&
            !vir::may_alias(tag, vir::access_tag(in)))
            continue;
        address_decompose(S, in->a, &B);
        /* (two different global objects, whatever the offset into either) */
        if (!A->slot && !B.slot && f->insns[A->base].op == vir::Op::Symaddr) {
            uint32_t root = global_root(S, in->a);

            /* (symbols that name storage of their own: an asm label may make two names one) */
            if (root != NONE && f->insns[root].a != f->insns[A->base].a &&
                S->host && S->host->symbol_owns_storage &&
                S->host->symbol_owns_storage(S->host->host, f->insns[root].a) &&
                S->host->symbol_owns_storage(S->host->host,
                                             f->insns[A->base].a))
                continue;
        }
        auto sw = static_cast<int64_t>(access_bytes(f, in));
        /* (a wider access than the scalar global is not inside it: an int store through a
           pointer leaves a char global alone) */
        if (!A->slot && f->insns[A->base].op == vir::Op::Symaddr && S->host &&
            S->host->symbol_size && B.base != A->base) {
            uint64_t size =
                S->host->symbol_size(S->host->host, f->insns[A->base].a);

            if (size && static_cast<uint64_t>(sw) > size)
                continue;
        }
        if (B.base != A->base || B.slot != A->slot ||
            B.off <= -FAR_LOAD_OFFSET_MAX || B.off >= FAR_LOAD_OFFSET_MAX ||
            !(B.off + sw <= A->off || A->off + w <= B.off))
            return false;
    }
    return true;
}

/* the blocks on a path from block from to block to (from dominates to), marked with a new
   S->path_stamp; false when there are more than a few, and nothing is to be skipped */
bool path_blocks_mark(State *S, uint32_t from, uint32_t to)
{
    constexpr uint32_t limit = 64;
    const vir::Function *f = S->f;
    uint32_t n = 0;

    S->path_stamp++;
    S->path_marks[to] = S->path_stamp;
    S->path_queue[n++] = to;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t b = S->path_queue[i];

        if (b == from)
            continue;
        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t r = f->extra[f->blocks[b].predecessor_first + j];

            if (S->path_marks[r] == S->path_stamp)
                continue;
            if (n == limit)
                return false;
            S->path_marks[r] = S->path_stamp;
            S->path_queue[n++] = r;
        }
    }
    return true;
}

} // namespace

/* positions, writers and loops for far_load_find (the blocks in their order) */
void far_load_init(State *S)
{
    const vir::Function *f = S->f;

    if (f->slot_count) /* (read only for a load of a slot) */
        vir::alias::slots_escaping(f, S->escaped);
    uint32_t n = f->block_count, pos = 0, sp = 0, nl = 0, *stk = S->stack;
    uint32_t *iend = stk + n;

    for (uint32_t b = 0; b < n; b++) {
        uint32_t terminator = vir::block_terminator(f, b);

        for (uint32_t q = S->first[b];; q = S->next[q]) {
            uint32_t x = q;

            if (!q)
                x = terminator;
            if (!x)
                break;
            if (S->resolve(x) == x) {
                S->positions[x] = ++pos;
                if (vir::alias::may_write(f->insns[x].op))
                    S->writers[S->writer_count++] = x;
            }
            if (!q)
                break;
        }
        S->block_end_positions[b] = pos;
        /* the last block a retreating edge comes from */
        iend[b] = NONE;
        for (uint32_t j = 0; j < f->blocks[b].predecessor_count; j++) {
            uint32_t r = f->extra[f->blocks[b].predecessor_first + j];

            if (r >= b && (iend[b] == NONE || r > iend[b]))
                iend[b] = r;
        }
    }
    for (uint32_t i = 0; i < n; i++) {
        while (sp && S->loop_end[stk[sp - 1]] < i)
            sp--;
        if (iend[i] != NONE) {
            if (sp && S->loop_end[stk[sp - 1]] < iend[i]) {
                /* it leaves the open loops it ends after: one loop with each of them */
                for (uint32_t k = sp; k-- > 0 && S->loop_end[stk[k]] < iend[i];)
                    S->loop_end[stk[k]] = iend[i],
                    S->loop_is_merged[stk[k]] = 1;
            } else {
                S->loop_start[nl] = i, S->loop_end[nl] = iend[i];
                S->loop_is_merged[nl] = 0;
                S->loop_parent[nl] = NONE;
                if (sp)
                    S->loop_parent[nl] = stk[sp - 1];
                stk[sp++] = nl++;
            }
        }
        S->loop_innermost[i] = NONE;
        if (sp)
            S->loop_innermost[i] = stk[sp - 1];
    }
}

/* load q of the bytes at A: the table's entry for them, and whether its load (an earlier one in
 * a dominating block) still holds at q */
ValueEntry *far_load_find(State *S, uint32_t q, const Address *A, bool *ok)
{
    const vir::Function *f = S->f;
    const vir::Insn *in = &f->insns[q];
    uint32_t slot = 0;

    if (A->slot)
        slot = 0x100;
    ValueEntry key = {
        .opcode = vir::Op::Load,
        .type = load_key_type(in->type),
        .flags = (in->flags & (3 | vir::VirInsnFlagMs)) | slot,
        .a = A->base,
        .b = static_cast<uint32_t>(static_cast<uint64_t>(A->off)),
        .c = static_cast<uint32_t>(static_cast<uint64_t>(A->off) >> 32),
        .generation = 0,
        .value = 0,
        .far_load = true,
        .source = q};
    ValueEntry *t = value_table_lookup(S, &key);
    uint32_t l1 = t->source, hi = S->positions[q];

    *ok = false;
    if (!t->value) {
        *t = key; /* (the caller sets the value and logs it) */
        return t;
    }
    if (!S->positions[l1] || S->positions[l1] >= S->positions[q] ||
        S->resolve(l1) != l1 ||
        (f->insns[l1].op != vir::Op::Load && f->insns[l1].op != vir::Op::Store))
        return t;
    uint32_t ia = S->block_of[l1];
    for (uint32_t l = S->loop_innermost[S->block_of[q]]; l != NONE;
         l = S->loop_parent[l]) {
        if (S->loop_start[l] <= ia && !S->loop_is_merged[l])
            break; /* it holds l1 too: round it is through l1 again */
        common::keep_max(hi, S->block_end_positions[S->loop_end[l]]);
    }
    /* (a writer between the two in block order that no path from l1 to q passes, a sibling
       branch's, does not count: zlib's send_bits) */
    bool on_paths = path_blocks_mark(S, S->block_of[l1], S->block_of[q]);

    /* (both accesses of one tag: the bytes are an object of that type) */
    uint32_t tag = vir::access_tag(in);

    if (vir::access_tag(&f->insns[l1]) != tag)
        tag = 0;
    *ok = bytes_are_unwritten(S, S->positions[l1], hi, A,
                              static_cast<int64_t>(access_bytes(f, in)),
                              on_paths, tag);
    return t;
}

/* the far table's entry for `flags`' bytes at A: value, written by store q in block b.  An
   entry of a dominating block is shadowed for b's subtree, and b's own is replaced. */
static void far_entry_set(State *S, uint32_t q, uint32_t b, const Address *A,
                          uint32_t flags, uint32_t value)
{
    if (A->slot)
        flags |= 0x100;
    ValueEntry key = {
        .opcode = vir::Op::Load,
        .type = load_key_type(S->f->insns[value].type),
        .flags = flags,
        .a = A->base,
        .b = static_cast<uint32_t>(static_cast<uint64_t>(A->off)),
        .c = static_cast<uint32_t>(static_cast<uint64_t>(A->off) >> 32),
        .generation = 0,
        .value = value,
        .far_load = true,
        .source = q};
    ValueEntry *t = value_table_lookup(S, &key);

    if (!t->value) {
        S->value_add(t);
        *t = key;
    } else if (S->block_of[t->source] == b) {
        *t = key; /* (b's own entry: it goes when b's subtree is left) */
    } else {
        *S->value_shadow() =
            key; /* (an outer block's: back when b's is left) */
    }
}

/* store q (in block b) of a whole value: the far table's entry for its bytes is the value it
   wrote, for the loads it dominates (far_load_find checks what lies between).  A store of the
   low bytes of a constant is two entries, the constant as a zero- and as a sign-extending load
   reads it (char c = 65; later loads of c). */
void far_store_note(State *S, uint32_t q, uint32_t b)
{
    const vir::Insn *in = &S->f->insns[q];
    uint32_t value = S->resolve(in->b);
    vir::Type vt = S->f->insns[value].type;
    uint32_t width = VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    int64_t k = 0;
    Address A = {};

    if (!S->positions[q] || (in->flags & vir::VirInsnFlagVol) ||
        vir::type_is_vector(vt) || !vir::type_size(vt))
        return;
    bool narrow = (vt == vir::Type::I32 || vt == vir::Type::I64) && width < 3 &&
                  1u << width < vir::type_size(vt) &&
                  value_integer_constant(S, value, &k);

    if (1u << width != vir::type_size(vt) && !narrow)
        return;
    address_decompose(S, in->a, &A);
    if (A.off <= -FAR_LOAD_OFFSET_MAX || A.off >= FAR_LOAD_OFFSET_MAX)
        return;
    if (!narrow) {
        far_entry_set(S, q, b, &A, width, value);
        return;
    }
    unsigned bits = 8u << width;
    uint64_t low = static_cast<uint64_t>(k) & ((1ull << bits) - 1);
    auto signed_low = static_cast<int64_t>(low);

    if (low >> (bits - 1))
        signed_low -= static_cast<int64_t>(1ull << bits);
    far_entry_set(S, q, b, &A, width,
                  constant_integer(S, vt, static_cast<int64_t>(low)));
    far_entry_set(S, q, b, &A, width | vir::VirInsnFlagMs,
                  constant_integer(S, vt, signed_low));
}

} // namespace vir::simplify
