/*
 * slot-promotion (doc/PLAN-vir-passes.md P5, the first piece of the memory pass; the port of
 * codegen/vir/slot-promotion.cpp's virbuild_slots_promote as the pipeline's promote-again row):
 * a frame slot that does not escape, read and written only as fields (offset, size) that do not
 * overlap, becomes values: each field's loads read the value last stored to it, through block
 * parameters where paths join, and its stores and zero memsets go.
 *
 * First the copies into and out of slots are divided into loads and stores of fields (slot-promotion/copies.cpp); then
 * the fields are found, and which accesses that overlap are one (slot-promotion/fields.cpp).
 *
 * What rules a slot out (vir/alias.h has the access and escape rules): its address escapes
 * (anything but the address of a load, a store or a zero memset).
 *
 * What rules one field out, which stays in memory while the slot's others become values (the
 * engaged flag of a std::optional whose payload shares its first byte with the empty member; a
 * memset that such a field needs stays, and is the others' zero too):
 *   - a volatile access; two accesses that overlap without being the same field; a memset that
 *     covers a field in part;
 *   - stores of different types (a pointer and an i64 are one i64 field), a load that needs more
 *     than one conversion of the stored value, a vector field never written;
 *   - a field that needs a parameter at a landing pad (it takes none, 8.8) or at a block an
 *     indirect branch or asm goto reaches.  One with the same value at each invoke of the pad
 *     needs none: a cleanup's record of the object it destroys.
 *
 * SSA construction: per field, the blocks where it is live on entry (a backward walk from the
 * loads that come before any store in their block, and from the stores of a part whose block does
 * not write the other parts before it reads the field), then parameters at the iterated dominance
 * frontier of its stores, pruned to those live blocks; then every block is rebuilt in dominator
 * preorder, a load reading the field's value at that point: its block's own last store, its
 * parameter, else the value at the end of its immediate dominator.  A field read before any
 * store is 0 (the pre-IR's undefined value).  A predecessor that ends in a br passes the
 * arguments; one that ends in a brif, switch or invoke goes through a new edge block (C4).
 *
 * The slots stay in f->slot, unused: the compiler's row drops them (codegen/vir/pass-table.cpp).
 */
#include "common/vector.h"
#include <algorithm>
#include <array>
#include <bit>
#include "halves.h"
#include "port/reserve.h"
#include "slot-promotion/internal.h"

namespace vir::slot_promotion
{

namespace
{

template <typename T> void reserve(T *&p, uint64_t n, const char *what)
{
    if (!p)
        p = static_cast<T *>(
            port::vreserve(static_cast<size_t>(n) * sizeof(T), what));
}

void state_reserve()
{
    reserve(state.field_of, vir::MAX_INS, "vir: promote");
    reserve(state.block_of, vir::MAX_INS, "vir: promote");
    reserve(state.slot_first, vir::MAX_SLOT, "vir: promote");
    reserve(state.bad, vir::MAX_SLOT, "vir: promote");
    reserve(state.fields, PROMOTE_FIELDS, "vir: promote");
    reserve(state.memsets, PROMOTE_FIELDS, "vir: promote");
    reserve(state.by_place, PROMOTE_FIELDS, "vir: promote");
    reserve(state.access_first, PROMOTE_FIELDS + 1, "vir: promote");
    reserve(state.accesses, vir::MAX_INS, "vir: promote");
    reserve(state.frontier_first, vir::MAX_BLK + 1, "vir: promote");
    reserve(state.frontier, PROMOTE_POOL, "vir: promote");
    reserve(state.live, vir::MAX_BLK, "vir: promote");
    reserve(state.defined, vir::MAX_BLK, "vir: promote");
    reserve(state.placed, vir::MAX_BLK, "vir: promote");
    reserve(state.has_parameter, vir::MAX_BLK, "vir: promote");
    reserve(state.work, vir::MAX_BLK, "vir: promote");
    reserve(state.entry_live, PROMOTE_FIELDS, "vir: promote");
    reserve(state.phi_first, vir::MAX_BLK + 1, "vir: promote");
    reserve(state.phi_count, vir::MAX_BLK, "vir: promote");
    reserve(state.phis, PROMOTE_POOL, "vir: promote");
    reserve(state.phis_sorted, PROMOTE_POOL, "vir: promote");
    reserve(state.end_first, vir::MAX_BLK, "vir: promote");
    reserve(state.end_count, vir::MAX_BLK, "vir: promote");
    reserve(state.ends, PROMOTE_POOL, "vir: promote");
    reserve(state.order, vir::MAX_BLK, "vir: promote");
    reserve(state.current, PROMOTE_FIELDS, "vir: promote");
    reserve(state.current_set, PROMOTE_FIELDS, "vir: promote");
    reserve(state.zero, PROMOTE_FIELDS, "vir: promote");
    reserve(state.terminator, vir::MAX_BLK, "vir: promote");
    reserve(state.touched, PROMOTE_FIELDS, "vir: promote");
    reserve(state.slot_variable, vir::MAX_SLOT, "vir: promote");
    reserve(state.slot_bind_block, vir::MAX_SLOT, "vir: promote");
    reserve(state.slot_bind_before, vir::MAX_SLOT, "vir: promote");
    reserve(state.bound, vir::MAX_SLOT, "vir: promote");
}

/* the bits below access i in its field g (its byte offset in it, times 8) */
uint32_t inner_shift(const vir::Function *f, uint32_t i, const Field &g)
{
    vir::alias::SlotRange r{};

    if (!vir::alias::slot_access(f, &f->insns[i], &r))
        return 0;
    return static_cast<uint32_t>(8 * (r.offset - g.range.offset));
}

/* a shift of v (of type t) by bits, before instruction i */
uint32_t shift_insert(vir::Editor &ed, vir::Op op, vir::Type t, uint32_t v,
                      uint32_t bits, uint32_t i)
{
    uint32_t amount = ed.insert(
        vir::Insn{.op = vir::Op::Iconst, .type = t, .b = bits, .c = 0}, i);

    return ed.insert(vir::Insn{.op = op, .type = t, .a = v, .b = amount}, i);
}

/* store i is narrower than its field g: it reads the field's value to merge into it */
bool store_merges(const vir::Function *f, uint32_t i, const Field &g)
{
    return (g.mixed || g.by_lanes) && f->insns[i].op == vir::Op::Store &&
           vir::alias::access_bytes(f, &f->insns[i]) < g.range.size;
}

/* v as a value of this type, before instruction i */
uint32_t cast_insert(vir::Editor &ed, vir::Type type, uint32_t v, uint32_t i)
{
    if (ed.f->insns[v].type == type)
        return v;
    return ed.insert(vir::Insn{.op = vir::Op::Bitcast, .type = type, .a = v},
                     i);
}

/* the 16-byte vector whose lanes are of this type; Void: none */
vir::Type vector_of_lanes(vir::Type lane)
{
    switch (lane) {
    case vir::Type::F32:
        return vir::Type::F32x4;
    case vir::Type::F64:
        return vir::Type::F64x2;
    case vir::Type::I64:
        return vir::Type::I64x2;
    default:
        return vir::Type::Void;
    }
}

/* each block's dominance frontier (Cytron et al., by walking up from each join's predecessors);
   false if the pool is too small */
bool frontiers_build(const vir::Function *f)
{
    const vir::Block *k = vir::snapshot::blocks;
    uint32_t n = 0;

    /* count, then fill: two walks */
    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t b = 0; b <= f->block_count; b++)
            if (!pass)
                state.frontier_first[b] = 0;
        for (uint32_t j = 0; j < f->block_count; j++) {
            if (k[j].predecessor_count < 2)
                continue;
            for (uint32_t i = 0; i < k[j].predecessor_count; i++) {
                uint32_t r = vir::snapshot::predecessor(f, j, i);

                while (r != k[j].immediate_dominator && r != vir::BLOCK_NONE) {
                    if (!pass) {
                        state.frontier_first[r + 1]++;
                    } else {
                        state.frontier[state.work[r]++] = j;
                    }
                    if (r == 0)
                        break;
                    r = k[r].immediate_dominator;
                }
            }
        }
        if (!pass) {
            for (uint32_t b = 0; b < f->block_count; b++)
                state.frontier_first[b + 1] += state.frontier_first[b];
            n = state.frontier_first[f->block_count];
            if (n > PROMOTE_POOL)
                return false;
            for (uint32_t b = 0; b < f->block_count; b++)
                state.work[b] = state.frontier_first[b];
        }
    }
    return true;
}

