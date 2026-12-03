/* The walker's lowering interface for memory: frame slots, loads and stores, locals. */
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "lowering-driver.h"
#include "common/span.h"
#include <algorithm>

/* ---------------- slots and memory ---------------- */

/* -g -O0: the locals noted at the walker's offsets are where the lowering put the VIR slot of
   their pinned slot (offsets: per VIR slot) */
VPRIV void virbuild_debug_locals_place(codegen_context *e,
                                       const int64_t *offsets)
{
    const virbuild_context *V = e->vir_builder;

    for (auto &debug_local :
         common::vspan(e->debug_locals, e->debug_local_count)) {
        codegen_debug_local *l = &debug_local;

        uint32_t limit = V->slot_count;

        if (l->slot_limit && l->slot_limit < limit)
            limit = l->slot_limit;
        for (uint32_t k = limit; !l->is_placed && k-- > 0;) {
            const virbuild_preir_slot *s = &V->slots[k];

            if (s->is_pinned && s->off == l->offset &&
                s->final_slot != VIRBUILD_BLOCK_NONE && !s->incoming_object) {
                l->offset = offsets[s->final_slot];
                l->is_placed = true;
            }
        }
    }
}

/* The VIR slots' frame objects: one per vir::slot_colour group, so slots
 * whose lifetimes never overlap share storage.  A slot the colouring keeps
 * alone (its address escapes, or the function is too large to analyse) is
 * laid out as the walker laid it out: virbuild_slot makes a new slot each
 * time the walker hands out frame storage, and the new one owns that range
 * from then on, so two slots whose walker ranges (hint, size) overlap never
 * live at once (the direct emitter's frame rests on the same fact).  Each run
 * of overlapping walker ranges becomes one object, its slots at their walker
 * distances.  An -O0 named local's slot keeps its own object (the
 * debugger reads it anywhere in its scope, and -g must not change the code),
 * and a call that returns twice
 * keeps every slot apart (a second return revives lifetimes the CFG does not
 * show).  allocate(e, size, align) is the target's frame allocator;
 * offsets[k] receives slot k's offset. */
namespace codegen
{
/* the VIR slots made so far (a -g local's slot_limit) */
VPRIV uint32_t virbuild_slot_count(const codegen_context *e)
{
    return e->vir_builder->slot_count;
}

void virbuild_slots_place(codegen_context *e, vir::Function *f,
                          int64_t *offsets,
                          int64_t (*allocate)(codegen_context *e, uint64_t size,
                                              uint32_t align))
{
    const virbuild_context *V = e->vir_builder;
    uint32_t n = f->slot_count;
    bool returns_twice = false;
    uint64_t *size = nullptr;
    int64_t *group_offset = nullptr;
    uint32_t *group = nullptr;
    uint8_t *apart = nullptr;
    uint32_t *order = nullptr;

    if (!n)
        return;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn *in = &f->insns[i];

        if ((in->op == vir::VIR_OP_CALL || in->op == vir::VIR_OP_INVOKE) &&
            in->a < f->insn_count &&
            virbuild_call_returns_twice(e, &f->insns[in->a]))
            returns_twice = true;
    }
    if (!returns_twice) {
        size = static_cast<uint64_t *>(calloc(n, sizeof *size));
        group_offset = static_cast<int64_t *>(calloc(n, sizeof *group_offset));
        group = static_cast<uint32_t *>(
            calloc(2 * static_cast<size_t>(n), sizeof *group));
        apart = static_cast<uint8_t *>(calloc(4 * static_cast<size_t>(n), 1));
        order = static_cast<uint32_t *>(calloc(n, sizeof *order));
    }
    if (size && group_offset && group && apart && order) {
        uint32_t *align = group + n, groups;
        uint8_t *alone = apart + n, *placed = alone + n, *early = placed + n;

        /* -O0's named locals stay where the source put them, with or without -g
         * (the debugger's view, and -g must not change the code) */
        for (uint32_t k = 0; k < V->slot_count; k++)
            if (V->slots[k].is_pinned && V->slots[k].final_slot < n)
                apart[V->slots[k].final_slot] = 1;
        groups = vir::slot_colour(f, apart, group, size, align, alone);
        /* a retargeted copy's destination is written before the walker gave
         * it its range, while an earlier owner of those bytes may still be
         * live: not at its walker distance (its own object) */
        for (uint32_t k = 0; k < V->slot_count; k++)
            if (V->slots[k].written_early && V->slots[k].final_slot < n)
                early[V->slots[k].final_slot] = 1;
        /* the slots kept alone that the walker placed: by walker offset, then
         * each run of overlapping ranges as one object */
        uint32_t m = 0;
        for (uint32_t k = 0; k < n; k++)
            if (alone[k] && !apart[k] && !early[k] &&
                !(f->slot[k].flags & vir::VIR_SLOT_FLAG_PARAM) &&
                f->slot[k].hint != INT64_MIN && f->slot[k].size &&
                f->slot[k].size <= INT32_MAX)
                order[m++] = k;
        std::sort(order, order + m, [f](uint32_t x, uint32_t y) {
            return f->slot[x].hint < f->slot[y].hint;
        });
        for (uint32_t i = 0; i < m;) {
            int64_t start = f->slot[order[i]].hint,
                    end = start + static_cast<int64_t>(f->slot[order[i]].size);
            uint32_t a = f->slot[order[i]].align, j = i + 1;

            for (; j < m && f->slot[order[j]].hint < end; j++) {
                end = std::max(
                    end, f->slot[order[j]].hint +
                             static_cast<int64_t>(f->slot[order[j]].size));
                a = std::max(a, f->slot[order[j]].align);
            }
            start &= -static_cast<int64_t>(a);
            int64_t base = allocate(e, static_cast<uint64_t>(end - start), a);
            for (; i < j; i++) {
                offsets[order[i]] = base + (f->slot[order[i]].hint - start);
                placed[group[order[i]]] = 1;
            }
        }
        /* the most aligned first: no padding between them */
        for (uint32_t want = 1u << 31; want; want >>= 1)
            for (uint32_t g = 0; g < groups; g++)
                if (align[g] == want && !placed[g])
                    group_offset[g] =
                        allocate(e, std::max<uint64_t>(size[g], 1), align[g]);
        for (uint32_t k = 0; k < n; k++)
            if (!placed[group[k]])
                offsets[k] = group_offset[group[k]];
    } else {
        for (uint32_t k = 0; k < n; k++)
            offsets[k] = allocate(e, std::max<uint64_t>(f->slot[k].size, 1),
                                  f->slot[k].align);
    }
    free(size);
    free(group_offset);
    free(group);
    free(apart);
    free(order);
}
} // namespace codegen

