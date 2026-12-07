/* Frame slots to variables: a slot whose address does not escape becomes SSA values. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "common/span.h"

/* ---------------- slots to variables ---------------- */

#define VIRBUILD_PROMOTE_NO_CONVERSION vir::Op::Nop

struct VirbuildPromoteField {
    uint32_t slot;
    int64_t relative_offset;
    uint32_t size;
    vir::Type type;
    bool mixed; /* integer accesses of more than one width at its offset */
};

/* the conversion a load of type ty (flags fl) applies to the stored value of type st: VIRBUILD_PROMOTE_NO_CONVERSION (Op::Nop)
 * none, Op::Ext/P2I/BITCAST one instruction; false if it takes more */
static bool virbuild_promote_load_conversion(vir::Type st, vir::Type ty,
                                             uint32_t fl, vir::Op *op)
{
    uint32_t w = VIR_INSN_FLAG_WIDTH_LOG2(fl);

    if (vir::type_is_vector(st) || vir::type_is_vector(ty)) {
        /* __m128i stored as two i64 and read as four i32: the same bits */
        if (st == ty)
            *op = VIRBUILD_PROMOTE_NO_CONVERSION;
        else
            *op = vir::Op::Bitcast;
        return vir::type_is_vector(st) && vir::type_is_vector(ty);
    }
    /* A narrow load, or an i32 field read into i64, extends its stored bits. */
    if (w < 2 || (fl & vir::VirInsnFlagMs) ||
        (w == 2 && st == vir::Type::I32 && ty == vir::Type::I64)) {
        *op = vir::Op::Ext;
        return st == vir::Type::I32 &&
               (ty == vir::Type::I32 || ty == vir::Type::I64);
    }
    if (st == ty)
        *op = VIRBUILD_PROMOTE_NO_CONVERSION;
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

static int64_t virbuild_promote_relative_offset(const VirbuildPreirInsn *a)
{
    return static_cast<int64_t>(static_cast<uint64_t>(a->insn.b) |
                                static_cast<uint64_t>(a->insn.c) << 32);
}

static void virbuild_promote_escape_mark(VirbuildContext *V, uint8_t *bad,
                                         uint32_t v)
{
    const VirbuildPreirInsn *q = &V->insns[virbuild_value_resolve(V, v)];

    if (q->insn.op == vir::Op::Slotaddr && q->block == VIRBUILD_BLOCK_NONE)
        bad[q->insn.a] = 1;
}

/* var's value on entry to b (b's own definitions come later in it) */
static uint32_t virbuild_promote_variable_entry(CodegenContext *e, uint32_t var,
                                                uint32_t b, vir::Type ty,
                                                bool defs)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t *d, p;

    if (!defs)
        return virbuild_variable_read(e, var, b, ty);
    if (!V->blocks[b].predecessor_count)
        return virbuild_undefined_value(e, ty);
    if (V->blocks[b].predecessor_count == 1)
        return virbuild_variable_read(
            e, var, V->predecessors[V->blocks[b].predecessor_first], ty);
    d = virbuild_variable_slot(e, b, var | 0x80000000u, false);
    if (d)
        return virbuild_value_resolve(V, *d);
    p = virbuild_parameter_new(e, b, var, ty);
    *virbuild_variable_slot(e, b, var | 0x80000000u, true) = p;
    virbuild_parameter_operands_fill(e, p, b);
    return virbuild_value_resolve(V, p);
}

/* a vector has no constant: a splat of 0 at the start of the entry block, which dominates
   every use */
