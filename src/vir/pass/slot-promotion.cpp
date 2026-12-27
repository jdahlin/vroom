/*
 * slot-promotion (doc/PLAN-vir-passes.md P5, the first piece of the memory pass; the port of
 * codegen/vir/slot-promotion.cpp's virbuild_slots_promote as the pipeline's promote-again row):
 * a frame slot that does not escape, read and written only as fields (offset, size) that do not
 * overlap, becomes values: each field's loads read the value last stored to it, through block
 * parameters where paths join, and its stores and zero memsets go.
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
 *   - a load in a block a landing pad reaches (a pad takes no parameters, 8.8);
 *   - a field that needs a parameter at a block an indirect branch or asm goto reaches.
 *
 * Integer accesses of different widths that overlap within 8 bytes are one mixed field
 * (std::optional's engaged byte, stored as a byte and copied as a word; a pair's second int
 * read from a copy of the pair, Stockfish's ExtMove): its carrier is i64 if it spans more than
 * 4 bytes, else i32; a narrower store at byte d of it merges in as
 * (old & ~(mask << 8d)) | (ext(v) << 8d), a narrower load reads it shifted right by 8d and
 * truncated.
 *
 * A vector of 16 bytes that is also read or written by halves or lanes (skvx's `v.lo = ...`, a
 * float4 filled one member at a time) is one field too: a store of a part inserts a lane, a load
 * extracts it.  Not where an integer of 4 bytes is a part: those are fields of a struct that was
 * copied whole, and cheaper loaded one by one.
 *
 * SSA construction: per field, the blocks where it is live on entry (a backward walk from the
 * loads that come before any store in their block), then parameters at the iterated dominance
 * frontier of its stores, pruned to those live blocks; then every block is rebuilt in dominator
 * preorder, a load reading the field's value at that point: its block's own last store, its
 * parameter, else the value at the end of its immediate dominator.  A field read before any
 * store is 0 (the pre-IR's undefined value).  A predecessor that ends in a br passes the
 * arguments; one that ends in a brif, switch or invoke goes through a new edge block (C4).
 *
 * The slots stay in f->slot, unused: the compiler's row drops them (codegen/vir/pass-table.cpp).
 */