VPRIV void virbuild_slot(codegen_context *e, int64_t off, uint64_t size,
                         uint32_t align, int kind)
{
    virbuild_context *V = e->vir_builder;
    uint32_t n = 0;

    if (!size)
        size = 1;
    /* the new slot owns [off, off+size): earlier owners of an overlapping range are no longer current */
    for (auto active_slot :
         common::vspan(V->active_slots, V->active_slot_count)) {
        virbuild_preir_slot *s = &V->slots[active_slot];

        if (s->off < off + static_cast<int64_t>(size) &&
            off < s->off + static_cast<int64_t>(s->size))
            continue;
        V->active_slots[n++] = active_slot;
    }
    V->active_slot_count = n;
    VIRBUILD_ARRAY_GROW(V->slots, V->slot_count, V->slot_capacity, 1);
    V->slots[V->slot_count] =
        VCC_LITERAL(virbuild_preir_slot, off, size, align ? align : 1, 0, 0, 0,
                    VIRBUILD_BLOCK_NONE, 0, 0);
    /* -O0: a local's or parameter's value is where a debugger looks for it, so its slot is
       never promoted, forwarded from or written less than the source does */
    V->slots[V->slot_count].is_pinned =
        (!e->unit->options->opt ||
         codegen::virbuild_function_has_builtin_setjmp(e)) &&
        (kind == WALK_SLOT_LOCAL || kind == WALK_SLOT_PARAMETER);
    VIRBUILD_ARRAY_GROW(V->active_slots, V->active_slot_count,
                        V->active_slot_capacity, 1);
    V->active_slots[V->active_slot_count++] = V->slot_count++;
    /* a fresh object: what the store table knew about these bytes is gone */
    for (uint32_t i = 0; i < V->store_count; i++)
        if (V->stores[i].offset < off + static_cast<int64_t>(size) &&
            off < V->stores[i].offset + V->stores[i].size)
            V->stores[i--] = V->stores[--V->store_count];
}

/* the slot that owns frame offset off now, and off's offset in it */
VPRIV uint32_t virbuild_slot_find(codegen_context *e, int64_t off,
                                  uint64_t size, int64_t *rel)
{
    virbuild_context *V = e->vir_builder;

    for (uint32_t i = V->active_slot_count; i-- > 0;) {
        virbuild_preir_slot *s = &V->slots[V->active_slots[i]];

        if (s->off <= off && off < s->off + static_cast<int64_t>(s->size)) {
            if (off + static_cast<int64_t>(size) >
                s->off + static_cast<int64_t>(s->size))
                virbuild_fail(e, VIRBUILD_FAILURE(access_across_slots));
            *rel = off - s->off;
            return V->active_slots[i];
        }
    }
    virbuild_fail(e, VIRBUILD_FAILURE(access_outside_slots));
}

VPRIV uint32_t virbuild_slot_address(codegen_context *e, uint32_t s,
                                     int64_t rel)
{
    uint32_t incoming = e->vir_builder->slots[s].incoming_object;
    if (incoming) {
        if (!rel)
            return incoming;
        return virbuild_insn_append(
            e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, incoming,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, rel), 0);
    }
    return virbuild_constant_make(
        e, vir::VIR_OP_SLOTADDR, vir::VIR_TYPE_PTR, s,
        static_cast<uint32_t>(rel),
        static_cast<uint32_t>(static_cast<uint64_t>(rel) >> 32));
}

/*
 * A store through a pointer, a call or a barrier: what the store table knows of the
 * frame is gone.  Not only of slots whose address has been taken so far: the walk is
 * in text order, and a loop can run this code after an address taken further down
 * (x = i; *p = 1; s += x; p = &x;).  A slot whose address is never taken is promoted
 * afterwards (virbuild_slots_promote, with the whole function's uses), so its loads go anyway.
 */
VPRIV void virbuild_store_table_clear(codegen_context *e, bool exposed_only)
{
    (void)exposed_only;
    e->vir_builder->store_count = 0;
}

/* the address of l (a ptr value); *slot: the slot (VIRBUILD_BLOCK_NONE: not a frame access), *rel its offset */
static uint32_t virbuild_address_make(codegen_context *e,
                                      const codegen_lvalue *l, uint64_t size,
                                      uint32_t *slot, int64_t *rel)
{
    *slot = VIRBUILD_BLOCK_NONE;
    switch (l->kind) {
    case CODEGEN_LVALUE_FRAME: {
        uint32_t s = virbuild_slot_find(e, l->offset, size, rel);
        if (!e->vir_builder->slots[s].incoming_object)
            *slot = s;
        return virbuild_slot_address(e, s, *rel);
    }
    case CODEGEN_LVALUE_SYMBOL:
        codegen_reference_note(e, l->reference);
        return virbuild_constant_make(
            e, vir::VIR_OP_SYMADDR, vir::VIR_TYPE_PTR, l->reference,
            static_cast<uint32_t>(l->offset),
            static_cast<uint32_t>(static_cast<uint64_t>(l->offset) >> 32));
    case CODEGEN_LVALUE_REGISTER: {
        virbuild_context *V = e->vir_builder;
        uint32_t b =
            virbuild_register_read(e, l->register_number, vir::VIR_TYPE_PTR);
        const vir::Insn *k = &V->insns[b].insn;

        /* a register holding a slot's address: that slot, as a frame access
           (the store table then knows what it holds: a record result stored
           by a call and loaded back to be returned) */
        if (k->op == vir::VIR_OP_SLOTADDR && !V->slots[k->a].incoming_object) {
            int64_t at =
                static_cast<int64_t>(static_cast<uint64_t>(k->b) |
                                     static_cast<uint64_t>(k->c) << 32) +
                l->offset;

            if (at >= 0 &&
                static_cast<uint64_t>(at) + size <= V->slots[k->a].size) {
                *slot = k->a;
                *rel = at;
                return virbuild_slot_address(e, k->a, at);
            }
        }
        if (!l->offset)
            return b;
        return virbuild_insn_append(
            e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, b,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64, l->offset), 0);
    }
    default:
        virbuild_fail(e, VIRBUILD_FAILURE(unsupported_lvalue_kind));
    }
}