/* whether block t may take a new parameter: not a pad, not an indirect target, every
   predecessor's terminator one an edge block can stand in */
bool parameter_possible(const vir::Function *f, uint32_t t)
{
    const vir::Block *k = &vir::snapshot::blocks[t];

    if (k->flags & (vir::VirBlockFlagLpad | vir::VirBlockFlagAddr) || t == 0)
        return false;
    for (uint32_t i = 0; i < k->predecessor_count; i++) {
        uint32_t x =
            vir::snapshot::terminator(f, vir::snapshot::predecessor(f, t, i));
        vir::Op op = f->insns[x].op;

        if (op != vir::Op::Br && op != vir::Op::Brif && op != vir::Op::Switch &&
            op != vir::Op::Invoke)
            return false;
    }
    return true;
}

/* whether the block of access a (into state.accesses) needs field g's value from before a: a load comes, or the block
   ends, before its stores from a on have written every byte.  A vector written lane by lane, as a macro's own variable
   is, does not; else each such variable of a loop's body would be a parameter of the loop */
bool value_needed(const vir::Function *f, uint32_t g, uint32_t a)
{
    const Field &field = state.fields[g];
    const uint32_t b = state.block_of[state.accesses[a]];
    const uint64_t size = field.range.size;
    uint64_t written = 0;

    for (; a < state.access_first[g + 1]; a++) {
        const uint32_t i = state.accesses[a];

        if (state.block_of[i] != b || f->insns[i].op == vir::Op::Load)
            return true;
        if (!store_merges(f, i, field))
            return false;
        if (size > 64)
            continue;
        const uint32_t bytes = vir::alias::access_bytes(f, &f->insns[i]);
        written |= ((uint64_t{1} << bytes) - 1)
                   << (inner_shift(f, i, field) / 8);
        if (written == ~uint64_t{0} >> (64 - size))
            return false;
    }
    return true;
}

/* field g's parameters into phis (count *np); false (and the field ruled out) when one is not
   possible */
bool parameters_place(const vir::Function *f, uint32_t g, uint32_t *np)
{
    const vir::Block *k = vir::snapshot::blocks;
    uint32_t mark = g + 1, n = 0, start = *np;
    bool zero_read =
        false; /* by a store into a value its block does not need (value_before) */

    /* blocks that write it; live on entry where a load comes before any write */
    for (uint32_t a = state.access_first[g]; a < state.access_first[g + 1];
         a++) {
        uint32_t i = state.accesses[a], b = state.block_of[i];

        if (state.defined[b] != mark) {
            /* (also behind a load, which makes the block live: what the store merges into is asked of it alone) */
            if (!value_needed(f, g, a))
                zero_read |= store_merges(f, i, state.fields[g]);
            else if (state.live[b] != mark) {
                state.live[b] = mark;
                state.work[n++] = b;
            }
        }
        if (f->insns[i].op != vir::Op::Load)
            state.defined[b] = mark;
    }
    while (n) {
        uint32_t b = state.work[--n];

        for (uint32_t i = 0; i < k[b].predecessor_count; i++) {
            uint32_t p = vir::snapshot::predecessor(f, b, i);

            if (state.defined[p] != mark && state.live[p] != mark) {
                state.live[p] = mark;
                state.work[n++] = p;
            }
        }
    }
    state.entry_live[g] = zero_read || state.live[0] == mark;
    /* the iterated frontier of the writes, where it is live */
    for (uint32_t a = state.access_first[g]; a < state.access_first[g + 1];
         a++) {
        uint32_t b = state.block_of[state.accesses[a]];

        if (f->insns[state.accesses[a]].op != vir::Op::Load &&
            state.placed[b] != mark) {
            state.placed[b] = mark; /* (as a worklist mark: a writer) */
            state.work[n++] = b;
        }
    }
    while (n) {
        uint32_t b = state.work[--n];

        for (uint32_t j = state.frontier_first[b];
             j < state.frontier_first[b + 1]; j++) {
            uint32_t d = state.frontier[j];

            if (state.has_parameter[d] == mark || state.live[d] != mark)
                continue;
            if (!parameter_possible(f, d) || *np == PROMOTE_POOL) {
                field_keep(g);
                *np = start;
                return false;
            }
            state.has_parameter[d] = mark;
            state.phis[(*np)++] = FieldValue{.field = g, .value = d};
            if (state.placed[d] != mark) {
                state.placed[d] = mark;
                state.work[n++] = d;
            }
        }
    }
    return true;
}