static uint32_t virbuild_promote_zero_vector(CodegenContext *e, vir::Type ty)
{
    uint32_t entry = e->vir_builder->block_order[0];
    uint32_t prev = 0;

    /* after the parameters, which the lowering wants first */
    for (uint32_t q = e->vir_builder->blocks[entry].first_insn;
         q && e->vir_builder->insns[q].insn.op == vir::Op::Param;
         q = e->vir_builder->insns[q].next)
        prev = q;
    if (vir::type_size(ty) > 16) { /* (a wide one is not bitcast: its own) */
        vir::Insn wide =
            VCC_LITERAL(vir::Insn, vir::Op::Vsplat, ty, 0,
                        virbuild_constant_integer(e, vir::Type::I64, 0), 0, 0);

        return virbuild_preir_insn_insert(e, entry, &prev, wide);
    }
    vir::Insn splat =
        VCC_LITERAL(vir::Insn, vir::Op::Vsplat, vir::Type::I32x4, 0,
                    virbuild_constant_integer(e, vir::Type::I32, 0), 0, 0);
    uint32_t zero = virbuild_preir_insn_insert(e, entry, &prev, splat);

    if (ty == vir::Type::I32x4)
        return zero;
    vir::Insn cast =
        VCC_LITERAL(vir::Insn, vir::Op::Bitcast, ty, 0, zero, 0, 0);

    return virbuild_preir_insn_insert(e, entry, &prev, cast);
}

static uint32_t virbuild_promote_zero_constant(CodegenContext *e, vir::Type ty)
{
    if (vir::type_is_vector(ty))
        return virbuild_promote_zero_vector(e, ty);
    if (ty == vir::Type::F32 || ty == vir::Type::F64) {
        return virbuild_constant_make(e, vir::Op::Fconst, ty, 0, 0, 0);
    } else {
        return virbuild_constant_integer(e, ty, 0);
    }
}

namespace
{
/* v is an Iconst: its value, sign-extended from an i32, in *k */
bool virbuild_value_integer_constant(const VirbuildContext *V, uint32_t v,
                                     int64_t *k)
{
    const vir::Insn *in = &V->insns[v].insn;

    if (in->op != vir::Op::Iconst)
        return false;
    if (in->type == vir::Type::I32) {
        *k = static_cast<int64_t>(static_cast<int32_t>(in->b));
    } else {
        *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                                  static_cast<uint64_t>(in->c) << 32);
    }
    return true;
}
} // namespace

/* memset q, of a constant length with 0: the bytes (len) it zeroes */
static bool virbuild_promote_memset_zero_length(VirbuildContext *V, uint32_t q,
                                                int64_t *len)
{
    int64_t z;

    return V->insns[q].insn.op == vir::Op::Memset &&
           virbuild_value_integer_constant(
               V, virbuild_value_resolve(V, V->insns[q].insn.b), &z) &&
           !z &&
           virbuild_value_integer_constant(
               V, virbuild_value_resolve(V, V->insns[q].insn.c), len) &&
           *len > 0;
}

struct VirbuildPromoteMemset {
    uint32_t insn, slot;
    int64_t relative_offset, length;
}; /* a memset of a slot with 0 */

static bool
virbuild_promote_memset_covers(const struct VirbuildPromoteMemset *m,
                               const VirbuildPromoteField *f)
{
    return f->slot == m->slot && m->relative_offset <= f->relative_offset &&
           f->relative_offset + static_cast<int64_t>(f->size) <=
               m->relative_offset + m->length;
}

/* a store the promotion made dead (a memset of a promoted slot too) */
VPRIV bool virbuild_promote_store_is_dead(const VirbuildContext *V, uint32_t q)
{
    const VirbuildPreirInsn *x = &V->insns[q];

    return (x->insn.op == vir::Op::Store || x->insn.op == vir::Op::Memset) &&
           x->slot_plus_one && V->slots[x->slot_plus_one - 1].is_promoted;
}