VPRIV uint32_t virbuild_integer_log2(uint64_t x)
{
    uint32_t k = 0;
    while (x > 1)
        x >>= 1, k++;
    return k;
}

VPRIV uint32_t virbuild_memory_flags_make(int size, uint32_t align, bool sgn)
{
    uint32_t w = virbuild_integer_log2(static_cast<uint64_t>(size)),
             a = align ? virbuild_integer_log2(align & -align) : 0;

    if (a > 15)
        a = 15;
    return w | (sgn ? vir::VIR_INSN_FLAG_MS : 0) | a << 4;
}

/* the variable of a local (CODEGEN_LVALUE_VARIABLE): its type */
static uint32_t virbuild_lvalue_type(codegen_context *e,
                                     const codegen_lvalue *l)
{
    return e->vir_builder
        ->variable_types[l->reference - VIRBUILD_LOCAL_VARIABLE_FIRST];
}

VPRIV void virbuild_load(codegen_context *e, int rd, const codegen_lvalue *l,
                         int size, bool sgn)
{
    virbuild_context *V = e->vir_builder;
    bool f = rd >= VIRBUILD_FLOAT_REGISTER_FIRST;
    uint32_t ty, slot, a, v;
    int64_t rel;

    if (l->is_bitfield)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_field_lvalue));
    if (l->kind == CODEGEN_LVALUE_VARIABLE) {
        v = virbuild_variable_read(e, l->reference, V->current_block,
                                   virbuild_lvalue_type(e, l));
        if (f && size == 2) /* a half: an i32 (SPEC-vir.md 7.6) */
            v = virbuild_value_convert(e, v, vir::VIR_TYPE_I32);
        else if (f)
            v = virbuild_value_convert(
                e, v, size == 4 ? vir::VIR_TYPE_F32 : vir::VIR_TYPE_F64);
        virbuild_register_write(e, rd, v);
        return;
    }
    if (f) {
        if (size == 2) {
            ty = vir::VIR_TYPE_I32;
        } else if (size == 4) {
            ty = vir::VIR_TYPE_F32;
        } else if (size == 8) {
            ty = vir::VIR_TYPE_F64;
        } else {
            ty = 0;
        }
    } else {
        if (size == 8) {
            ty = vir::VIR_TYPE_I64;
        } else if (sgn) {
            ty = vir::VIR_TYPE_I64;
        } else {
            ty = vir::VIR_TYPE_I32;
        }
    }
    if (!ty)
        virbuild_fail(e, VIRBUILD_FAILURE(float_load_size));
    a = virbuild_address_make(e, l, static_cast<uint64_t>(size), &slot, &rel);
    if (f && size == 8 && slot != VIRBUILD_BLOCK_NONE &&
        V->slots[slot].size == 8 && V->slots[slot].float32_written) {
        /* the word of a float temporary (a conditional expression's value): the f32 stored in it */
        size = 4, ty = vir::VIR_TYPE_F32;
        a = virbuild_address_make(e, l, 4, &slot, &rel);
    }
    if (slot != VIRBUILD_BLOCK_NONE && !e->volatile_untag_depth &&
        !V->slots[slot]
             .is_pinned) { /* the value last stored here, in this block (not volatile) */
        for (uint32_t i = V->store_count; i-- > 0;) {
            virbuild_store_entry *s = &V->stores[i];

            if (s->slot == slot && s->offset == V->slots[slot].off + rel &&
                s->size == size) {
                uint32_t x = s->v, xt = virbuild_value_type(e, x);

                if (!f && size < 8 && xt != vir::VIR_TYPE_F32 &&
                    xt !=
                        vir::
                            VIR_TYPE_F64) { /* the low bytes, extended as a load would */
                    uint32_t selected;
                    if (size == 4 && !sgn) {
                        selected = vir::VIR_TYPE_I32;
                    } else {
                        selected = vir::VIR_TYPE_I64;
                    }
                    x = virbuild_value_convert(e, x, selected);
                    if (size < 4 || sgn)
                        x = virbuild_insn_append(
                            e, vir::VIR_OP_EXT, virbuild_value_type(e, x),
                            virbuild_integer_log2(static_cast<uint64_t>(size)) |
                                (sgn ? vir::VIR_INSN_FLAG_MS : 0),
                            x, 0, 0);
                } else {
                    x = virbuild_value_convert(e, x, ty);
                }
                virbuild_register_write(e, rd, x);
                return;
            }
        }
        V->slots[slot].loads++;
    }
    v = virbuild_insn_append(
        e, vir::VIR_OP_LOAD, ty,
        virbuild_memory_flags_make(size, l->align, !f && sgn && size < 8) |
            (e->volatile_untag_depth ? vir::VIR_INSN_FLAG_VOL : 0),
        a, 0, 0);
    if (slot != VIRBUILD_BLOCK_NONE)
        V->insns[v].slot_plus_one =
            slot + 1; /* (which slot: for the dead-store pass) */
    virbuild_register_write(e, rd, v);
}

/* value v stored as size bytes: the type a store of it has */
static uint32_t virbuild_store_type(codegen_context *e, uint32_t v, int size)
{
    uint32_t t = virbuild_value_type(e, v);

    if (t == vir::VIR_TYPE_F32 || t == vir::VIR_TYPE_F64) {
        if (size == 4) {
            return vir::VIR_TYPE_F32;
        } else if (size == 8) {
            return vir::VIR_TYPE_F64;
        } else {
            return 0;
        }
    }
    if (size == 8) {
        if (t == vir::VIR_TYPE_PTR) {
            return vir::VIR_TYPE_PTR;
        } else {
            return vir::VIR_TYPE_I64;
        }
    }
    return vir::VIR_TYPE_I32;
}