bool field_promoted(uint32_t g)
{
    return !state.fields[g].stays && !state.bad[state.fields[g].range.slot];
}

/* the accesses that field_of says fo of, not a memset, are values */
bool access_promoted(uint32_t fo)
{
    const Field &g = state.fields[(fo & ~PROMOTE_SPREAD) - 1];

    if (!(fo & PROMOTE_SPREAD))
        return field_promoted(fo - 1);
    for (uint32_t j = state.slot_first[g.range.slot]; j;
         j = state.fields[j - 1].next)
        if (state.fields[j - 1].group == g.group)
            return field_promoted(j - 1);
    return false;
}

/* memset m is still there afterwards: a field that stays in memory needs its bytes */
bool memset_stays(uint32_t m)
{
    const vir::alias::SlotRange &r = state.memsets[m].range;

    if (state.bad[r.slot])
        return true;
    for (uint32_t j = state.slot_first[r.slot]; j; j = state.fields[j - 1].next)
        if (state.fields[j - 1].stays &&
            vir::alias::overlap(r, state.fields[j - 1].range))
            return true;
    return false;
}

/* a zero of type ty (a vector: a splat, not a constant), at the location of at */
uint32_t zero_make(vir::Editor &ed, vir::Type ty, uint32_t at)
{
    if (!vir::type_is_vector(ty)) {
        vir::Op op = vir::Op::Iconst;
        if (ty == vir::Type::F32 || ty == vir::Type::F64)
            op = vir::Op::Fconst;
        return ed.insert(vir::Insn{.op = op, .type = ty}, at);
    }
    if (vir::type_size(ty) > 16) /* (a wide one is not bitcast: its own) */
        return ed.insert(
            vir::Insn{.op = vir::Op::Vsplat,
                      .type = ty,
                      .a = ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                               .type = vir::Type::I64},
                                     at)},
            at);
    uint32_t zero =
        ed.insert(vir::Insn{.op = vir::Op::Vsplat,
                            .type = vir::Type::I32x4,
                            .a = ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                                     .type = vir::Type::I32},
                                           at)},
                  at);
    if (ty == vir::Type::I32x4)
        return zero;
    return ed.insert(vir::Insn{.op = vir::Op::Bitcast, .type = ty, .a = zero},
                     at);
}

/* field g's parameter at block b, or vir::BLOCK_NONE */
uint32_t parameter_of(uint32_t b, uint32_t g)
{
    for (uint32_t j = state.phi_first[b];
         j < state.phi_first[b] + state.phi_count[b]; j++)
        if (state.phis_sorted[j].field == g)
            return state.phis_sorted[j].value;
    return vir::BLOCK_NONE;
}

/* field g's value at the end of block b (b rebuilt already) */
uint32_t value_at_end(uint32_t b, uint32_t g)
{
    const vir::Block *k = vir::snapshot::blocks;

    for (;;) {
        for (uint32_t j = state.end_first[b];
             j < state.end_first[b] + state.end_count[b]; j++)
            if (state.ends[j].field == g)
                return state.ends[j].value;
        uint32_t p = parameter_of(b, g);
        if (p != vir::BLOCK_NONE)
            return p;
        if (b == 0)
            return state.zero[g];
        b = k[b].immediate_dominator;
    }
}

/* field g's value on entry to block b */
uint32_t value_at_entry(uint32_t b, uint32_t g)
{
    uint32_t p = parameter_of(b, g);

    if (p != vir::BLOCK_NONE)
        return p;
    if (b == 0)
        return state.zero[g];
    return value_at_end(vir::snapshot::blocks[b].immediate_dominator, g);
}

/* what store i, the first access of field g in block b, merges into: 0 when the block writes the rest too */
uint32_t value_before(const vir::Function *f, uint32_t b, uint32_t g,
                      uint32_t i)
{
    const uint32_t *first = state.accesses + state.access_first[g],
                   *last = state.accesses + state.access_first[g + 1];
    const auto a = static_cast<uint32_t>(std::lower_bound(first, last, i) -
                                         state.accesses);

    if (value_needed(f, g, a))
        return value_at_entry(b, g);
    return state.zero[g];
}

/* the value stored by store i, converted to field g's type; a store narrower than its mixed
   field merges into old, the field's value before it */
uint32_t stored_value(vir::Editor &ed, const vir::Function *f, uint32_t i,
                      const Field &g, uint32_t old)
{
    uint32_t v = f->insns[i].b;
    vir::Type from = f->insns[v].type;
    vir::Op op = vir::Op::Nop;

    if (store_merges(f, i, g) && g.by_lanes) {
        const vir::Type lanes = vector_of_lanes(from);
        old = cast_insert(ed, lanes, old, i);
        v = ed.insert(
            vir::Insn{.op = vir::Op::Vinsert,
                      .type = lanes,
                      .a = old,
                      .b = ed.resolve(v),
                      .c = inner_shift(f, i, g) / (8 * vir::type_size(from))},
            i);
        return cast_insert(ed, g.type, v, i);
    }

    if (g.mixed && from == vir::Type::F32) {
        v = cast_insert(ed, vir::Type::I32, ed.resolve(v), i);
        from = vir::Type::I32;
    }
    if (g.type == vir::Type::Ptr && from == vir::Type::I64)
        return ed.insert(
            vir::Insn{.op = vir::Op::Iconst, .type = vir::Type::Ptr}, i);
    if (g.type == vir::Type::I64 && from == vir::Type::Ptr)
        op = vir::Op::P2i;
    else if (g.type == vir::Type::I32 && from == vir::Type::I64)
        op = vir::Op::Trunc;
    else if ((vir::type_is_vector(g.type) && g.type != from) ||
             (g.type == vir::Type::F64 && from == vir::Type::I64) ||
             (g.type == vir::Type::I64 && from == vir::Type::F64))
        op = vir::Op::
            Bitcast; /* (a double kept as its bits, as a copy of a complex does) */
    if (op != vir::Op::Nop) {
        v = ed.insert(vir::Insn{.op = op, .type = g.type, .a = v}, i);
        from = g.type;
    }
    uint32_t bytes = vir::alias::access_bytes(f, &f->insns[i]), log2 = 0;
    if (!g.mixed || bytes >= g.range.size)
        return v;
    while ((1u << log2) < bytes)
        log2++;
    if (from == vir::Type::I64)
        v = ed.insert(
            vir::Insn{.op = vir::Op::Trunc, .type = vir::Type::I32, .a = v}, i);
    uint32_t shift = inner_shift(f, i, g);
    uint64_t mask = ((uint64_t{1} << (8 * bytes)) - 1) << shift;
    uint64_t keep = ~mask;
    if (g.type == vir::Type::I32)
        keep = static_cast<uint32_t>(keep);
    uint32_t x = ed.insert(vir::Insn{.op = vir::Op::Ext,
                                     .type = g.type,
                                     .flags = static_cast<uint16_t>(log2),
                                     .a = v},
                           i);
    if (shift)
        x = shift_insert(ed, vir::Op::Shl, g.type, x, shift, i);
    uint32_t constant =
        ed.insert(vir::Insn{.op = vir::Op::Iconst,
                            .type = g.type,
                            .b = static_cast<uint32_t>(keep),
                            .c = static_cast<uint32_t>(keep >> 32)},
                  i);
    uint32_t a = ed.insert(
        vir::Insn{.op = vir::Op::And, .type = g.type, .a = old, .b = constant},
        i);
    return ed.insert(
        vir::Insn{.op = vir::Op::Or, .type = g.type, .a = a, .b = x}, i);
}