namespace
{

/* a mixed field's carrier: i64 when an access is 8 bytes, else i32; one
   holding a pointer or a float, or overlapping another field, is not
   promoted */
void virbuild_promote_mixed_settle(VirbuildPromoteField *fd, uint32_t nf,
                                   const uint32_t *sf, const uint32_t *fnx,
                                   uint8_t *bad)
{
    for (uint32_t k = 0; k < nf; k++) {
        VirbuildPromoteField *f = &fd[k];

        if (!f->mixed || bad[f->slot])
            continue;
        if (f->type != vir::Type::Void && f->type != vir::Type::I32 &&
            f->type != vir::Type::I64) {
            bad[f->slot] = 1;
            continue;
        }
        if (f->size == 8)
            f->type = vir::Type::I64;
        else
            f->type = vir::Type::I32;
        for (uint32_t j = sf[f->slot] - 1; j != UINT32_MAX; j = fnx[j] - 1) {
            const VirbuildPromoteField *g = &fd[j];

            if (j != k &&
                g->relative_offset <
                    f->relative_offset + static_cast<int64_t>(f->size) &&
                f->relative_offset <
                    g->relative_offset + static_cast<int64_t>(g->size))
                bad[f->slot] = 1;
        }
    }
}

/* the value a load of a mixed i64 field narrower than 8 bytes converts:
   the field truncated to i32 */
vir::Type virbuild_promote_load_carrier(const VirbuildPromoteField *f,
                                        const vir::Insn *insn)
{
    if (f->mixed && f->type == vir::Type::I64 &&
        VIR_INSN_FLAG_WIDTH_LOG2(insn->flags) < 3)
        return vir::Type::I32;
    return f->type;
}

/* p into i's block's list after i */
void virbuild_promote_insert_after(VirbuildContext *V, uint32_t i, uint32_t p)
{
    uint32_t b = V->insns[i].block;

    V->insns[p].next = V->insns[i].next;
    V->insns[i].next = p;
    if (V->blocks[b].last_insn == i)
        V->blocks[b].last_insn = p;
}

} // namespace

/* a slot whose address does not escape, read and written only as fields (offset, size) that
 * do not overlap, becomes one variable per field: its loads read the value the field holds
 * (Braun, as the walker's locals), its stores go */