VPRIV void virbuild_store(codegen_context *e, int rs, const codegen_lvalue *l,
                          int size)
{
    virbuild_context *V = e->vir_builder;
    uint32_t v = virbuild_register_read_raw(e, rs), ty, slot, a;
    int64_t rel;

    if (rs >= VIRBUILD_FLOAT_REGISTER_FIRST && rs < VIRBUILD_REGISTER_NONE)
        V->float_products[rs - VIRBUILD_FLOAT_REGISTER_FIRST] =
            0; /* (an assignment's value is not the product any more, as clang) */
    if (l->is_bitfield)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_field_lvalue));
    if (l->kind == CODEGEN_LVALUE_VARIABLE) {
        uint32_t lt = virbuild_lvalue_type(e, l);

        if (lt == vir::VIR_TYPE_F32 || lt == vir::VIR_TYPE_F64)
            v = virbuild_value_convert(e, v, lt);
        else {
            uint32_t selected;
            if (size == 8) {
                if (lt == vir::VIR_TYPE_PTR) {
                    selected = vir::VIR_TYPE_PTR;
                } else {
                    selected = vir::VIR_TYPE_I64;
                }
            } else {
                selected = vir::VIR_TYPE_I32;
            }
            v = virbuild_value_convert(e, v, selected);
            if (size <
                4) /* the local's value is always its type's (normalized) */
                v = virbuild_insn_append(
                    e, vir::VIR_OP_EXT, vir::VIR_TYPE_I32,
                    virbuild_integer_log2(static_cast<uint64_t>(size)) |
                        (V->variable_is_signed[l->reference -
                                               VIRBUILD_LOCAL_VARIABLE_FIRST]
                             ? vir::VIR_INSN_FLAG_MS
                             : 0),
                    v, 0, 0);
            v = virbuild_value_convert(e, v, lt);
        }
        virbuild_variable_write(e, l->reference, V->current_block, v);
        return;
    }
    {
        bool fw = size == 8 && virbuild_value_type(e, v) == vir::VIR_TYPE_F32;

        if (fw)
            size =
                4; /* (a float's word in an argument or temporary slot: its low 4 bytes) */
        ty = virbuild_store_type(e, v, size);
        if (!ty)
            virbuild_fail(e, VIRBUILD_FAILURE(float_store_size));
        a = virbuild_address_make(e, l, static_cast<uint64_t>(size), &slot,
                                  &rel);
        if (slot != VIRBUILD_BLOCK_NONE && V->slots[slot].size == 8 &&
            (fw || size == 8))
            V->slots[slot].float32_written =
                fw; /* (what a load of the word into a float name reads back) */
    }
    v = virbuild_value_convert(e, v, ty);
    {
        uint32_t s = virbuild_insn_append(
            e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID,
            virbuild_memory_flags_make(size, l->align, false) |
                (e->volatile_untag_depth ? vir::VIR_INSN_FLAG_VOL : 0),
            a, v, 0);

        if (slot != VIRBUILD_BLOCK_NONE)
            V->insns[s].slot_plus_one = slot + 1;
    }
    if (slot != VIRBUILD_BLOCK_NONE) {
        /* the bytes it covers are this value now */
        int64_t at = V->slots[slot].off + rel; /* (its frame offset) */

        for (uint32_t i = 0; i < V->store_count; i++)
            if (V->stores[i].slot == slot && V->stores[i].offset < at + size &&
                at < V->stores[i].offset + V->stores[i].size)
                V->stores[i--] = V->stores[--V->store_count];
        VIRBUILD_ARRAY_GROW(V->stores, V->store_count, V->store_capacity, 1);
        V->stores[V->store_count++] =
            VCC_LITERAL(virbuild_store_entry, slot, at, size, v);
    } else {
        virbuild_store_table_clear(
            e, true); /* through a pointer: any exposed slot */
    }
}

/* the vector of type vt loaded from the address in register r */
VPRIV uint32_t virbuild_vector_load(codegen_context *e, uint32_t vt, int lane,
                                    int r, int at)
{
    uint32_t flags =
        virbuild_memory_flags_make(lane, static_cast<uint32_t>(lane), false);
    uint32_t a = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);

    if (at) {
        vir::Insn base = e->vir_builder->insns[a].insn;
        if (base.op == vir::VIR_OP_SLOTADDR) {
            uint64_t offset = static_cast<uint64_t>(base.c) << 32 | base.b;
            a = virbuild_slot_address(e, base.a,
                                      static_cast<int64_t>(offset) +
                                          static_cast<int64_t>(at));
        } else {
            a = virbuild_insn_append(
                e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, a,
                virbuild_constant_integer(e, vir::VIR_TYPE_I64, at), 0);
        }
    }
    return virbuild_insn_append(e, vir::VIR_OP_LOAD, vt, flags, a, 0, 0);
}

/* v, a vector of type ty, stored at *d */
namespace
{
/* a vector load's or store's width: its lane's (SPEC-vir.md 7.5.1, 7.5.1a) */
int virbuild_vector_lane_width(uint32_t ty)
{
    if (ty == vir::VIR_TYPE_I16X8)
        return 2;
    return static_cast<int>(vir::type_size(vir::type_element(ty)));
}
} // namespace

VPRIV void virbuild_vector_store(codegen_context *e, uint32_t v, uint32_t ty,
                                 const codegen_lvalue *d)
{
    virbuild_context *V = e->vir_builder;
    uint32_t slot;
    int64_t rel;
    uint32_t to = virbuild_address_make(e, d, vir::type_size(ty), &slot, &rel);

    /* what was known of the slot's bytes is forgotten */
    if (slot != VIRBUILD_BLOCK_NONE)
        V->slots[slot].exposed = 1;
    /* (the width is the value's lanes': an f32x4 from a float operation
       stored as i64x2 bits is still four floats) */
    uint32_t vt = V->insns[v].insn.type;
    uint32_t width = 8;
    if (vir::type_is_vector(vt))
        width = vir::type_size(vir::type_element(vt));
    if (vt == vir::VIR_TYPE_I16X8)
        width = 2;
    virbuild_insn_append(
        e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID,
        virbuild_memory_flags_make(static_cast<int>(width), 8, false), to, v,
        0);
    virbuild_store_table_clear(e, true);
}

/* *d = x op y (code VIR_OP_X86's instruction) */
static void virbuild_vector_result(codegen_context *e, uint32_t op,
                                   uint32_t code, uint32_t vt, int lane,
                                   uint32_t x, uint32_t y,
                                   const codegen_lvalue *d)
{
    virbuild_context *V = e->vir_builder;
    uint32_t flags =
        virbuild_memory_flags_make(lane, static_cast<uint32_t>(lane), false);
    uint32_t value = virbuild_insn_append(e, op, vt, 0, x, y, code);
    uint32_t slot;
    int64_t rel;
    uint32_t at = virbuild_address_make(e, d, vir::type_size(vt), &slot, &rel);

    /* what was known of the slot's bytes is forgotten */
    if (slot != VIRBUILD_BLOCK_NONE)
        V->slots[slot].exposed = 1;
    virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, flags, at,
                         value, 0);
    virbuild_store_table_clear(e, true);
}