/* the i32 that has the bytes from `offset` on of integer v, which is wider than they are; what is above them is left */
uint32_t integer_part(vir::Editor &ed, uint32_t v, int64_t offset, uint32_t at)
{
    const vir::Insn in = ed.f->insns[v];
    const auto shift = static_cast<uint32_t>(8 * offset);

    if (in.op == vir::Op::Iconst) {
        const uint64_t bits = (uint64_t{in.c} << 32 | in.b) >> shift;
        return ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                   .type = vir::Type::I32,
                                   .b = static_cast<uint32_t>(bits)},
                         at);
    }
    if (shift)
        v = shift_insert(ed, vir::Op::Lshr, in.type, v, shift, at);
    if (in.type == vir::Type::I32)
        return v;
    return ed.insert(
        vir::Insn{.op = vir::Op::Trunc, .type = vir::Type::I32, .a = v}, at);
}

/* block b rebuilt: its parameters, then its instructions with the promoted accesses replaced */
/* the variable (+1) a value of slot s stored at original instruction q of block b (q 0: at the
   block's top) belongs to, 0 none */
uint32_t slot_variable_at(vir::Function *f, uint32_t s, uint32_t b, uint32_t q)
{
    if (!state.slot_variable[s])
        return 0;
    uint32_t bound = state.slot_bind_block[s];

    if (b == bound) {
        if (q < state.slot_bind_before[s])
            return 0;
    } else if (!vir::block_dominates(f, bound, b)) {
        return 0;
    }
    return state.slot_variable[s];
}

/* whether block_rebuild leaves nothing in the block for instruction x: a record after it
   comes to the same place as one before it */
bool rebuilds_to_nothing(const vir::Function *f, uint32_t x)
{
    uint32_t fo = state.field_of[x];

    if (!fo)
        return false;
    if (fo & PROMOTE_MEMSET) {
        const vir::alias::SlotRange &r =
            state.memsets[fo & ~PROMOTE_MEMSET].range;

        if (memset_stays(fo & ~PROMOTE_MEMSET))
            return false;
        for (uint32_t j = state.slot_first[r.slot]; j;
             j = state.fields[j - 1].next)
            if (vir::alias::covers(r, state.fields[j - 1].range) &&
                vir::type_is_vector(state.fields[j - 1].type))
                return false; /* (its zero is instructions: zero_make) */
        return true;
    }
    if (!access_promoted(fo) || (fo & PROMOTE_SPREAD))
        return false;
    const Field &g = state.fields[fo - 1];
    const vir::Insn &in = f->insns[x];

    if (g.by_parts && (vir::alias::access_bytes(f, &in) < g.range.size ||
                       (in.op == vir::Op::Load && in.type != g.type)))
        return false;
    if (in.op == vir::Op::Store) {
        /* (else a conversion, or a merge into the field: stored_value) */
        return f->insns[in.b].type == g.type &&
               (!g.mixed || vir::alias::access_bytes(f, &in) >= g.range.size);
    }
    /* (a mixed field's load: a shift, a truncation, then the conversion) */
    if ((g.mixed && inner_shift(f, x, g)) || load_carrier(g, &in) != g.type)
        return false;
    vir::Op op = vir::Op::Nop;

    load_conversion(g.type, in.type, in.flags, &op);
    return op == vir::Op::Nop;
}

/* whether block_rebuild copies instruction x */
bool rebuild_copies(uint32_t x)
{
    uint32_t fo = state.field_of[x];

    if (!fo)
        return true;
    if (fo & PROMOTE_MEMSET)
        return memset_stays(fo & ~PROMOTE_MEMSET);
    return !access_promoted(fo);
}

/* what follows a removed store: the first instruction copied, and the first that leaves
   anything (a copy or inserted instructions) */
struct Following {
    uint32_t copied, emitting;
};

/* whether a record of variable the block already has comes to the same place as one added for
   the store at i, or before it: the later assignment is the one to keep.  The editor puts a
   record before a removed instruction after the last copy, ahead of what is inserted since;
   one before a copy stays with it */
bool record_superseded(const vir::Editor &ed, const vir::Function *f,
                       uint32_t variable, uint32_t i, uint32_t end,
                       Following *next)
{
    const vir::DebugValue *first = f->debug_values,
                          *last = first + ed.old_debug_value_count;
    const vir::DebugValue *r = std::upper_bound(
        first, last, i,
        [](uint32_t q, const vir::DebugValue &d) { return q < d.before; });

    if (r == last)
        return false;
    if (next->copied <= i)
        for (next->copied = i + 1;
             next->copied < end && !rebuild_copies(next->copied);)
            ++next->copied;
    if (next->emitting <= i)
        for (next->emitting = i + 1;
             next->emitting < end && rebuilds_to_nothing(f, next->emitting);)
            ++next->emitting;
    for (; r != last && r->before <= next->copied && r->before < end; r++)
        if (r->variable == variable &&
            (r->before < next->copied || next->emitting == next->copied))
            return true;
    return false;
}

/* the fields as they are at instruction i of block b */
struct Reader {
    vir::Editor &ed;
    const vir::Function *f;
    uint32_t block, at;