VPRIV bool virbuild_slots_promote(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    VirbuildPromoteField *fd = nullptr;
    uint32_t nf = 0, cf = 0, *fof, *cur, *cst, np0 = V->insn_count, var0;
    uint32_t *merge = nullptr;
    uint32_t *sf,
        *fnx = nullptr,
        cfnx = 0; /* a slot's fields: first + 1 per slot, next + 1 per field */
    uint8_t *bad, *pad_reached;
    uint32_t *pad_work;
    bool done = false;
    int64_t rel;
    VirbuildPromoteMemset *ms = nullptr; /* the memsets of slots with 0 */
    uint32_t nms = 0, cms = 0;

    if (!V->slot_count)
        return false;
    sf = static_cast<uint32_t *>(virbuild_pass_scratch_get(
        e, (static_cast<uint64_t>(V->slot_count) + np0 + V->block_count) *
                   sizeof *sf +
               V->slot_count + V->block_count));
    fof = sf + V->slot_count;
    pad_work = fof + np0;
    bad = reinterpret_cast<uint8_t *>(pad_work + V->block_count);
    pad_reached = bad + V->slot_count;
    memset(sf, 0, static_cast<size_t>(V->slot_count) * sizeof *sf);
    for (uint32_t s = 0; s < V->slot_count; s++)
        /* (promoted by an earlier run: its stores are dead, its loads gone) */
        bad[s] = V->slots[s].is_promoted || V->slots[s].is_pinned;
    /* a slot escapes when its address is anything but the address of a load or store (the
	 * walker's exposed flag is set by any address taken, *(T *)&x too) */
    for (uint32_t i = 0; i < np0; i++) {
        const VirbuildPreirInsn *q = &V->insns[i];
        const vir::OpcodeInfo *oi = &vir::opcode_info(q->insn.op);

        if (q->block == VIRBUILD_BLOCK_NONE ||
            virbuild_value_resolve(V, i) != i ||
            virbuild_promote_store_is_dead(V, i))
            continue; /* (a store to a slot promoted before is dead) */
        if (q->insn.op == vir::Op::Bparam) {
            if (q->insn.b != VIRBUILD_BLOCK_NONE)
                for (uint32_t j = 0; j < V->blocks[q->block].predecessor_count;
                     j++)
                    virbuild_promote_escape_mark(V, bad,
                                                 V->extra[q->insn.b + j]);
            continue;
        }
        for (int k = 0; k < 3; k++)
            if (virbuild_operand_kind_is_value(oi->operand_kinds[k]) &&
                !(q->insn.op == vir::Op::Brif && k > 0) &&
                !(k == 0 && (q->insn.op == vir::Op::Load ||
                             q->insn.op == vir::Op::Store ||
                             virbuild_promote_memset_zero_length(V, i, &rel))))
                virbuild_promote_escape_mark(V, bad, (&q->insn.a)[k]);
        if (vir::op_is_call(q->insn.op) || q->insn.op == vir::Op::Ret ||
            q->insn.op == vir::Op::Asm || q->insn.op == vir::Op::Asmgoto)
            for (uint32_t k = 0; k < V->extra[q->insn.c]; k++)
                virbuild_promote_escape_mark(V, bad,
                                             V->extra[q->insn.c + 1 + k]);
    }
    /* a landing pad takes no parameters (8.8): values reach it, and the blocks after it, through
       slots, so a slot loaded in a block a pad reaches stays one */
    if (V->eh_used) {
        uint32_t nw = 0;

        memset(pad_reached, 0, V->block_count);
        for (uint32_t b = 0; b < V->block_count; b++)
            if (V->blocks[b].is_landing_pad && V->blocks[b].is_reachable) {
                pad_reached[b] = 1;
                pad_work[nw++] = b;
            }
        while (nw) {
            uint32_t b = pad_work[--nw];

            if (!V->blocks[b].terminator)
                continue;
            for (uint32_t k = 0, n = virbuild_block_successor_count(V, b);
                 k < n; k++) {
                uint32_t t = *virbuild_block_successor_pointer(V, b, k);

                if (t < V->block_count && !pad_reached[t]) {
                    pad_reached[t] = 1;
                    pad_work[nw++] = t;
                }
            }
        }
        for (uint32_t i = 0; i < np0; i++) {
            const VirbuildPreirInsn *q = &V->insns[i];
            uint32_t a;

            if (q->insn.op != vir::Op::Load ||
                q->block == VIRBUILD_BLOCK_NONE || !pad_reached[q->block] ||
                virbuild_value_resolve(V, i) != i)
                continue;
            a = virbuild_value_resolve(V, q->insn.a);
            if (V->insns[a].insn.op == vir::Op::Slotaddr)
                bad[V->insns[a].insn.a] = 1;
        }
    }
    /* the fields, and what rules a slot out */
    for (uint32_t i = 0; i < np0; i++) {
        VirbuildPreirInsn *q = &V->insns[i];
        uint32_t s, size, k, a;
        vir::Type ty;
        int64_t len;

        fof[i] = 0;
        if ((q->insn.op != vir::Op::Load && q->insn.op != vir::Op::Store &&
             q->insn.op != vir::Op::Memset) ||
            q->block == VIRBUILD_BLOCK_NONE ||
            virbuild_value_resolve(V, i) != i)
            continue;
        a = virbuild_value_resolve(V, q->insn.a);
        if (V->insns[a].insn.op != vir::Op::Slotaddr)
            continue;
        s = V->insns[a].insn.a;
        q->insn.a = a;
        q->slot_plus_one =
            s + 1; /* (also an access through the address taken) */
        if (bad[s])
            continue;
        if (q->insn.op ==
            vir::Op::
                Memset) { /* zeroes the fields it covers: checked once all are known */
            if (!virbuild_promote_memset_zero_length(V, i, &len)) {
                bad[s] = 1;
                continue;
            }
            VIRBUILD_ARRAY_GROW(ms, nms, cms, 1);
            ms[nms] = VCC_LITERAL(
                struct VirbuildPromoteMemset, i, s,
                virbuild_promote_relative_offset(&V->insns[a]), len);
            fof[i] = UINT32_MAX - nms++; /* (a memset: its index in ms) */
            continue;
        }
        if (q->insn.flags & vir::VirInsnFlagVol) {
            bad[s] = 1;
            continue;
        }
        rel = virbuild_promote_relative_offset(&V->insns[a]);
        size = virbuild_access_bytes(V, &q->insn);
        if (q->insn.op == vir::Op::Store) {
            ty = V->insns[q->insn.b].insn.type;
        } else {
            ty = vir::Type::Void;
        }
        /* Simplification can remove a truncation before a narrow store.
		 * Its field still holds only the stored low bits, even when another
		 * store uses an i32 carrier. Normalize before comparing field types. */
        if (size <= 4 && ty == vir::Type::I64)
            ty = vir::Type::I32;
        for (k = sf[s] - 1; k != UINT32_MAX;
             k = fnx[k] - 1) { /* (the slot's own fields only) */
            VirbuildPromoteField *f = &fd[k];

            if (f->relative_offset == rel && f->size == size)
                break;
            /* std::optional<T>'s engaged byte, stored as a byte and copied
               as a word: one field of the widest access, its narrower
               stores merged in and narrower loads truncated */
            if (f->relative_offset == rel && f->size <= 8 && size <= 8) {
                f->mixed = true;
                if (size > f->size)
                    f->size = size;
                break;
            }
            if (f->relative_offset < rel + static_cast<int64_t>(size) &&
                rel < f->relative_offset + static_cast<int64_t>(f->size))
                bad[s] = 1; /* overlapping fields */
        }
        if (bad[s])
            continue;
        if (k == UINT32_MAX) {
            k = nf;
            VIRBUILD_ARRAY_GROW(fd, nf, cf, 1);
            VIRBUILD_ARRAY_GROW(fnx, nf, cfnx, 1);
            fnx[nf] = sf[s];
            sf[s] = nf + 1;
            fd[nf++] = VCC_LITERAL(VirbuildPromoteField, s, rel, size,
                                   vir::Type::Void, false);
        }
        /* a vector field takes the type first stored; others are bitcast to and from it */
        if (size >= 16 && ty != vir::Type::Void) {
            if (!vir::type_is_vector(ty))
                bad[s] = 1;
            if (fd[k].type != vir::Type::Void)
                ty = fd[k].type;
        }
        if (ty != vir::Type::Void) {
            if (fd[k].type != vir::Type::Void && fd[k].type != ty) {
                if ((fd[k].type == vir::Type::Ptr ||
                     fd[k].type == vir::Type::I64) &&
                    (ty == vir::Type::Ptr || ty == vir::Type::I64))
                    ty = vir::Type::
                        I64; /* a pointer and its integer (p++ as p2i, add, i2p) */
                else if (fd[k].mixed &&
                         (fd[k].type == vir::Type::I32 ||
                          fd[k].type == vir::Type::I64) &&
                         (ty == vir::Type::I32 || ty == vir::Type::I64))
                    ty = vir::Type::I64; /* (settled by its size) */
                else
                    bad[s] = 1; /* stores of different types */
            }
            fd[k].type = ty;
        }
        fof[i] = k + 1;
    }
    /* a memset covers each field of its slot whole or not at all */
    for (const auto &entry : common::vspan(ms, nms))
        for (uint32_t k = sf[entry.slot] - 1; k != UINT32_MAX; k = fnx[k] - 1) {
            const VirbuildPromoteField *f = &fd[k];
            int64_t lo = entry.relative_offset,
                    hi = entry.relative_offset + entry.length;

            if (f->slot == entry.slot && f->relative_offset < hi &&
                lo < f->relative_offset + static_cast<int64_t>(f->size) &&
                !(lo <= f->relative_offset &&
                  f->relative_offset + static_cast<int64_t>(f->size) <= hi))
                bad[f->slot] = 1;
        }
    virbuild_promote_mixed_settle(fd, nf, sf, fnx, bad);
    /* every load must take the field's stored type with one conversion at most */
    for (uint32_t i = 0; i < V->insn_count; i++) {
        VirbuildPreirInsn *q = &V->insns[i];
        vir::Op op;

        if (!fof[i] || q->insn.op != vir::Op::Load || bad[q->slot_plus_one - 1])
            continue;
        VirbuildPromoteField *f = &fd[fof[i] - 1];

        if (f->size >= 16) {
            /* only a memset writes it: zero, of the type the load reads */
            for (uint32_t m = 0; f->type == vir::Type::Void &&
                                 vir::type_is_vector(q->insn.type) && m < nms;
                 m++)
                if (virbuild_promote_memset_covers(&ms[m], f))
                    f->type = q->insn.type;
            /* never written: no undefined vector constant to give it */
            if (f->type == vir::Type::Void ||
                !vir::type_is_vector(q->insn.type))
                bad[q->slot_plus_one - 1] = 1;
            continue;
        }
        if (f->type ==
            vir::Type::Void) /* never stored: as the first load reads it */
            f->type = VIR_INSN_FLAG_WIDTH_LOG2(q->insn.flags) < 2 ||
                              (q->insn.flags & vir::VirInsnFlagMs)
                          ? vir::Type::I32
                          : q->insn.type;
        if (!virbuild_promote_load_conversion(
                virbuild_promote_load_carrier(f, &q->insn), q->insn.type,
                q->insn.flags, &op))
            bad[q->slot_plus_one - 1] = 1;
    }
    {
        uint32_t any = 0;
        uint32_t room = 0;

        /* (the variables past the limit: their slots stay) */
        uint32_t limit = codegen::virbuild_local_variable_max(e);
        if (V->location_count + V->promoted_count < limit)
            room = limit - V->location_count - V->promoted_count;
        for (const auto &entry : common::vspan(fd, nf)) {
            if (bad[entry.slot])
                continue;
            if (!room) {
                bad[entry.slot] = 1;
                continue;
            }
            room--;
        }
        for (const auto &entry : common::vspan(fd, nf))
            any += !bad[entry.slot];
        if (!any)
            goto out;
    }
    /* Normalize each promoted store to its field's carrier: pointer/integer
	 * fields use p2i, narrow integer fields truncate an i64 source. Place
	 * the conversion after the store, which promotion makes dead. */
    for (uint32_t i = 0; i < np0; i++) {
        uint32_t p, b;

        if (V->insns[i].insn.op != vir::Op::Store || !fof[i] ||
            bad[V->insns[i].slot_plus_one - 1] ||
            virbuild_value_resolve(V, i) != i)
            continue;
        vir::Type to = fd[fof[i] - 1].type,
                  from = V->insns[V->insns[i].insn.b].insn.type;
        vir::Op op;
        if (to == vir::Type::I64 && from == vir::Type::Ptr)
            op = vir::Op::P2i;
        else if (to == vir::Type::I32 && from == vir::Type::I64)
            op = vir::Op::Trunc;
        else if (vir::type_is_vector(to) && to != from)
            op = vir::Op::Bitcast;
        else
            continue;
        b = V->insns[i].block;
        p = virbuild_preir_insn_add(e, op, to, 0, V->insns[i].insn.b, 0, 0, b);
        V->insns[p].next = V->insns[i].next;
        V->insns[i].next = p;
        if (V->blocks[b].last_insn == i)
            V->blocks[b].last_insn = p;
        V->insns[i].insn.b = p;
    }
    /* a store narrower than its mixed field merges into the field's value:
       (old & ~mask) | ext(v), old filled in by the walk below */
    merge = static_cast<uint32_t *>(
        calloc(static_cast<size_t>(np0) + 1, sizeof *merge));
    if (!merge)
        virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    for (uint32_t i = 0; i < np0; i++) {
        if (V->insns[i].insn.op != vir::Op::Store || !fof[i] ||
            bad[V->insns[i].slot_plus_one - 1] ||
            virbuild_value_resolve(V, i) != i)
            continue;
        const VirbuildPromoteField *f = &fd[fof[i] - 1];
        uint32_t bytes = virbuild_access_bytes(V, &V->insns[i].insn);
        if (!f->mixed || bytes >= f->size)
            continue;
        uint32_t b = V->insns[i].block, v = V->insns[i].insn.b, at = i,
                 log2 = 0;
        /* (the loop above put the value's conversion right after the store: the merge reads it,
           so it goes after that; before, its ext came first and to-vir found a use before its
           definition when condition-merge did not reorder the block, gcc-torture 930123-1) */
        if (V->insns[i].next == v)
            at = v;
        while ((1u << log2) < bytes)
            log2++;
        if (V->insns[v].insn.type == vir::Type::I64) {
            uint32_t t = virbuild_preir_insn_add(e, vir::Op::Trunc,
                                                 vir::Type::I32, 0, v, 0, 0, b);
            virbuild_promote_insert_after(V, at, t);
            at = t;
            v = t;
        }
        uint64_t mask = (uint64_t{1} << (8 * bytes)) - 1;
        auto keep = static_cast<int64_t>(~mask);
        if (f->type == vir::Type::I32)
            keep = static_cast<int32_t>(static_cast<uint32_t>(~mask));
        uint32_t x =
            virbuild_preir_insn_add(e, vir::Op::Ext, f->type, log2, v, 0, 0, b);
        virbuild_promote_insert_after(V, at, x);
        uint32_t a = virbuild_preir_insn_add(
            e, vir::Op::And, f->type, 0,
            virbuild_constant_integer(e, f->type, 0),
            virbuild_constant_integer(e, f->type, keep), 0, b);
        virbuild_promote_insert_after(V, x, a);
        uint32_t o =
            virbuild_preir_insn_add(e, vir::Op::Or, f->type, 0, a, x, 0, b);
        virbuild_promote_insert_after(V, a, o);
        V->insns[i].insn.b = o;
        merge[i] = a;
    }
    /* the variables: VIRBUILD_LOCAL_VARIABLE_FIRST + nloc + earlier runs' + field */
    var0 = V->location_count + V->promoted_count;
    VIRBUILD_ARRAY_GROW(V->variable_types, var0, V->variable_type_capacity, nf);
    for (uint32_t k = 0; k < nf; k++)
        V->variable_types[var0 + k] = fd[k].type;
    V->promoted_count += nf;
    cur = static_cast<uint32_t *>(
        malloc(static_cast<size_t>(nf) * 2 * sizeof *cur));
    if (!cur)
        virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    cst = cur + nf;
    /* each block's last store to a field is the field's value at its end */
    for (uint32_t oi = 0; oi < V->block_order_count; oi++) {
        uint32_t b = V->block_order[oi];

        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next) {
            if (q >= np0 || !fof[q] || bad[V->insns[q].slot_plus_one - 1] ||
                V->insns[q].insn.op == vir::Op::Load ||
                virbuild_value_resolve(V, q) != q)
                continue;
            if (V->insns[q].insn.op == vir::Op::Store) {
                uint32_t var =
                    VIRBUILD_LOCAL_VARIABLE_FIRST + var0 + fof[q] - 1;

                virbuild_variable_write(e, var, b, V->insns[q].insn.b);
                *virbuild_variable_slot(e, b, var | 0x40000000u, true) =
                    1; /* b defines var */
                continue;
            }
            for (uint32_t k = sf[V->insns[q].slot_plus_one - 1] - 1;
                 k != UINT32_MAX; k = fnx[k] - 1) {
                uint32_t var = VIRBUILD_LOCAL_VARIABLE_FIRST + var0 + k;

                if (!virbuild_promote_memset_covers(&ms[UINT32_MAX - fof[q]],
                                                    &fd[k]))
                    continue;
                virbuild_variable_write(
                    e, var, b, virbuild_promote_zero_constant(e, fd[k].type));
                *virbuild_variable_slot(e, b, var | 0x40000000u, true) = 1;
            }
        }
    }
    for (uint32_t k = 0; k < nf; k++)
        cst[k] = UINT32_MAX;
    virbuild_dominator_ssa_begin(e);
    for (uint32_t oi = 0; oi < V->block_order_count; oi++) {
        uint32_t b = V->block_order[oi];

        for (uint32_t q = V->blocks[b].first_insn, prev = 0; q;
             prev = q, q = V->insns[q].next) {
            VirbuildPreirInsn *x = &V->insns[q];
            uint32_t k, var, v;
            vir::Op op;

            if (q >= np0 || !fof[q] || bad[x->slot_plus_one - 1] ||
                virbuild_value_resolve(V, q) != q)
                continue;
            if (x->insn.op == vir::Op::Memset) {
                const struct VirbuildPromoteMemset *m =
                    &ms[UINT32_MAX - fof[q]];

                for (k = sf[m->slot] - 1; k != UINT32_MAX; k = fnx[k] - 1)
                    if (virbuild_promote_memset_covers(m, &fd[k])) {
                        cur[k] = virbuild_promote_zero_constant(e, fd[k].type);
                        cst[k] = oi;
                    }
                continue;
            }
            k = fof[q] - 1;
            var = VIRBUILD_LOCAL_VARIABLE_FIRST + var0 + k;
            if (x->insn.op == vir::Op::Store) {
                if (merge[q]) {
                    uint32_t old = cur[k];

                    if (cst[k] != oi)
                        old = virbuild_promote_variable_entry(
                            e, var, b, fd[k].type,
                            virbuild_variable_slot(e, b, var | 0x40000000u,
                                                   false) != nullptr);
                    V->insns[merge[q]].insn.a = old;
                    x = &V->insns[q];
                }
                cur[k] = x->insn.b;
                cst[k] = oi;
                continue;
            }
            if (cst[k] == oi) {
                v = cur[k];
            } else {
                v = virbuild_promote_variable_entry(
                    e, var, b, fd[k].type,
                    virbuild_variable_slot(e, b, var | 0x40000000u, false) !=
                        nullptr);
                x = &V->insns
                         [q]; /* (virbuild_promote_variable_entry can grow V->p) */
            }
            if (virbuild_promote_load_carrier(&fd[k], &x->insn) != fd[k].type) {
                uint32_t t = virbuild_preir_insn_add(
                    e, vir::Op::Trunc, vir::Type::I32, 0, v, 0, 0, b);

                V->insns[t].next = q;
                if (prev)
                    V->insns[prev].next = t;
                else
                    V->blocks[b].first_insn = t;
                v = t;
                x = &V->insns[q];
            }
            virbuild_promote_load_conversion(
                virbuild_promote_load_carrier(&fd[k], &x->insn), x->insn.type,
                x->insn.flags, &op);
            if (op == VIRBUILD_PROMOTE_NO_CONVERSION) {
                V->forward[q] = v;
            } else {
                x->insn.op = op;
                if (op == vir::Op::Ext) {
                    x->insn.flags = static_cast<uint16_t>(
                        (x->insn.flags & (3 | vir::VirInsnFlagMs)));
                } else {
                    x->insn.flags = 0;
                }
                x->insn.a = v;
                x->insn.b = x->insn.c = 0;
                x->slot_plus_one = 0;
            }
        }
    }
    virbuild_dominator_ssa_end(e);
    free(cur);
    free(merge);
    for (const auto &entry : common::vspan(fd, nf))
        if (!bad[entry.slot])
            V->slots[entry.slot].is_promoted = 1, done = true;
out:
    free(ms);
    free(fd);
    free(fnx);
    return done;
}