/* *d = vpdpbusd of the vectors of type vt at r[0] (the sums), r[1] and r[2] */
VPRIV void virbuild_vector_dot(codegen_context *e, uint32_t vt, const int *r,
                               const codegen_lvalue *d)
{
    uint32_t value[3];

    for (int i = 0; i < 3; i++)
        value[i] = virbuild_vector_load(e, vt, 8, r[i], 0);
    virbuild_context *V = e->vir_builder;
    uint32_t flags =
        virbuild_memory_flags_make(virbuild_vector_lane_width(vt), 8, false);
    uint32_t sum = virbuild_insn_append(e, vir::VIR_OP_X86_DOT, vt, 0, value[0],
                                        value[1], value[2]);
    uint32_t slot;
    int64_t rel;
    uint32_t to = virbuild_address_make(e, d, vir::type_size(vt), &slot, &rel);

    if (slot != VIRBUILD_BLOCK_NONE)
        V->slots[slot].exposed = 1;
    virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, flags, to,
                         sum, 0);
    virbuild_store_table_clear(e, true);
}

/* *d = *ra op *rb, op a VIR operation on the vector type vt (code its third
   operand): the operands loaded as values, the result stored (a vector load or
   store moves 16 bytes and its width is the lane's, SPEC-vir 7.5.1).  rb < 0:
   one operand */
VPRIV void virbuild_vector_binary(codegen_context *e, uint32_t op,
                                  uint32_t code, uint32_t vt, int lane, int ra,
                                  int rb, const codegen_lvalue *d, int at)
{
    uint32_t x = virbuild_vector_load(e, vt, lane, ra, at);
    uint32_t y = x;

    if (rb >= 0)
        y = virbuild_vector_load(e, vt, lane, rb, at);
    virbuild_vector_result(e, op, code, vt, lane, x, y, d);
}

/* a shuffle of the vectors at ra and rb (x64_x86_shuffle's instructions) */
VPRIV void virbuild_vector_shuffled(codegen_context *e,
                                    const x64_x86_shuffle *s, int ra, int rb,
                                    const codegen_lvalue *d)
{
    int operand[2] = {ra, rb};
    uint32_t value[2] = {0, 0};
    int count = 1;

    if (s->second >= 0)
        count = 2;
    for (int i = 0; i < count; i++) {
        int from = s->first;
        if (i)
            from = s->second;
        value[i] =
            virbuild_vector_load(e, vir::VIR_TYPE_I64X2, 8, operand[from], 0);
        for (int k = 0; k < s->steps; k++)
            value[i] =
                virbuild_insn_append(e, vir::VIR_OP_X86, vir::VIR_TYPE_I64X2, 0,
                                     value[i], value[i], s->before[i][k]);
    }
    if (count == 1)
        value[1] = value[0];
    virbuild_vector_result(e, vir::VIR_OP_X86, s->code, vir::VIR_TYPE_I64X2, 8,
                           value[0], value[1], d);
}

/* ... the second operand the scalar in register rs: in every lane of `size`
   bytes (splat), or in lane 0 of 32-bit lanes with the rest zero (a shift's
   count) */
VPRIV void virbuild_vector_scalar(codegen_context *e, uint32_t op,
                                  uint32_t code, uint32_t vt, int lane, int ra,
                                  int rs, unsigned size, bool splat,
                                  const codegen_lvalue *d, int at)
{
    uint32_t x = virbuild_vector_load(e, vt, lane, ra, at);
    uint32_t y = 0;

    if (splat && size == 8) {
        uint32_t s = virbuild_register_read(e, rs, vir::VIR_TYPE_I64);
        y = virbuild_insn_append(e, vir::VIR_OP_VSPLAT, vir::VIR_TYPE_I64X2, 0,
                                 s, 0, 0);
    } else {
        uint32_t s = virbuild_register_read(e, rs, vir::VIR_TYPE_I32);
        if (splat && size < 4) {
            /* the byte or word repeated through 32 bits */
            int64_t low = 0xffff, every = 0x10001;
            if (size == 1)
                low = 0xff, every = 0x01010101;
            s = virbuild_insn_append(
                e, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0, s,
                virbuild_constant_integer(e, vir::VIR_TYPE_I32, low), 0);
            s = virbuild_insn_append(
                e, vir::VIR_OP_MUL, vir::VIR_TYPE_I32, 0, s,
                virbuild_constant_integer(e, vir::VIR_TYPE_I32, every), 0);
        }
        if (splat) {
            y = virbuild_insn_append(e, vir::VIR_OP_VSPLAT, vir::VIR_TYPE_I32X4,
                                     0, s, 0, 0);
        } else {
            uint32_t zero = virbuild_insn_append(
                e, vir::VIR_OP_VSPLAT, vir::VIR_TYPE_I32X4, 0,
                virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0), 0, 0);
            y = virbuild_insn_append(e, vir::VIR_OP_VINSERT,
                                     vir::VIR_TYPE_I32X4, 0, zero, s, 0);
        }
    }
    virbuild_vector_result(e, op, code, vt, lane, x, y, d);
}

/* the address `at` bytes (a value) past the address in register r */
static uint32_t virbuild_address_plus(codegen_context *e, int r, uint32_t at)
{
    uint32_t a = virbuild_register_read(e, r, vir::VIR_TYPE_PTR);

    return virbuild_insn_append(e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, a,
                                at, 0);
}

static uint32_t virbuild_dword_load(codegen_context *e, int r, uint32_t at)
{
    return virbuild_insn_append(e, vir::VIR_OP_LOAD, vir::VIR_TYPE_I32,
                                virbuild_memory_flags_make(4, 4, false),
                                virbuild_address_plus(e, r, at), 0, 0);
}

static uint32_t virbuild_integer(codegen_context *e, uint32_t type, int64_t k)
{
    return virbuild_constant_integer(e, type, k);
}