    uint32_t current(uint32_t g) const
    {
        if (state.current_set[g] == block + 1)
            return ed.resolve(state.current[g]);
        return ed.resolve(value_at_entry(block, g));
    }
    /* the field that has these bytes, g the first to ask; UINT32_MAX: several have */
    static uint32_t field_with(const vir::alias::SlotRange &range)
    {
        for (uint32_t j = state.slot_first[range.slot]; j;
             j = state.fields[j - 1].next)
            if (vir::alias::covers(state.fields[j - 1].range, range))
                return j - 1;
        return UINT32_MAX;
    }
    static bool is_written(const vir::alias::SlotRange &range)
    {
        for (uint32_t j = state.slot_first[range.slot]; j;
             j = state.fields[j - 1].next)
            if (state.fields[j - 1].written &&
                vir::alias::overlap(state.fields[j - 1].range, range))
                return true;
        return false;
    }
    /* four integers as the lanes of a vector; 0: the bytes are no four integers */
    uint32_t integers(const vir::alias::SlotRange &range) const
    {
        std::array<uint32_t, 4> lane = {};
        for (uint32_t k = 0; k < 4; k++) {
            const uint32_t g = field_with({.slot = range.slot,
                                           .offset = range.offset + 4 * k,
                                           .size = 4});
            if (g == UINT32_MAX || state.fields[g].type != vir::Type::I32)
                return 0;
            lane[k] = current(g);
        }
        const vir::HalfBuilder make = {.ed = &ed, .at = at};
        uint32_t v =
            make.insn(vir::Op::Vsplat, vir::Type::I32x4, lane[0], 0, 0);
        for (uint32_t k = 1; k < 4; k++)
            if (lane[k] != lane[0])
                v = make.insn(vir::Op::Vinsert, vir::Type::I32x4, v, lane[k],
                              k);
        return v;
    }
    /* the bytes as a value of this type: a field, a part of one, or two halves joined */
    uint32_t value(const vir::alias::SlotRange &range, vir::Type type) const
    {
        const vir::HalfBuilder make = {.ed = &ed, .at = at};
        const uint32_t g = field_with(range);

        if (g != UINT32_MAX) {
            const uint32_t v = current(g);
            if (state.fields[g].range.size == range.size)
                return make.as(v, type);
            return make.part(v, type,
                             range.offset - state.fields[g].range.offset);
        }
        if (range.size == 16)
            if (const uint32_t v = integers(range))
                return make.as(v, type);
        std::array<uint32_t, 2> halves = {};
        for (uint32_t h = 0; h < 2; h++) {
            vir::alias::SlotRange half = range;
            half.size /= 2;
            if (h)
                half.offset += static_cast<int64_t>(half.size);
            /* (bytes that nothing writes: the other half again brings no slow numbers) */
            if (h && range.size <= 16 && !is_written(half)) {
                halves[1] = halves[0];
                break;
            }
            vir::Type t = vir::Type::F32;
            if (half.size == 32)
                t = vir::Type::I64x4;
            else if (half.size == 16)
                t = vir::Type::I64x2;
            else if (half.size == 8)
                t = vir::Type::F64;
            const uint32_t from = field_with(half);
            if (from != UINT32_MAX &&
                state.fields[from].range.size == half.size)
                t = state.fields[from].type;
            halves[h] = ed.resolve(value(half, t));
        }
        if (range.size > 16)
            return make.vector_joined(halves[0], halves[1], type);
        if (range.size == 16)
            return make.vector_pair(halves[0], halves[1], type);
        return make.pair(halves[0], halves[1], type);
    }
    /* the integer load `in` made of its pieces, shifted to their places; those that nothing
       writes are padding, and 0 */
    uint32_t integer(const vir::Insn &in,
                     const vir::alias::SlotRange &range) const
    {
        const vir::HalfBuilder make = {.ed = &ed, .at = at};
        const auto width = static_cast<uint16_t>(std::countr_zero(range.size));
        vir::Type whole = vir::Type::I32;
        uint32_t sum = 0, size = 0;

        if (range.size == 8)
            whole = vir::Type::I64;
        for (uint32_t i = 0; i < range.size; i += size) {
            const uint32_t g = field_with(
                {.slot = range.slot, .offset = range.offset + i, .size = 1});
            size = static_cast<uint32_t>(state.fields[g].range.size);
            if (!state.fields[g].written)
                continue;
            uint32_t v = current(g);
            if (state.fields[g].type == vir::Type::F32)
                v = make.as(v, vir::Type::I32);
            v = ed.insert(
                {.op = vir::Op::Ext,
                 .type = whole,
                 .flags = static_cast<uint16_t>(std::countr_zero(size)),
                 .a = v},
                at);
            if (i)
                v = shift_insert(ed, vir::Op::Shl, whole, v, 8 * i, at);
            if (sum)
                v = make.insn(vir::Op::Or, whole, sum, v, 0);
            sum = v;
        }
        if (!sum)
            sum = make.insn(vir::Op::Iconst, whole, 0, 0, 0);
        vir::Op op = vir::Op::Nop;
        load_conversion(whole, in.type, in.flags, &op);
        if (op == vir::Op::Nop)
            return sum;
        uint16_t flags = 0;
        if (op == vir::Op::Ext)
            flags =
                static_cast<uint16_t>(width | (in.flags & vir::VirInsnFlagMs));
        return ed.insert({.op = op, .type = in.type, .flags = flags, .a = sum},
                         at);
    }
    /* load `in` of a byte or two: out of the 4 bytes that have them */
    uint32_t narrow(const vir::Insn &in,
                    const vir::alias::SlotRange &range) const
    {
        const uint32_t g = field_with(range);
        vir::alias::SlotRange word = range;
        const int64_t inside =
            (range.offset - state.fields[g].range.offset) & 3;
        word.offset -= inside;
        word.size = 4;
        uint32_t v = value(word, vir::Type::I32);
        if (inside)
            v = shift_insert(ed, vir::Op::Lshr, vir::Type::I32, v,
                             static_cast<uint32_t>(8 * inside), at);
        return ed.insert({.op = vir::Op::Ext,
                          .type = in.type,
                          .flags = static_cast<uint16_t>(
                              in.flags & (3 | vir::VirInsnFlagMs)),
                          .a = v},
                         at);
    }
    /* what load `in` of these bytes gives */
    uint32_t load(const vir::Insn &in, const vir::alias::SlotRange &range) const
    {
        const uint32_t first =
            field_with({.slot = range.slot, .offset = range.offset, .size = 1});

        if (first != UINT32_MAX && state.fields[first].integers)
            return integer(in, range);
        if (range.size < 4)
            return narrow(in, range);
        if (range.size != 4 || in.type != vir::Type::I64)
            return value(range, in.type);
        return ed.insert({.op = vir::Op::Ext,
                          .type = in.type,
                          .flags = static_cast<uint16_t>(
                              in.flags & (3 | vir::VirInsnFlagMs)),
                          .a = value(range, vir::Type::I32)},
                         at);
    }
};