#include "common/int128.h"
#include <algorithm>
#include "../vir-internal.h"
#include "block-snapshot.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::slot_promotion
{

namespace
{

constexpr uint32_t PROMOTE_FIELDS = 1u << 20, PROMOTE_POOL = 1u << 24,
                   PROMOTE_MEMSET = 0x80000000u;

struct Field {
    vir::alias::SlotRange range;
    vir::Type type;
    uint32_t next; /* the slot's next field + 1, 0 none */
    bool mixed;    /* integer accesses of more than one width or offset in it */
    bool stays; /* in memory: something about its own accesses rules it out */
    bool overlaps; /* accesses that are not this field's touch its bytes */
    bool by_lanes; /* a vector with accesses of its halves or lanes in it */
    uint32_t into; /* it is part of this vector field + 1, 0 none */
};

/* a block's parameter for a field, or a field's value at the end of a block */
struct FieldValue {
    uint32_t field, value;
};

struct Memset {
    uint32_t insn;
    vir::alias::SlotRange range;
};

/* the thread's arrays, reserved once (MAP_NORESERVE: touched as used) */
struct State {
    uint32_t
        *field_of; /* per instruction: field + 1, PROMOTE_MEMSET | memset, 0 */
    uint32_t *block_of;   /* per instruction */
    uint32_t *slot_first; /* per slot: its first field + 1 */
    uint8_t *bad;         /* per slot */
    uint8_t *pad_reached; /* per block */
    Field *fields;
    Memset *memsets;
    uint32_t *access_first,
        *accesses; /* per field: its accesses, by instruction */
    uint32_t *frontier_first, *frontier; /* per block: its dominance frontier */
    uint32_t *live, *defined, *placed, *has_parameter,
        *work; /* per block: the field (+1) last marked */
    uint8_t *
        entry_live; /* per field: read before any write on some path from the entry */
    uint32_t *phi_first, *phi_count; /* per block, into phis */
    FieldValue *phis, *phis_sorted;
    uint32_t *end_first, *end_count; /* per block, into ends */
    FieldValue *ends;
    uint32_t *order; /* blocks in dominator preorder */
    uint32_t *current,
        *current_set; /* per field: the value now, and the block it is for + 1 */
    uint32_t *zero;   /* per field: its value read before any store */
    uint32_t *terminator; /* per block: its terminator's copy */
    uint32_t *touched;    /* the fields the block being rebuilt wrote */
    uint32_t *
        slot_variable; /* per slot: the variable its memory is (+1, D5b), when one field is all of it */
    /* per such slot: where its memory record is (the block and instruction): only what the
       record's place dominates is the variable's */
    uint32_t *slot_bind_block, *slot_bind_before;
    uint32_t *bound; /* those slots, by slot_bind_before */
    uint32_t bound_count;
};

thread_local State state;

template <typename T> void reserve(T *&p, uint64_t n, const char *what)
{
    if (!p)
        p = static_cast<T *>(
            port::vreserve(static_cast<size_t>(n) * sizeof(T), what));
}

void state_reserve()
{
    reserve(state.field_of, VIR_MAX_INS, "vir: promote");
    reserve(state.block_of, VIR_MAX_INS, "vir: promote");
    reserve(state.slot_first, VIR_MAX_SLOT, "vir: promote");
    reserve(state.bad, VIR_MAX_SLOT, "vir: promote");
    reserve(state.pad_reached, VIR_MAX_BLK, "vir: promote");
    reserve(state.fields, PROMOTE_FIELDS, "vir: promote");
    reserve(state.memsets, PROMOTE_FIELDS, "vir: promote");
    reserve(state.access_first, PROMOTE_FIELDS + 1, "vir: promote");
    reserve(state.accesses, VIR_MAX_INS, "vir: promote");
    reserve(state.frontier_first, VIR_MAX_BLK + 1, "vir: promote");
    reserve(state.frontier, PROMOTE_POOL, "vir: promote");
    reserve(state.live, VIR_MAX_BLK, "vir: promote");
    reserve(state.defined, VIR_MAX_BLK, "vir: promote");
    reserve(state.placed, VIR_MAX_BLK, "vir: promote");
    reserve(state.has_parameter, VIR_MAX_BLK, "vir: promote");
    reserve(state.work, VIR_MAX_BLK, "vir: promote");
    reserve(state.entry_live, PROMOTE_FIELDS, "vir: promote");
    reserve(state.phi_first, VIR_MAX_BLK + 1, "vir: promote");
    reserve(state.phi_count, VIR_MAX_BLK, "vir: promote");
    reserve(state.phis, PROMOTE_POOL, "vir: promote");
    reserve(state.phis_sorted, PROMOTE_POOL, "vir: promote");
    reserve(state.end_first, VIR_MAX_BLK, "vir: promote");
    reserve(state.end_count, VIR_MAX_BLK, "vir: promote");
    reserve(state.ends, PROMOTE_POOL, "vir: promote");
    reserve(state.order, VIR_MAX_BLK, "vir: promote");
    reserve(state.current, PROMOTE_FIELDS, "vir: promote");
    reserve(state.current_set, PROMOTE_FIELDS, "vir: promote");
    reserve(state.zero, PROMOTE_FIELDS, "vir: promote");
    reserve(state.terminator, VIR_MAX_BLK, "vir: promote");
    reserve(state.touched, PROMOTE_FIELDS, "vir: promote");
    reserve(state.slot_variable, VIR_MAX_SLOT, "vir: promote");
    reserve(state.slot_bind_block, VIR_MAX_SLOT, "vir: promote");
    reserve(state.slot_bind_before, VIR_MAX_SLOT, "vir: promote");
    reserve(state.bound, VIR_MAX_SLOT, "vir: promote");
}

/* the conversion a load of type ty (flags fl) applies to the stored value of type st: Op::Nop
   none, Op::Ext/P2i/I2p/Bitcast one instruction; false if it takes more */
bool load_conversion(vir::Type st, vir::Type ty, uint32_t fl, vir::Op *op)
{
    uint32_t w = VIR_INSN_FLAG_WIDTH_LOG2(fl);

    if (vir::type_is_vector(st) || vir::type_is_vector(ty)) {
        *op = vir::Op::Bitcast;
        if (st == ty)
            *op = vir::Op::Nop;
        return vir::type_is_vector(st) && vir::type_is_vector(ty);
    }
    /* a narrow load, or an i32 field read into i64, extends its stored bits */
    if (w < 2 || (fl & vir::VirInsnFlagMs) ||
        (w == 2 && st == vir::Type::I32 && ty == vir::Type::I64)) {
        *op = vir::Op::Ext;
        return st == vir::Type::I32 &&
               (ty == vir::Type::I32 || ty == vir::Type::I64);
    }
    if (st == ty)
        *op = vir::Op::Nop;
    else if (st == vir::Type::Ptr && ty == vir::Type::I64)
        *op = vir::Op::P2i;
    else if (st == vir::Type::I64 && ty == vir::Type::Ptr)
        *op = vir::Op::I2p;
    else if ((st == vir::Type::I32 && ty == vir::Type::F32) ||
             (st == vir::Type::F32 && ty == vir::Type::I32) ||
             (st == vir::Type::I64 && ty == vir::Type::F64) ||
             (st == vir::Type::F64 && ty == vir::Type::I64))
        *op = vir::Op::Bitcast;
    else
        return false;
    return true;
}

/* blocks a landing pad reaches */
void pads_reach(const vir::Function *f, const uint32_t *off,
                const uint32_t *succ)
{
    uint32_t n = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        state.pad_reached[b] = 0;
        if (f->blocks[b].flags & vir::VirBlockFlagLpad) {
            state.pad_reached[b] = 1;
            state.work[n++] = b;
        }
    }
    while (n) {
        uint32_t b = state.work[--n];

        for (uint32_t j = off[b]; j < off[b + 1]; j++)
            if (!state.pad_reached[succ[j]]) {
                state.pad_reached[succ[j]] = 1;
                state.work[n++] = succ[j];
            }
    }
}

/* a mixed field's carrier: i64 when an access is 8 bytes, else i32; one holding a pointer or a
   float is not promoted, nor two that overlap */
void mixed_settle(uint32_t nf)
{
    /* (a field grows as its accesses are met: over others that were found before it did) */
    for (uint32_t k = 0; k < nf; k++) {
        Field &g = state.fields[k];

        if (!g.mixed || g.into || state.bad[g.range.slot])
            continue;
        for (uint32_t j = state.slot_first[g.range.slot]; j;
             j = state.fields[j - 1].next)
            if (j - 1 != k &&
                vir::alias::overlap(state.fields[j - 1].range, g.range))
                state.fields[j - 1].stays = g.stays = true;
    }
    for (uint32_t k = 0; k < nf; k++) {
        Field &g = state.fields[k];

        if (!g.mixed || g.stays || state.bad[g.range.slot])
            continue;
        if (g.type != vir::Type::Void && g.type != vir::Type::I32 &&
            g.type != vir::Type::I64) {
            g.stays = true;
            continue;
        }
        g.type = vir::Type::I32;
        if (g.range.size > 4)
            g.type = vir::Type::I64;
    }
}

/* the value a load of a mixed i64 field narrower than 8 bytes converts: the field truncated
   to i32 */
vir::Type load_carrier(const Field &g, const vir::Insn *in)
{
    if (g.mixed && g.type == vir::Type::I64 &&
        VIR_INSN_FLAG_WIDTH_LOG2(in->flags) < 3)
        return vir::Type::I32;
    return g.type;
}

/* the bits below access i in its field g (its byte offset in it, times 8) */
uint32_t inner_shift(const vir::Function *f, uint32_t i, const Field &g)
{
    vir::alias::SlotRange r;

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

/* a vector field takes the fields inside it as its lanes, when all that overlap it are such; two
   that overlap in another way both stay in memory */
void lanes_settle(const vir::Function *f, uint32_t nf)
{
    bool any = false;

    for (uint32_t k = 0; k < nf; k++) {
        Field &g = state.fields[k];
        const uint32_t first = state.slot_first[g.range.slot];

        if (!g.overlaps || g.stays || g.range.size != 16 ||
            state.bad[g.range.slot])
            continue;
        bool fits = true;
        for (uint32_t j = first; j && fits; j = state.fields[j - 1].next) {
            const Field &lane = state.fields[j - 1];
            if (j - 1 == k || !vir::alias::overlap(lane.range, g.range))
                continue;
            fits = !lane.stays && !lane.into &&
                   (lane.range.size == 4 || lane.range.size == 8) &&
                   vir::alias::covers(g.range, lane.range) &&
                   !((lane.range.offset - g.range.offset) %
                     static_cast<int64_t>(lane.range.size));
        }
        if (!fits)
            continue;
        for (uint32_t j = first; j; j = state.fields[j - 1].next)
            if (j - 1 != k &&
                vir::alias::overlap(state.fields[j - 1].range, g.range))
                state.fields[j - 1].into = k + 1;
        g.by_lanes = any = true;
    }
    /* (each access of a part is one whole lane, else the vector stays; two floats of one half are one
       mixed field) */
    for (uint32_t i = f->constant_count; any && i < f->insn_count; i++) {
        const uint32_t fo = state.field_of[i];
        if (!fo || (fo & PROMOTE_MEMSET) || !state.fields[fo - 1].into)
            continue;
        const vir::Insn &in = f->insns[i];
        vir::Type type = in.type;
        if (in.op == vir::Op::Store)
            type = f->insns[in.b].type;
        const Field &whole = state.fields[state.fields[fo - 1].into - 1];
        const uint64_t bytes = vir::alias::access_bytes(f, &in);
        if (vector_of_lanes(type) == vir::Type::Void ||
            vir::type_size(type) != bytes ||
            inner_shift(f, i, whole) % (8 * bytes) != 0)
            state.fields[state.fields[fo - 1].into - 1].by_lanes = false;
    }
    for (uint32_t k = 0; k < nf; k++) {
        Field &g = state.fields[k];
        if (g.into && !state.fields[g.into - 1].by_lanes)
            g.into = 0;
    }
    for (uint32_t i = f->constant_count; any && i < f->insn_count; i++) {
        const uint32_t fo = state.field_of[i];
        if (fo && !(fo & PROMOTE_MEMSET) && state.fields[fo - 1].into)
            state.field_of[i] = state.fields[fo - 1].into;
    }
    for (uint32_t s = 0; any && s < f->slot_count; s++) {
        uint32_t *link = &state.slot_first[s];
        while (*link) {
            Field &g = state.fields[*link - 1];
            if (g.into)
                *link = g.next;
            else
                link = &g.next;
        }
    }
    for (uint32_t k = 0; k < nf; k++) {
        Field &g = state.fields[k];
        if (g.into)
            g.stays = true; /* (no access is its own) */
        else if (g.overlaps && !g.by_lanes)
            for (uint32_t j = state.slot_first[g.range.slot]; j;
                 j = state.fields[j - 1].next)
                if (j - 1 != k &&
                    vir::alias::overlap(state.fields[j - 1].range, g.range))
                    state.fields[j - 1].stays = g.stays = true;
    }
}

/* the fields: what rules a slot out, each access's field (field_of), each field's type */
uint32_t fields_find(const vir::Function *f, uint32_t *memset_count)
{
    uint32_t nf = 0, nm = 0;

    for (uint32_t i = 0; i < f->insn_count; i++)
        state.field_of[i] = 0;
    for (uint32_t s = 0; s < f->slot_count; s++)
        state.slot_first[s] = 0;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn *in = &f->insns[i];
        vir::alias::SlotRange r;

        if ((in->op != vir::Op::Load && in->op != vir::Op::Store &&
             in->op != vir::Op::Memset) ||
            !vir::alias::slot_access(f, in, &r) || r.slot >= f->slot_count ||
            state.bad[r.slot])
            continue;
        bool stays =
            in->op == vir::Op::Load && state.pad_reached[state.block_of[i]];
        bool overlaps = false;
        if (in->op == vir::Op::Memset) { /* checked once the fields are known */
            if (nm == PROMOTE_FIELDS) {
                state.bad[r.slot] = 1;
                continue;
            }
            state.memsets[nm] = Memset{.insn = i, .range = r};
            state.field_of[i] = PROMOTE_MEMSET | nm++;
            continue;
        }
        stays = stays || (in->flags & vir::VirInsnFlagVol);
        vir::Type ty = vir::Type::Void;
        if (in->op == vir::Op::Store)
            ty = f->insns[in->b].type;
        /* a narrow store of an i64 (its truncation simplified away) holds its low bits */
        if (r.size <= 4 && ty == vir::Type::I64)
            ty = vir::Type::I32;
        uint32_t k = UINT32_MAX;
        for (uint32_t j = state.slot_first[r.slot]; j;
             j = state.fields[j - 1].next) {
            const Field &g = state.fields[j - 1];

            if (g.range.offset == r.offset && g.range.size == r.size) {
                k = j - 1;
                break;
            }
            /* (in __int128, as alias::overlap: offsets near INT64_MAX, which
               the verifier allows, must not overflow) */
            common::Int128 low =
                std::min<common::Int128>(g.range.offset, r.offset);
            common::Int128 high = std::max<common::Int128>(
                static_cast<common::Int128>(g.range.offset) + g.range.size,
                static_cast<common::Int128>(r.offset) + r.size);
            if ((g.range.offset == r.offset ||
                 vir::alias::overlap(g.range, r)) &&
                high - low <= 8) {
                state.fields[j - 1].mixed = true;
                state.fields[j - 1].range.offset = static_cast<int64_t>(low);
                state.fields[j - 1].range.size =
                    static_cast<uint64_t>(high - low);
                k = j - 1;
                break;
            }
            if (vir::alias::overlap(g.range, r)) /* overlapping fields */
                state.fields[j - 1].overlaps = overlaps = true;
        }
        if (k == UINT32_MAX) {
            if (nf == PROMOTE_FIELDS) {
                state.bad[r.slot] = 1;
                continue;
            }
            k = nf++;
            state.fields[k] = Field{.range = r,
                                    .type = vir::Type::Void,
                                    .next = state.slot_first[r.slot],
                                    .mixed = false,
                                    .stays = false,
                                    .overlaps = false,
                                    .by_lanes = false,
                                    .into = 0};
            state.slot_first[r.slot] = k + 1;
        }
        Field &g = state.fields[k];
        g.stays = g.stays || stays;
        g.overlaps = g.overlaps || overlaps;
        /* a vector field takes the type first stored; others are bitcast to and from it */
        if (r.size >= 16 && ty != vir::Type::Void) {
            if (!vir::type_is_vector(ty))
                g.stays = true;
            if (g.type != vir::Type::Void)
                ty = g.type;
        }
        if (ty != vir::Type::Void) {
            if (g.type != vir::Type::Void && g.type != ty) {
                if ((g.type == vir::Type::Ptr || g.type == vir::Type::I64) &&
                    (ty == vir::Type::Ptr || ty == vir::Type::I64))
                    ty = vir::Type::I64; /* a pointer and its integer */
                else if (!g.mixed && ty != vir::Type::Void &&
                         ((g.type == vir::Type::F64 && ty == vir::Type::I64) ||
                          (g.type == vir::Type::I64 && ty == vir::Type::F64)))
                    ty = g.type; /* (the other store is bitcast to it) */
                else if (g.mixed &&
                         (g.type == vir::Type::I32 ||
                          g.type == vir::Type::I64) &&
                         (ty == vir::Type::I32 || ty == vir::Type::I64))
                    ty = vir::Type::I64; /* (settled by its size) */
                else
                    g.stays = true; /* stores of different types */
            }
            g.type = ty;
        }
        state.field_of[i] = k + 1;
    }
    lanes_settle(f, nf);
    /* a memset covers each field of its slot whole or not at all */
    for (uint32_t m = 0; m < nm; m++) {
        const vir::alias::SlotRange &r = state.memsets[m].range;

        for (uint32_t j = state.slot_first[r.slot]; j;
             j = state.fields[j - 1].next)
            if (vir::alias::overlap(r, state.fields[j - 1].range) &&
                !vir::alias::covers(r, state.fields[j - 1].range))
                state.fields[j - 1].stays = true;
    }
    mixed_settle(nf);
    /* every load takes the field's type with one conversion at most */
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        uint32_t fo = state.field_of[i];
        const vir::Insn *in = &f->insns[i];

        if (!fo || (fo & PROMOTE_MEMSET) || in->op != vir::Op::Load)
            continue;
        Field &g = state.fields[fo - 1];
        vir::Op op{};

        if (g.stays || state.bad[g.range.slot])
            continue;
        if (g.by_lanes) {
            if (g.type == vir::Type::Void && vir::type_is_vector(in->type))
                g.type = in->type;
            continue;
        }
        if (g.range.size >= 16) {
            /* only a memset writes it: zero, of the type the load reads */
            for (uint32_t m = 0; g.type == vir::Type::Void &&
                                 vir::type_is_vector(in->type) && m < nm;
                 m++)
                if (vir::alias::covers(state.memsets[m].range, g.range))
                    g.type = in->type;
            if (g.type == vir::Type::Void || !vir::type_is_vector(in->type))
                g.stays = true;
            continue;
        }
        if (g.type ==
            vir::Type::Void) { /* never stored: as the first load reads it */
            g.type = in->type;
            if (VIR_INSN_FLAG_WIDTH_LOG2(in->flags) < 2 ||
                (in->flags & vir::VirInsnFlagMs))
                g.type = vir::Type::I32;
        }
        if (!load_conversion(load_carrier(g, in), in->type, in->flags, &op))
            g.stays = true;
    }
    *memset_count = nm;
    return nf;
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

                while (r != k[j].immediate_dominator && r != VIR_BLOCK_NONE) {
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

/* field g's parameters into phis (count *np); false (and the field ruled out) when one is not
   possible */
bool parameters_place(const vir::Function *f, uint32_t g, uint32_t *np)
{
    const vir::Block *k = vir::snapshot::blocks;
    uint32_t mark = g + 1, n = 0, start = *np;

    /* blocks that write it; live on entry where a load comes before any write */
    for (uint32_t a = state.access_first[g]; a < state.access_first[g + 1];
         a++) {
        uint32_t i = state.accesses[a], b = state.block_of[i];

        if (f->insns[i].op == vir::Op::Load ||
            store_merges(f, i, state.fields[g])) {
            if (state.defined[b] != mark && state.live[b] != mark) {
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
    state.entry_live[g] = state.live[0] == mark;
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
                state.fields[g].stays = true;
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

/* field g's parameter at block b, or VIR_BLOCK_NONE */
uint32_t parameter_of(uint32_t b, uint32_t g)
{
    for (uint32_t j = state.phi_first[b];
         j < state.phi_first[b] + state.phi_count[b]; j++)
        if (state.phis_sorted[j].field == g)
            return state.phis_sorted[j].value;
    return VIR_BLOCK_NONE;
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
        if (p != VIR_BLOCK_NONE)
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

    if (p != VIR_BLOCK_NONE)
        return p;
    if (b == 0)
        return state.zero[g];
    return value_at_end(vir::snapshot::blocks[b].immediate_dominator, g);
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
    if (!field_promoted(fo - 1))
        return false;
    const Field &g = state.fields[fo - 1];
    const vir::Insn &in = f->insns[x];

    if (g.by_lanes && vir::alias::access_bytes(f, &in) < g.range.size)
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
    return !field_promoted(fo - 1);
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
            (!(fo & PROMOTE_MEMSET) && !field_promoted(fo - 1))) {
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
        uint32_t g = fo - 1;
        const vir::Insn in = f->insns[i];

        if (in.op == vir::Op::Store) {
            uint32_t old = state.current[g];
            if (state.current_set[g] != b + 1) {
                if (store_merges(f, i, state.fields[g]))
                    old = value_at_entry(b, g);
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
        if (state.fields[g].by_lanes && !vir::type_is_vector(in.type)) {
            const uint32_t vector =
                cast_insert(ed, vector_of_lanes(in.type), v, i);
            ed.replace(
                i, ed.insert(vir::Insn{.op = vir::Op::Vextract,
                                       .type = in.type,
                                       .a = vector,
                                       .b = inner_shift(f, i, state.fields[g]) /
                                            (8 * vir::type_size(in.type))},
                             i));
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

} // namespace

} // namespace vir::slot_promotion

namespace vir
{

bool slot_promotion_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::slot_promotion::arguments_make;
    using vir::slot_promotion::block_rebuild;
    using vir::slot_promotion::debug_variables_find;
    using vir::slot_promotion::field_promoted;
    using vir::slot_promotion::fields_find;
    using vir::slot_promotion::frontiers_build;
    using vir::slot_promotion::pads_reach;
    using vir::slot_promotion::parameters_place;
    using vir::slot_promotion::PROMOTE_MEMSET;
    using vir::slot_promotion::PROMOTE_POOL;
    using vir::slot_promotion::state;
    using vir::slot_promotion::state_reserve;

    if (!f->slot_count)
        return false;
    state_reserve();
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
    vir::snapshot::blocks_save(f);
    const vir::Block *k = vir::snapshot::blocks;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = k[b].first; i < k[b].first + k[b].insn_count; i++)
            state.block_of[i] = b;
    {
        uint32_t *off = state.frontier_first, *succ = state.frontier;

        if (!vir::successors_build(f, off, succ))
            return false;
        pads_reach(f, off, succ);
    }
    uint32_t nm = 0, nf = fields_find(f, &nm);
    /* each field's accesses (stores and loads; a memset counts for the fields it covers) */
    for (uint32_t g = 0; g <= nf; g++)
        state.access_first[g] = 0;
    for (uint32_t pass = 0; pass < 2; pass++) {
        for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
            uint32_t fo = state.field_of[i];

            if (!fo)
                continue;
            if (!(fo & PROMOTE_MEMSET)) {
                if (!pass)
                    state.access_first[fo]++;
                else
                    state.accesses[state.work[fo - 1]++] = i;
                continue;
            }
            const vir::alias::SlotRange &r =
                state.memsets[fo & ~PROMOTE_MEMSET].range;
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
        if (k[b].parameter_count + state.phi_count[b] > VIR_MAX_BPARAM)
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
        vir::OperandIterator it;
        vir::operand_iterator_init(&it, f, &f->insns[t], true);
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

} // namespace vir