/* movmskps of eight lanes at ra: the sign bit of lane i as bit i */
VPRIV uint32_t virbuild_vector_sign_bits(codegen_context *e, int ra)
{
    uint32_t bits = virbuild_integer(e, vir::VIR_TYPE_I32, 0);

    for (int i = 0; i < 8; i++) {
        uint32_t lane = virbuild_dword_load(
            e, ra, virbuild_integer(e, vir::VIR_TYPE_I64, 4 * i));
        uint32_t sign = virbuild_insn_append(
            e, vir::VIR_OP_LSHR, vir::VIR_TYPE_I32, 0, lane,
            virbuild_integer(e, vir::VIR_TYPE_I32, 31), 0);
        uint32_t placed =
            virbuild_insn_append(e, vir::VIR_OP_SHL, vir::VIR_TYPE_I32, 0, sign,
                                 virbuild_integer(e, vir::VIR_TYPE_I32, i), 0);
        bits = virbuild_insn_append(e, vir::VIR_OP_OR, vir::VIR_TYPE_I32, 0,
                                    bits, placed, 0);
    }
    return bits;
}

/* vpermd: lane i of d is the lane of ra that lane i of rb numbers */
VPRIV void virbuild_vector_permute(codegen_context *e, int ra, int rb,
                                   const codegen_lvalue *d)
{
    virbuild_context *V = e->vir_builder;
    uint32_t flags = virbuild_memory_flags_make(4, 4, false);

    for (int i = 0; i < 8; i++) {
        uint32_t index = virbuild_dword_load(
            e, rb, virbuild_integer(e, vir::VIR_TYPE_I64, 4 * i));
        index = virbuild_insn_append(
            e, vir::VIR_OP_AND, vir::VIR_TYPE_I32, 0, index,
            virbuild_integer(e, vir::VIR_TYPE_I32, 7), 0);
        index = virbuild_insn_append(
            e, vir::VIR_OP_SHL, vir::VIR_TYPE_I32, 0, index,
            virbuild_integer(e, vir::VIR_TYPE_I32, 2), 0);
        uint32_t value = virbuild_dword_load(
            e, ra,
            virbuild_insn_append(e, vir::VIR_OP_EXT, vir::VIR_TYPE_I64, 2,
                                 index, 0, 0));
        codegen_lvalue to = *d;
        to.offset += 4 * i;
        uint32_t slot;
        int64_t rel;
        uint32_t at = virbuild_address_make(e, &to, 4, &slot, &rel);
        if (slot != VIRBUILD_BLOCK_NONE)
            V->slots[slot].exposed = 1;
        virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, flags,
                             at, value, 0);
    }
    virbuild_store_table_clear(e, true);
}

/* *d = the 16 bytes at `at` past the address in register ra */
VPRIV void virbuild_vector_half(codegen_context *e, int ra, int at,
                                const codegen_lvalue *d)
{
    virbuild_context *V = e->vir_builder;
    uint32_t value = virbuild_vector_load(e, vir::VIR_TYPE_I64X2, 8, ra, at);
    uint32_t slot;
    int64_t rel;
    uint32_t to = virbuild_address_make(e, d, 16, &slot, &rel);

    if (slot != VIRBUILD_BLOCK_NONE)
        V->slots[slot].exposed = 1;
    virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID,
                         virbuild_memory_flags_make(8, 8, false), to, value, 0);
    virbuild_store_table_clear(e, true);
}

VPRIV int virbuild_laddr(codegen_context *e, const codegen_lvalue *l)
{
    virbuild_context *V = e->vir_builder;
    uint32_t slot, a;
    int64_t rel;
    int r;

    if (l->kind == CODEGEN_LVALUE_VARIABLE ||
        l->kind == CODEGEN_LVALUE_LOCAL_REGISTER)
        virbuild_fail(e, VIRBUILD_FAILURE(register_variable_address));
    a = virbuild_address_make(e, l, 1, &slot, &rel);
    /* (the store table stays: a store through this address is a store to
       the slot (virbuild_address_make), and every other write through a
       pointer, a copy, a call or an atomic, clears it) */
    if (slot != VIRBUILD_BLOCK_NONE)
        V->slots[slot].exposed = 1;
    if (l->kind == CODEGEN_LVALUE_REGISTER) {
        r = static_cast<int>(l->register_number);
    } else {
        r = virbuild_treg(e);
    }
    virbuild_register_write(e, r, a);
    return r;
}

static uint32_t virbuild_copy_high_word(codegen_context *e, uint32_t value)
{
    vir::Insn base = e->vir_builder->insns[value].insn;
    if (base.op == vir::VIR_OP_SLOTADDR) {
        uint64_t offset = static_cast<uint64_t>(base.c) << 32 | base.b;
        return virbuild_slot_address(e, base.a,
                                     static_cast<int64_t>(offset + 8));
    }
    return virbuild_insn_append(
        e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, value,
        virbuild_constant_integer(e, vir::VIR_TYPE_I64, 8), 0);
}

/* the VIR type of a 16-byte vector type (of lanes VIR has no type for: two
   of 64 bits, which only copies see) and the lane's bytes */
VPRIV uint32_t virbuild_vector_type(codegen_context *e,
                                    cc::ast_qualified_type vt, int *lane)
{
    cc::Context *c = e->compile_context;
    cc::ast_qualified_type element = T(c, vt)->base;
    int size = static_cast<int>(codegen_type_size(c, element));

    *lane = 8;
    if (size == 4) {
        *lane = 4;
        if (codegen_type_is_float(c, element))
            return vir::VIR_TYPE_F32X4;
        return vir::VIR_TYPE_I32X4;
    }
    if (size == 8 && codegen_type_is_float(c, element))
        return vir::VIR_TYPE_F64X2;
    return vir::VIR_TYPE_I64X2;
}

/* the type of a 32- or 64-byte value the function being built may hold in one
 * register (AVX2, AVX-512BW), else VIR_TYPE_VOID */
VPRIV uint32_t virbuild_wide_type(codegen_context *e, uint64_t bytes)
{
    cc::Context *c = e->compile_context;

    if (!CODEGEN_IS_X64(c) || (bytes != 32 && bytes != 64))
        return vir::VIR_TYPE_VOID;
    unsigned feature = X86_FEATURE_AVX2;
    uint32_t type = vir::VIR_TYPE_I64X4;

    if (bytes == 64) {
        feature = X86_FEATURE_AVX512BW;
        type = vir::VIR_TYPE_I64X8;
    }
    if (!x86_feature_has(
            cc::x86_features_get(c, e->walk_state->function_symbol), feature))
        return vir::VIR_TYPE_VOID;
    return type;
}