void block_rebuild(vir::Editor &ed, vir::Function *f, uint32_t b, uint32_t nf,
                   bool entry, uint32_t *ne)
{
    const vir::Block *k = &vir::snapshot::blocks[b];
    uint32_t i = k->first, end = k->first + k->insn_count,
             term = vir::snapshot::terminator(f, b), nt = 0;
    Following next_kept = {};

    ed.block_restart(b);
    for (; i < end && i < k->first + k->parameter_count; i++)
        ed.copy(i);
    for (uint32_t j = state.phi_first[b];
         j < state.phi_first[b] + state.phi_count[b]; j++)
        state.phis_sorted[j].value = ed.insert(
            vir::Insn{.op = vir::Op::Bparam,
                      .type = state.fields[state.phis_sorted[j].field].type},
            k->first);
    /* (D5b: a variable's parameter is its value from the block's top) */
    for (uint32_t j = state.phi_first[b];
         j < state.phi_first[b] + state.phi_count[b]; j++) {
        uint32_t s = state.fields[state.phis_sorted[j].field].range.slot;

        if (uint32_t variable = slot_variable_at(f, s, b, 0))
            ed.debug_value_add(variable - 1, state.phis_sorted[j].value);
    }
    if (entry) {
        for (; i < end && f->insns[i].op == vir::Op::Param; i++)
            ed.copy(i);
        for (uint32_t g = 0; g < nf; g++)
            if (field_promoted(g) && state.entry_live[g])
                state.zero[g] = zero_make(ed, state.fields[g].type, k->first);
    }
    uint32_t *next = std::lower_bound(
        state.bound, state.bound + state.bound_count,
        k->first + k->parameter_count,
        [](uint32_t s, uint32_t q) { return state.slot_bind_before[s] < q; });

    for (; i < end; i++) {
        uint32_t fo = state.field_of[i];

        /* (the memory record here: the variable takes what the block stored in the slot) */
        for (; next != state.bound + state.bound_count &&
               state.slot_bind_before[*next] <= i;
             next++) {
            uint32_t g = state.slot_first[*next] - 1;

            if (state.current_set[g] == b + 1)
                ed.debug_value_add(state.slot_variable[*next] - 1,
                                   state.current[g]);
        }

        if (!fo ||
            ((fo & PROMOTE_MEMSET) && memset_stays(fo & ~PROMOTE_MEMSET)) ||
            (!(fo & PROMOTE_MEMSET) && !access_promoted(fo))) {
            uint32_t c = ed.copy(i);
            if (i == term)
                state.terminator[b] = c;
            /* (a memset that stays is still the zero of the fields that do not) */
            if (!(fo & PROMOTE_MEMSET) ||
                state.bad[state.memsets[fo & ~PROMOTE_MEMSET].range.slot])
                continue;
        }
        if (fo & PROMOTE_MEMSET) {
            const vir::alias::SlotRange &r =
                state.memsets[fo & ~PROMOTE_MEMSET].range;

            for (uint32_t j = state.slot_first[r.slot]; j;
                 j = state.fields[j - 1].next)
                if (field_promoted(j - 1) &&
                    vir::alias::covers(r, state.fields[j - 1].range)) {
                    if (state.current_set[j - 1] != b + 1)
                        state.touched[nt++] = j - 1;
                    state.current_set[j - 1] = b + 1;
                    state.current[j - 1] =
                        zero_make(ed, state.fields[j - 1].type, i);
                    if (uint32_t variable = slot_variable_at(f, r.slot, b, i))
                        if (!record_superseded(ed, f, variable - 1, i, end,
                                               &next_kept))
                            ed.debug_value_add(variable - 1,
                                               state.current[j - 1]);
                }
            continue;
        }
        const vir::Insn in = f->insns[i];
        const Reader reader = {.ed = ed, .f = f, .block = b, .at = i};
        if (fo & PROMOTE_SPREAD) {
            const vir::alias::SlotRange range =
                state.fields[(fo & ~PROMOTE_SPREAD) - 1].range;
            if (in.op == vir::Op::Load) {
                ed.replace(i, reader.load(in, range));
                continue;
            }
            const vir::HalfBuilder make = {.ed = &ed, .at = i};
            for (uint32_t j = state.slot_first[range.slot]; j;
                 j = state.fields[j - 1].next) {
                const Field &piece = state.fields[j - 1];
                if (!vir::alias::covers(range, piece.range))
                    continue;
                if (state.current_set[j - 1] != b + 1)
                    state.touched[nt++] = j - 1;
                state.current_set[j - 1] = b + 1;
                const int64_t offset = piece.range.offset - range.offset;
                if (piece.integers)
                    state.current[j - 1] =
                        integer_part(ed, ed.resolve(in.b), offset, i);
                else
                    state.current[j - 1] =
                        make.part(ed.resolve(in.b), piece.type, offset);
            }
            continue;
        }
        uint32_t g = fo - 1;

        if (in.op == vir::Op::Store) {
            uint32_t old = state.current[g];
            if (state.current_set[g] != b + 1) {
                if (store_merges(f, i, state.fields[g]))
                    old = value_before(f, b, g, i);
                state.touched[nt++] = g;
                state.current_set[g] = b + 1;
            }
            state.current[g] = stored_value(ed, f, i, state.fields[g], old);
            if (uint32_t variable =
                    slot_variable_at(f, state.fields[g].range.slot, b, i))
                if (!record_superseded(ed, f, variable - 1, i, end, &next_kept))
                    ed.debug_value_add(variable - 1, state.current[g]);
            continue;
        }
        uint32_t v = state.current[g];
        if (state.current_set[g] != b + 1)
            v = value_at_entry(b, g);
        if (state.fields[g].by_parts) {
            vir::alias::SlotRange range = {};
            vir::alias::slot_access(f, &in, &range);
            ed.replace(i, reader.load(in, range));
            continue;
        }
        vir::Type carrier = load_carrier(state.fields[g], &in);
        if (state.fields[g].mixed) {
            uint32_t shift = inner_shift(f, i, state.fields[g]);
            if (shift)
                v = shift_insert(ed, vir::Op::Lshr, state.fields[g].type, v,
                                 shift, i);
        }
        if (carrier != state.fields[g].type)
            v = ed.insert(
                vir::Insn{.op = vir::Op::Trunc, .type = vir::Type::I32, .a = v},
                i);
        vir::Op op = vir::Op::Nop;
        load_conversion(carrier, in.type, in.flags, &op);
        if (op != vir::Op::Nop) {
            uint16_t flags = 0;
            if (op == vir::Op::Ext)
                flags =
                    static_cast<uint16_t>(in.flags & (3 | vir::VirInsnFlagMs));
            v = ed.insert(
                vir::Insn{.op = op, .type = in.type, .flags = flags, .a = v},
                i);
        }
        ed.replace(i, v);
    }
    state.end_first[b] = *ne;
    state.end_count[b] = nt;
    for (uint32_t j = 0; j < nt; j++)
        state.ends[(*ne)++] =
            FieldValue{.field = state.touched[j],
                       .value = state.current[state.touched[j]]};
}