VPRIV void virbuild_copy(codegen_context *e, int rdst, int rsrc, uint64_t n)
{
    uint32_t d = virbuild_register_read(e, rdst, vir::VIR_TYPE_PTR),
             s = virbuild_register_read(e, rsrc, vir::VIR_TYPE_PTR);

    uint32_t wide = virbuild_wide_type(e, n);

    if ((n == 16 || wide) && e->copied_vector && !e->volatile_untag_depth &&
        CODEGEN_IS_X64(e->compile_context) &&
        codegen_type_size(e->compile_context, e->copied_vector) == n &&
        !codegen_type_is_bool_vector(e->compile_context, e->copied_vector)) {
        /* a vector: one value, which slot promotion can keep in a register */
        int lane = 0;
        uint32_t type = virbuild_vector_type(e, e->copied_vector, &lane);

        if (wide) {
            type = wide;
            lane = 8;
        }
        uint32_t fl = virbuild_memory_flags_make(
            lane, static_cast<uint32_t>(lane), false);

        virbuild_insn_append(
            e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, fl, d,
            virbuild_insn_append(e, vir::VIR_OP_LOAD, type, fl, s, 0, 0), 0);
    } else if (e->copied_vector && !e->volatile_untag_depth &&
               CODEGEN_IS_X64(e->compile_context) && n > 64 && n <= 512 &&
               !codegen_type_is_bool_vector(e->compile_context,
                                            e->copied_vector) &&
               codegen_type_size(e->compile_context, e->copied_vector) == n &&
               (virbuild_wide_type(e, 64) || virbuild_wide_type(e, 32)) &&
               n % 32 == 0 && (!virbuild_wide_type(e, 64) || n % 64 == 0)) {
        /* a vector of several registers: each register's worth in turn */
        uint64_t chunk = 32;
        uint32_t type = virbuild_wide_type(e, 32);

        if (virbuild_wide_type(e, 64)) {
            chunk = 64;
            type = virbuild_wide_type(e, 64);
        }
        uint32_t fl = virbuild_memory_flags_make(8, 8, false);

        /* (every part is read before any is written: the two may overlap) */
        uint32_t part[8];
        uint32_t count = static_cast<uint32_t>(n / chunk);

        for (uint32_t k = 0; k < count; k++) {
            uint32_t from = s;

            if (k)
                from = virbuild_insn_append(
                    e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, s,
                    virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                              static_cast<int64_t>(k * chunk)),
                    0);
            part[k] =
                virbuild_insn_append(e, vir::VIR_OP_LOAD, type, fl, from, 0, 0);
        }
        for (uint32_t k = 0; k < count; k++) {
            uint32_t to = d;

            if (k)
                to = virbuild_insn_append(
                    e, vir::VIR_OP_PTRADD, vir::VIR_TYPE_PTR, 0, d,
                    virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                              static_cast<int64_t>(k * chunk)),
                    0);
            virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, fl,
                                 to, part[k], 0);
        }
    } else if (n == 1 || n == 2 || n == 4 ||
               n ==
                   8) { /* one load and store (memcpy(&u, &d, 8)): promotable */
        uint32_t fl = virbuild_memory_flags_make(static_cast<int>(n), 1, false);

        uint32_t selected;
        if (n == 8) {
            selected = vir::VIR_TYPE_I64;
        } else {
            selected = vir::VIR_TYPE_I32;
        }
        virbuild_insn_append(
            e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, fl, d,
            virbuild_insn_append(e, vir::VIR_OP_LOAD, selected, fl, s, 0, 0),
            0);
    } else if (n == 16 && !e->volatile_untag_depth &&
               (e->vir_builder->insns[s].insn.op == vir::VIR_OP_SLOTADDR ||
                e->vir_builder->insns[d].insn.op == vir::VIR_OP_SLOTADDR)) {
        /* A local on either side can become two SSA fields. Read both
		 * words before writing either, including for self-assignment. */
        uint32_t fl = virbuild_memory_flags_make(8, 1, false);
        uint32_t sh = virbuild_copy_high_word(e, s),
                 dh = virbuild_copy_high_word(e, d);
        uint32_t lo = virbuild_insn_append(e, vir::VIR_OP_LOAD,
                                           vir::VIR_TYPE_I64, fl, s, 0, 0);
        uint32_t hi = virbuild_insn_append(e, vir::VIR_OP_LOAD,
                                           vir::VIR_TYPE_I64, fl, sh, 0, 0);

        virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, fl, d,
                             lo, 0);
        virbuild_insn_append(e, vir::VIR_OP_STORE, vir::VIR_TYPE_VOID, fl, dh,
                             hi, 0);
    } else {
        virbuild_insn_append(
            e, vir::VIR_OP_MEMCPY, vir::VIR_TYPE_VOID, 0, d, s,
            virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                      static_cast<int64_t>(n)));
    }
    virbuild_store_table_clear(e, true);
}

VPRIV void virbuild_zero(codegen_context *e, int rdst, uint64_t n)
{
    uint32_t d = virbuild_register_read(e, rdst, vir::VIR_TYPE_PTR);

    virbuild_insn_append(e, vir::VIR_OP_MEMSET, vir::VIR_TYPE_VOID, 0, d,
                         virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0),
                         virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                                   static_cast<int64_t>(n)));
    virbuild_store_table_clear(e, true);
}

/* ---------------- locals ---------------- */

VPRIV void virbuild_locals_begin(codegen_context *e, uint32_t s)
{
    (void)e, (void)s;
}

static uint32_t virbuild_local_hash(uint32_t sym, uint32_t inst)
{
    return static_cast<uint32_t>((static_cast<uint64_t>(sym) << 32 | inst) *
                                     0x9e3779b97f4a7c15ull >>
                                 40);
}

/* every eligible scalar local is a variable, keyed by (symbol, inline copy) */
/* the function being built calls __builtin_setjmp (CODEGEN_NODE_BUILTIN_SETJMP) */
namespace codegen
{
VPRIV bool virbuild_function_has_builtin_setjmp(codegen_context *e)
{
    const cc::Context *c = e->compile_context;

    return (e->unit->node_flags[c->syms[e->walk_state->function_symbol].body] &
            CODEGEN_NODE_BUILTIN_SETJMP) != 0;
}
} // namespace codegen