/* PLAN-debuginfo D5b: a promoted slot's memory record (`mem $s`) says no more where the
   variable is: none from there; when one field is the whole slot, each store to it (and a zero
   memset) becomes a record of the value stored (S.slot_variable).  A slot of several fields
   leaves the variable without a value. */
void debug_variables_find(vir::Function *f)
{
    for (uint32_t s = 0; s < f->slot_count; s++)
        state.slot_variable[s] = 0;
    state.bound_count = 0;
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count)) {
        uint32_t s = d.constant.a;

        if (d.value || d.constant.op != vir::Op::Slotaddr ||
            !(d.constant.flags & vir::VIR_DEBUG_VALUE_MEMORY) ||
            s >= f->slot_count || state.bad[s] || !state.slot_first[s])
            continue;
        const Field &g = state.fields[state.slot_first[s] - 1];
        bool promoted = false;

        for (uint32_t j = state.slot_first[s]; j; j = state.fields[j - 1].next)
            promoted = promoted || field_promoted(j - 1);
        if (!promoted)
            continue;
        if (!g.next && g.range.offset == 0 && g.range.size == f->slot[s].size &&
            !g.mixed && !d.constant.b && !d.constant.c &&
            !state.slot_variable[s]) {
            for (uint32_t b = 0; b < f->block_count; b++)
                if (d.before >= f->blocks[b].first &&
                    d.before < f->blocks[b].first + f->blocks[b].insn_count) {
                    state.slot_variable[s] = d.variable + 1;
                    state.slot_bind_block[s] = b;
                    state.slot_bind_before[s] = d.before;
                    state.bound[state.bound_count++] =
                        s; /* (records are sorted) */
                }
        }
        d.constant = vir::Insn{};
    }
}

/* the arguments block p passes to t's parameters: t's own, then the new ones */
uint32_t arguments_make(vir::Function *f, uint32_t p, uint32_t t,
                        uint32_t old_list)
{
    uint32_t np = vir::snapshot::blocks[t].parameter_count, list = 0;

    for (uint32_t j = 0; j < np + state.phi_count[t]; j++) {
        uint32_t w = 0;
        if (j < np)
            w = f->extra[old_list + j];
        else
            w = value_at_end(
                p, state.phis_sorted[state.phi_first[t] + j - np].field);
        uint32_t at = vir::extra_add(f, &w, 1);
        if (!j)
            list = at;
    }
    return list;
}

/* An atomic load or store of a slot whose address goes nowhere is a plain one: no other thread
   can see the object (V8's flags, a std::atomic made to be read once).  One of a volatile
   object stays. */
bool atomics_make_plain(vir::Function *f, vir::PassContext *ctx)
{
    constexpr auto orders =
        uint16_t{vir::VirInsnFlagRelaxed | vir::VirInsnFlagRelease};
    uint32_t atomics = 0, made = 0;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        atomics += (in.op == vir::Op::Aload || in.op == vir::Op::Astore) &&
                   !vir::is_volatile(in) &&
                   f->insns[in.a].op == vir::Op::Slotaddr;
    }
    if (!atomics)
        return false;
    /* (their addresses alone are no escape: asked with the atomic operations as plain ones, and
       those of a slot that does escape are put back) */
    common::Owned<common::vector<uint32_t>> changed;
    common::Owned<common::vector<uint16_t>> flags;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        if ((in.op != vir::Op::Aload && in.op != vir::Op::Astore) ||
            vir::is_volatile(in) || f->insns[in.a].op != vir::Op::Slotaddr)
            continue;
        changed.push_back(i);
        flags.push_back(in.flags);
        in.op = in.op == vir::Op::Aload ? vir::Op::Load : vir::Op::Store;
        in.flags = static_cast<uint16_t>(in.flags & ~orders);
    }
    const uint8_t *escaped = vir::alias::slots_escaping(f);
    for (uint32_t i = 0; i < changed.size(); i++) {
        vir::Insn &in = f->insns[changed[i]];
        const uint32_t slot = f->insns[in.a].a;
        if (!escaped[slot] && !(f->slot[slot].flags & vir::VirSlotFlagPinned)) {
            made++;
            continue;
        }
        in.op = in.op == vir::Op::Load ? vir::Op::Aload : vir::Op::Astore;
        in.flags = flags[i];
    }
    ctx->changes += made;
    return made != 0;
}

/* the blocks as they are before an edit, and the block of each instruction */
void blocks_note(const vir::Function *f)
{
    vir::snapshot::blocks_save(f);
    const vir::Block *k = vir::snapshot::blocks;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = k[b].first; i < k[b].first + k[b].insn_count; i++)
            state.block_of[i] = b;
}

} // namespace

} // namespace vir::slot_promotion

namespace vir
{

static bool slots_promote(vir::Function *f, vir::PassContext *ctx)
{
    using vir::slot_promotion::arguments_make;
    using vir::slot_promotion::block_rebuild;
    using vir::slot_promotion::debug_variables_find;
    using vir::slot_promotion::field_promoted;
    using vir::slot_promotion::fields_find;
    using vir::slot_promotion::frontiers_build;
    using vir::slot_promotion::parameters_place;
    using vir::slot_promotion::PROMOTE_MEMSET;
    using vir::slot_promotion::PROMOTE_POOL;
    using vir::slot_promotion::PROMOTE_SPREAD;
    using vir::slot_promotion::state;

    vir::alias::slots_escaping(f, state.bad);
    for (uint32_t s = 0; s < f->slot_count; s++)
        if (f->slot[s].flags & vir::VirSlotFlagPinned)
            state.bad[s] = 1;
    /* -fvir-bisect-limit: only the first N slots that could be promoted are */
    for (uint32_t s = 0; s < f->slot_count; s++)
        if (!state.bad[s] &&
            !vir::bisect_item(ctx, "slot-promotion", "slot", s))
            state.bad[s] = 1;
    bool any = false;
    for (uint32_t s = 0; s < f->slot_count; s++)
        any = any || !state.bad[s];
    /* (the graphs only for a function with a slot to promote) */
    if (!any || !vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    vir::slot_promotion::blocks_note(f);
    const vir::Block *k = vir::snapshot::blocks;
    uint32_t nm = 0, nf = fields_find(f, &nm);
    /* each field's accesses (stores and loads; a memset counts for the fields it covers) */
    for (uint32_t g = 0; g <= nf; g++)
        state.access_first[g] = 0;
    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
            uint32_t fo = state.field_of[i];

            if (!fo)
                continue;
            if (!(fo & (PROMOTE_MEMSET | PROMOTE_SPREAD))) {
                if (!pass)
                    state.access_first[fo]++;
                else
                    state.accesses[state.work[fo - 1]++] = i;
                continue;
            }
            vir::alias::SlotRange r = {};
            if (fo & PROMOTE_MEMSET)
                r = state.memsets[fo & ~PROMOTE_MEMSET].range;
            else
                r = state.fields[(fo & ~PROMOTE_SPREAD) - 1].range;
            for (uint32_t j = state.slot_first[r.slot]; j;
                 j = state.fields[j - 1].next)
                if (vir::alias::covers(r, state.fields[j - 1].range)) {
                    if (!pass)
                        state.access_first[j]++;
                    else
                        state.accesses[state.work[j - 1]++] = i;
                }
        }
        if (!pass) {
            uint64_t total = 0;
            for (uint32_t g = 0; g < nf; g++) {
                total += state.access_first[g + 1];
                if (total > PROMOTE_POOL)
                    return false; /* (in 64 bits: a 32-bit sum could wrap) */
                state.access_first[g + 1] = static_cast<uint32_t>(total);
            }
            for (uint32_t g = 0; g < nf; g++)
                state.work[g] = state.access_first[g];
        }
    }
    if (!frontiers_build(f))
        return false;
    /* the parameters; one that no parameter can bring stays in memory */
    uint32_t np = 0;
    for (bool again = true; again;) {
        again = false;
        np = 0;
        for (uint32_t b = 0; b < f->block_count; b++)
            state.live[b] = state.defined[b] = state.placed[b] =
                state.has_parameter[b] = 0;
        for (uint32_t g = 0; g < nf; g++) {
            if (!field_promoted(g))
                continue;
            if (!parameters_place(f, g, &np)) {
                again = true;
                break;
            }
        }
    }
    uint32_t promoted = 0, writes = 0;
    for (uint32_t g = 0; g < nf; g++) {
        state.zero[g] = 0;
        promoted += field_promoted(g);
        if (field_promoted(g))
            writes += state.access_first[g + 1] - state.access_first[g];
    }
    if (!promoted || writes > PROMOTE_POOL)
        return false;
    /* the parameters by block, in field order */
    for (uint32_t b = 0; b <= f->block_count; b++)
        state.phi_first[b] = 0;
    for (uint32_t j = 0; j < np; j++)
        state.phi_first[state.phis[j].value + 1]++;
    for (uint32_t b = 0; b < f->block_count; b++) {
        state.phi_first[b + 1] += state.phi_first[b];
        state.phi_count[b] = 0;
    }
    for (uint32_t j = 0; j < np; j++) {
        uint32_t b = state.phis[j].value;

        state.phis_sorted[state.phi_first[b] + state.phi_count[b]++] =
            state.phis[j];
    }
    for (uint32_t b = 0; b < f->block_count; b++)
        if (k[b].parameter_count + state.phi_count[b] > vir::MAX_BPARAM)
            return false;
    /* the rebuild, in dominator preorder */
    for (uint32_t b = 0; b < f->block_count; b++) {
        state.order[k[b].preorder] = b;
        state.end_count[b] = 0;
        state.terminator[b] = 0;
    }
    for (uint32_t g = 0; g < nf; g++)
        state.current_set[g] = 0;
    debug_variables_find(f);
    vir::Editor ed(f);
    uint32_t ne = 0;
    for (uint32_t o = 0; o < f->block_count; o++)
        block_rebuild(ed, f, state.order[o], nf, o == 0, &ne);
    /* the arguments: a br passes them, another terminator goes through an edge block */
    bool edges = false;
    /* (the blocks before the edge blocks: block_add raises f->block_count) */
    for (uint32_t p = 0, n = f->block_count; p < n; p++) {
        uint32_t t = state.terminator[p];

        if (!t)
            continue;
        if (f->insns[t].op == vir::Op::Br) {
            uint32_t to = f->insns[t].a;
            if (state.phi_count[to])
                f->insns[t].c = arguments_make(f, p, to, f->insns[t].c);
            continue;
        }
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[t], true);
        for (uint32_t *q = nullptr; (q = vir::operand_iterator_next(&it));) {
            uint32_t to = *q;

            if (to >= f->block_count || !state.phi_count[to])
                continue;
            uint32_t list = arguments_make(f, p, to, 0);
            uint32_t edge = ed.block_add(0);
            edges = true;
            ed.insert(vir::Insn{.op = vir::Op::Br,
                                .type = vir::Type::Void,
                                .a = to,
                                .c = list},
                      t);
            *q = edge;
        }
    }
    ctx->changes += writes;
    if (!ed.finish())
        return false;
    /* the edge blocks where the pre-IR's blocks were (it ordered them again after promoting) */
    if (edges)
        vir::blocks_reverse_postorder(f);
    return true;
}

bool slot_promotion_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!f->slot_count)
        return false;
    vir::slot_promotion::state_reserve();
    const bool plain = vir::slot_promotion::atomics_make_plain(f, ctx);
    if (!vir::cfg_build(f))
        return plain;
    vir::slot_promotion::blocks_note(f);
    const uint32_t divided = vir::slot_promotion::copies_divide(f);
    ctx->changes += divided;

    return slots_promote(f, ctx) || plain || divided;
}

} // namespace vir