VPRIV bool virbuild_local(codegen_context *e, uint32_t s, codegen_lvalue *l)
{
    virbuild_context *V = e->vir_builder;
    cc::Context *c = e->compile_context;
    cc::ast_qualified_type t = c->syms[s].ty;
    uint32_t ty, inst = e->walk_state->instance, lj;

    /* -O0: every local and parameter stays in its frame slot, as clang's (a debugger finds
       it there, doc/PLAN-debuginfo.md) */
    if (!e->unit->options->opt || !em_local_eligible(e, s) ||
        codegen::virbuild_function_has_builtin_setjmp(e))
        return false;
    if (codegen_type_is_pointer(c, t))
        ty = vir::VIR_TYPE_PTR;
    else if (codegen_type_is_integer(c, t) && !codegen_type_is_wide(c, t) &&
             codegen_type_size(c, t) - 1 < 8) {
        if (codegen_type_size(c, t) == 8) {
            ty = vir::VIR_TYPE_I64;
        } else {
            ty = vir::VIR_TYPE_I32;
        }
    } else if (KIND(c, t) == cc::AST_TYPE_FLOAT)
        ty = vir::VIR_TYPE_F32;
    else if (KIND(c, t) == cc::AST_TYPE_DOUBLE)
        ty = vir::VIR_TYPE_F64;
    else if (KIND(c, t) == cc::AST_TYPE_FLOAT16 ||
             KIND(c, t) == cc::AST_TYPE_BFLOAT16)
        ty = vir::VIR_TYPE_I32; /* (a half's bits, SPEC-vir.md 7.6) */
    else
        return false;
    if ((V->location_count + 1) * 2 >
        V->local_hash_capacity) { /* (a function with everything inlined has thousands) */
        uint32_t nc;
        if (V->local_hash_capacity) {
            nc = V->local_hash_capacity * 2;
        } else {
            nc = 256;
        }

        if (nc > V->local_hash_allocated) {
            free(V->local_hash);
            V->local_hash =
                static_cast<uint32_t *>(malloc(nc * sizeof *V->local_hash));
            if (!V->local_hash) {
                V->local_hash_capacity = V->local_hash_allocated = 0;
                virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
            }
            V->local_hash_allocated = nc;
        }
        memset(V->local_hash, 0, nc * sizeof *V->local_hash);
        V->local_hash_capacity = nc;
        for (uint32_t i = 0; i < V->location_count; i++) {
            uint32_t j = virbuild_local_hash(V->locations[i].symbol,
                                             V->locations[i].instance) &
                         (nc - 1);

            while (V->local_hash[j])
                j = (j + 1) & (nc - 1);
            V->local_hash[j] = i + 1;
        }
    }
    lj = virbuild_local_hash(s, inst) & (V->local_hash_capacity - 1);
    for (; V->local_hash[lj]; lj = (lj + 1) & (V->local_hash_capacity - 1)) {
        uint32_t i = V->local_hash[lj] - 1;

        if (V->locations[i].symbol == s && V->locations[i].instance == inst) {
            *l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_VARIABLE,
                             .align = codegen_symbol_alignment(c, s),
                             .reference = VIRBUILD_LOCAL_VARIABLE_FIRST + i);
            return true;
        }
    }
    /* (past the limit a new local stays in its slot) */
    if (V->location_count >= codegen::virbuild_local_variable_max(e))
        return false;
    V->local_hash[lj] = V->location_count + 1;
    VIRBUILD_ARRAY_GROW(V->locations, V->location_count, V->location_capacity,
                        1);
    VIRBUILD_ARRAY_GROW(V->variable_types, V->location_count,
                        V->variable_type_capacity, 1);
    VIRBUILD_ARRAY_GROW(V->variable_is_signed, V->location_count,
                        V->variable_is_signed_capacity, 1);
    V->locations[V->location_count] = VCC_LITERAL(virbuild_location, s, inst);
    V->variable_types[V->location_count] = static_cast<uint8_t>(ty);
    V->variable_is_signed[V->location_count] =
        codegen_type_is_integer(c, t) && codegen_type_is_signed(c, t);
    *l = VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_VARIABLE,
                     .align = codegen_symbol_alignment(c, s),
                     .reference =
                         VIRBUILD_LOCAL_VARIABLE_FIRST + V->location_count);
    V->location_count++;
    return true;
}

/* a local declared without an initializer: a value from an earlier pass through its scope
 * (a loop's) is not its value, so its variable or slot gets a definition here and a promoted
 * local is not carried around the loop.  (The value is 0: virbuild_undefined_value.)  In a slot, a memset
 * marked VIRBUILD_MEMSET_LIFETIME_FLAG: promotion takes it as zero stores, emission drops it. */
VPRIV void virbuild_undecl(codegen_context *e, const codegen_lvalue *l,
                           uint64_t size)
{
    virbuild_context *V = e->vir_builder;
    uint32_t slot, a, m;
    int64_t rel;

    if (l->kind == CODEGEN_LVALUE_VARIABLE) {
        virbuild_variable_write(
            e, l->reference, V->current_block,
            virbuild_undefined_value(e, virbuild_lvalue_type(e, l)));
        return;
    }
    if (l->kind != CODEGEN_LVALUE_FRAME || !size || size > INT32_MAX)
        return;
    a = virbuild_address_make(e, l, size, &slot, &rel);
    if (slot == VIRBUILD_BLOCK_NONE)
        return;
    m = virbuild_insn_append(
        e, vir::VIR_OP_MEMSET, vir::VIR_TYPE_VOID,
        VIRBUILD_MEMSET_LIFETIME_FLAG, a,
        virbuild_constant_integer(e, vir::VIR_TYPE_I32, 0),
        virbuild_constant_integer(e, vir::VIR_TYPE_I64,
                                  static_cast<int64_t>(size)));
    V->insns[m].slot_plus_one = slot + 1;
    for (uint32_t i = 0; i < V->store_count;
         i++) /* (what store forwarding knew of these bytes) */
        if (V->stores[i].slot == slot &&
            V->stores[i].offset < l->offset + static_cast<int64_t>(size) &&
            l->offset < V->stores[i].offset + V->stores[i].size)
            V->stores[i--] = V->stores[--V->store_count];
}
