/* The walker's lowering interface for memory: frame slots, loads and stores, locals. */
#include <algorithm>
#include <array>
#include "arch/wasm/features.h"
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "builder.h"
#include "lowering-driver.h"
#include "common/span.h"
#include <algorithm>
namespace codegen
{

/* ---------------- slots and memory ---------------- */

/* -g -O0: the locals noted at the walker's offsets are where the lowering put the VIR slot of
   their pinned slot (offsets: per VIR slot) */
VPRIV void virbuild_debug_locals_place(CodegenContext *e,
                                       const int64_t *offsets)
{
    const VirbuildContext *context = e->vir_builder;

    if (e->debug_locals.empty() || e->unit->options->opt)
        return; /* above -O0 no slot is pinned: the locals are D5's debug values */
    /* a function the front end built: its records name their slots */
    for (const auto &d :
         common::vspan(context->f.debug_values, context->f.debug_value_count))
        if (d.constant.op == vir::Op::Slotaddr &&
            (d.constant.flags & vir::VIR_DEBUG_VALUE_MEMORY))
            for (auto &l : e->debug_locals)
                if (l.symbol == d.variable && !l.is_placed) {
                    l.offset = offsets[d.constant.a];
                    /* (a class passed by invisible reference is a pointer
                       to the C lowering: the slot itself) */
                    cc::Unit *c = e->compile_context;
                    l.is_indirect =
                        d.constant.b != 0 &&
                        KIND(c, SymbolInfo::of(c, l.symbol, false).type) !=
                            cc::AstTypePointer;
                    l.is_placed = true;
                }
    codegen::SlotAtOffset *index = codegen::slots_by_offset(context);

    for (auto &l : e->debug_locals) {
        uint32_t limit = context->slots.size();

        if (l.is_placed || l.is_variable)
            continue;
        if (l.slot_limit && l.slot_limit < limit)
            limit = l.slot_limit;
        uint32_t k = codegen::slot_at_offset_find(
            index, context->slots.size(), l.offset, limit,
            [context](uint32_t q) {
                const VirbuildSlot &s = context->slots[q];

                return s.is_pinned && s.final_slot != VIRBUILD_BLOCK_NONE &&
                       !s.incoming_object;
            });

        if (k != VIRBUILD_BLOCK_NONE) {
            l.offset = offsets[context->slots[k].final_slot];
            l.is_placed = true;
        }
    }
    free(index);
}

VPRIV SlotAtOffset *slots_by_offset(const VirbuildContext *context)
{
    auto *index = static_cast<SlotAtOffset *>(
        malloc((context->slots.size() + 1) * sizeof(SlotAtOffset)));

    if (!index)
        common::out_of_memory();
    for (uint32_t k = 0; k < context->slots.size(); k++)
        index[k] = SlotAtOffset{.off = context->slots[k].off, .slot = k};
    std::sort(index, index + context->slots.size(),
              [](const SlotAtOffset &a, const SlotAtOffset &b) {
                  if (a.off != b.off)
                      return a.off < b.off;
                  return a.slot < b.slot;
              });
    return index;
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
/* the VIR slots made so far (a -g local's slot_limit) */
VPRIV uint32_t virbuild_slot_count(const CodegenContext *e)
{
    return e->vir_builder->slots.size();
}

void virbuild_slots_place(CodegenContext *e, vir::Function *f, int64_t *offsets,
                          int64_t (*allocate)(CodegenContext *e, uint64_t size,
                                              uint32_t align))
{
    const VirbuildContext *context = e->vir_builder;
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

        if ((in->op == vir::Op::Call || in->op == vir::Op::Invoke) &&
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
        uint32_t *align = group + n, groups = 0;
        uint8_t *alone = apart + n, *placed = alone + n, *early = placed + n;

        /* -O0's named locals stay where the source put them, with or without -g
         * (the debugger's view, and -g must not change the code) */
        for (const auto &slot : context->slots)
            if (slot.is_pinned && slot.final_slot < n)
                apart[slot.final_slot] = 1;
        /* (a function the front end built has its pinned flags alone) */
        for (uint32_t k = 0; k < n; k++)
            if (f->slot[k].flags & vir::VirSlotFlagPinned)
                apart[k] = 1;
        groups = vir::slot_colour(f, apart, group, size, align, alone);
        /* a retargeted copy's destination is written before the walker gave
         * it its range, while an earlier owner of those bytes may still be
         * live: not at its walker distance (its own object) */
        for (uint32_t k = 0; k < n; k++)
            if (f->slot[k].flags & vir::VirSlotFlagEarly)
                early[k] = 1;
        /* the slots kept alone that the walker placed: by walker offset, then
         * each run of overlapping ranges as one object */
        uint32_t m = 0;
        for (uint32_t k = 0; k < n; k++)
            if (alone[k] && !apart[k] && !early[k] &&
                !(f->slot[k].flags & vir::VirSlotFlagParam) &&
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

/* a slot object, owning no range yet: its index */
static uint32_t virbuild_slot_new(CodegenContext *e, int64_t off, uint64_t size,
                                  uint32_t align)
{
    VirbuildContext *context = e->vir_builder;

    if (!align)
        align = 1;
    context->slots.push_back(VCC_LITERAL(VirbuildSlot, off, size, align, 0,
                                         VIRBUILD_BLOCK_NONE, 0, 0));
    return context->slots.size() - 1;
}

/* a slot the walker does not see, at an offset of its own far below the walker's: its index */
VPRIV uint32_t virbuild_slot_private(CodegenContext *e, uint32_t bytes)
{
    int64_t off =
        INT64_MIN / 2 + 64 * static_cast<int64_t>(e->vir_builder->slots.size());

    return virbuild_slot_new(e, off, bytes, bytes);
}

/* the first active slot that begins below frame offset off, all of them being disjoint and in falling order */
static uint32_t active_slot_below(const VirbuildContext &context, int64_t off)
{
    uint32_t low = 0, high = context.active_slots.size();

    while (low < high) {
        const uint32_t middle = low + (high - low) / 2;

        if (context.slots[context.active_slots[middle]].off < off)
            high = middle;
        else
            low = middle + 1;
    }
    return low;
}

static int64_t slot_end(const VirbuildSlot &slot)
{
    return slot.off + static_cast<int64_t>(slot.size);
}

VPRIV void virbuild_slot(CodegenContext *e, int64_t off, uint64_t size,
                         uint32_t align, int kind)
{
    VirbuildContext *context = e->vir_builder;

    if (!size)
        size = 1;
    const int64_t end = off + static_cast<int64_t>(size);
    const uint32_t made = virbuild_slot_new(e, off, size, align);
    /* -O0: a local's or parameter's value is where a debugger looks for it, so its slot is
       never promoted, forwarded from or written less than the source does */
    context->slots[made].is_pinned =
        (!e->unit->options->opt ||
         codegen::virbuild_function_has_builtin_setjmp(e)) &&
        (kind == WalkSlotLocal || kind == WalkSlotParameter);
    /* the new slot owns [off, end): earlier owners of an overlapping range are no longer current */
    if (context->pad_slot) {
        const VirbuildSlot &pad = context->slots[context->pad_slot - 1];
        if (pad.off < end && off < slot_end(pad))
            context->pad_slot = 0;
    }
    common::vector<uint32_t> &active = context->active_slots;
    const uint32_t first = active_slot_below(*context, end);
    uint32_t behind = first;
    while (behind < active.size() &&
           off < slot_end(context->slots[active[behind]]))
        behind++;
    if (behind == first) {
        active.insert(active.begin() + first, made);
    } else {
        active[first] = made;
        active.erase(active.begin() + first + 1, active.begin() + behind);
    }
}

static uint32_t arrays_held(const cc::Unit *c, cc::AstQualifiedType t,
                            bool is_member)
{
    if (codegen_type_is_array(c, t)) {
        const cc::AstQualifiedType element = T(c, t)->base;
        const bool characters = codegen_type_size(c, element) == 1 &&
                                !codegen_type_is_aggregate(c, element);
        return vir::slot_holds_array(
            codegen_type_size(c, t),
            characters || (c->o->target == pp::PpDarwin && !is_member));
    }
    if (!codegen_type_is_record(c, t))
        return 0;
    uint32_t held = 0;
    for (const auto &member : c->types.tags[T(c, t)->aux].fields_range())
        held |= arrays_held(c, member.ty, true);
    return held;
}

VPRIV void virbuild_slot_holds(CodegenContext *e, int64_t off,
                               cc::AstQualifiedType t)
{
    int64_t offset = 0;
    const uint32_t slot = virbuild_slot_find(e, off, 1, &offset);
    if (slot != VIRBUILD_BLOCK_NONE)
        e->vir_builder->slots[slot].holds =
            static_cast<uint8_t>(arrays_held(e->compile_context, t, false));
}

/* the slot that owns frame offset off now, and off's offset in it */
VPRIV uint32_t virbuild_slot_find(CodegenContext *e, int64_t off, uint64_t size,
                                  int64_t *rel)
{
    const VirbuildContext *context = e->vir_builder;
    uint32_t found = VIRBUILD_BLOCK_NONE;

    if (context->pad_slot) {
        const VirbuildSlot &pad = context->slots[context->pad_slot - 1];
        if (pad.off <= off && off < slot_end(pad))
            found = context->pad_slot - 1;
    }
    if (found == VIRBUILD_BLOCK_NONE) {
        const uint32_t at = active_slot_below(*context, off + 1);
        if (at == context->active_slots.size() ||
            off >= slot_end(context->slots[context->active_slots[at]]))
            virbuild_fail(e, VIRBUILD_FAILURE(access_outside_slots));
        found = context->active_slots[at];
    }
    const VirbuildSlot &slot = context->slots[found];
    if (off + static_cast<int64_t>(size) > slot_end(slot))
        virbuild_fail(e, VIRBUILD_FAILURE(access_across_slots));
    *rel = off - slot.off;
    return found;
}

VPRIV uint32_t virbuild_slot_address(CodegenContext *e, uint32_t s, int64_t rel)
{
    uint32_t incoming = e->vir_builder->slots[s].incoming_object;
    if (incoming) {
        if (!rel)
            return incoming;
        return virbuild_insn_append(
            e, vir::Op::Ptradd, vir::Type::Ptr, 0, incoming,
            virbuild_constant_integer(e, vir::Type::I64, rel), 0);
    }
    return virbuild_constant_make(
        e, vir::Op::Slotaddr, vir::Type::Ptr, s, static_cast<uint32_t>(rel),
        static_cast<uint32_t>(static_cast<uint64_t>(rel) >> 32));
}

/* the address of l (a ptr value); *slot: the slot (VIRBUILD_BLOCK_NONE: not a frame access), *rel its offset */
static uint32_t virbuild_address_make(CodegenContext *e, const CodegenLvalue *l,
                                      uint64_t size, uint32_t *slot,
                                      int64_t *rel)
{
    *slot = VIRBUILD_BLOCK_NONE;
    switch (l->kind) {
    case CodegenLvalueFrame: {
        uint32_t s = virbuild_slot_find(e, l->offset, size, rel);
        if (!e->vir_builder->slots[s].incoming_object)
            *slot = s;
        return virbuild_slot_address(e, s, *rel);
    }
    case CodegenLvalueSymbol:
        codegen_reference_note(e, l->reference);
        return virbuild_constant_make(
            e, vir::Op::Symaddr, vir::Type::Ptr, l->reference,
            static_cast<uint32_t>(l->offset),
            static_cast<uint32_t>(static_cast<uint64_t>(l->offset) >> 32));
    case CodegenLvalueRegister: {
        VirbuildContext *context = e->vir_builder;
        uint32_t b =
            virbuild_register_read(e, l->register_number, vir::Type::Ptr);
        const vir::Insn *k = &context->f.insns[b];

        /* a register holding a slot's address: that slot, as a frame access
           (the store table then knows what it holds: a record result stored
           by a call and loaded back to be returned) */
        if (k->op == vir::Op::Slotaddr &&
            context->slot_of[k->a] != VIRBUILD_BLOCK_NONE &&
            !context->slots[context->slot_of[k->a]].incoming_object) {
            int64_t at =
                static_cast<int64_t>(static_cast<uint64_t>(k->b) |
                                     static_cast<uint64_t>(k->c) << 32) +
                l->offset;

            if (at >= 0 && static_cast<uint64_t>(at) + size <=
                               context->slots[context->slot_of[k->a]].size) {
                *slot = context->slot_of[k->a];
                *rel = at;
                return virbuild_slot_address(e, context->slot_of[k->a], at);
            }
        }
        if (!l->offset)
            return b;
        return virbuild_insn_append(
            e, vir::Op::Ptradd, vir::Type::Ptr, 0, b,
            virbuild_constant_integer(e, vir::Type::I64, l->offset), 0);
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

    a = std::min<uint32_t>(a, 15);
    return w | (sgn ? vir::VirInsnFlagMs : 0) | a << 4;
}

static void virbuild_local_write(CodegenContext *e, const CodegenLvalue *l,
                                 uint32_t v)
{
    virbuild_slot_store(
        e, e->vir_builder->current_block,
        e->vir_builder->locations[l->reference - VIRBUILD_LOCAL_VARIABLE_FIRST]
            .slot,
        v);
}

/* the variable of a local (CODEGEN_LVALUE_VARIABLE): its type */
static vir::Type virbuild_lvalue_type(CodegenContext *e, const CodegenLvalue *l)
{
    return e->vir_builder
        ->variable_types[l->reference - VIRBUILD_LOCAL_VARIABLE_FIRST];
}

VPRIV void virbuild_load(CodegenContext *e, int rd, const CodegenLvalue *l,
                         int size, bool sgn)
{
    VirbuildContext *context = e->vir_builder;
    bool f = rd >= VIRBUILD_FLOAT_REGISTER_FIRST;
    vir::Type ty{};
    uint32_t slot = 0, a = 0, v = 0;
    int64_t rel = 0;

    if (l->is_bitfield)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_field_lvalue));
    if (l->kind == CodegenLvalueVariable) {
        ty = virbuild_lvalue_type(e, l);
        v = virbuild_slot_load(
            e, context->current_block,
            context->locations[l->reference - VIRBUILD_LOCAL_VARIABLE_FIRST]
                .slot,
            ty);
        if (f && size == 2) /* a half: an i32 (SPEC-vir.md 7.6) */
            v = virbuild_value_convert(e, v, vir::Type::I32);
        else if (f)
            v = virbuild_value_convert(
                e, v, size == 4 ? vir::Type::F32 : vir::Type::F64);
        virbuild_register_write(e, rd, v);
        return;
    }
    if (f) {
        if (size == 2) {
            ty = vir::Type::I32;
        } else if (size == 4) {
            ty = vir::Type::F32;
        } else if (size == 8) {
            ty = vir::Type::F64;
        } else {
            ty = vir::Type::Void;
        }
    } else {
        if (size == 8 && e->access_is_pointer) {
            /* (what is added to it is then a ptradd: the passes on addresses look for those) */
            ty = vir::Type::Ptr;
        } else if (size == 8) {
            ty = vir::Type::I64;
        } else if (sgn) {
            ty = vir::Type::I64;
        } else {
            ty = vir::Type::I32;
        }
    }
    if (ty == vir::Type::Void)
        virbuild_fail(e, VIRBUILD_FAILURE(float_load_size));
    a = virbuild_address_make(e, l, static_cast<uint64_t>(size), &slot, &rel);
    if (f && size == 8 && slot != VIRBUILD_BLOCK_NONE &&
        context->slots[slot].size == 8 &&
        context->slots[slot].float32_written) {
        /* the word of a float temporary (a conditional expression's value): the f32 stored in it */
        size = 4, ty = vir::Type::F32;
        a = virbuild_address_make(e, l, 4, &slot, &rel);
    }
    if (size == 8 && slot != VIRBUILD_BLOCK_NONE &&
        context->slots[slot].externref_written)
        ty = vir::Type::Externref;
    v = virbuild_insn_append(
        e, vir::Op::Load, ty,
        virbuild_memory_flags_make(size, l->align, !f && sgn && size < 8) |
            (e->volatile_untag_depth ? vir::VirInsnFlagVol : 0),
        a, 0, 0); /* (which slot: for the dead-store pass) */
    context->f.insns[v].b = e->access_alias_class;
    virbuild_register_write(e, rd, v);
}

/* value v stored as size bytes: the type a store of it has */
static vir::Type virbuild_store_type(CodegenContext *e, uint32_t v, int size)
{
    vir::Type t = virbuild_value_type(e, v);

    if (t == vir::Type::F32 || t == vir::Type::F64) {
        if (size == 4) {
            return vir::Type::F32;
        }
        if (size == 8) {
            return vir::Type::F64;
        }
        return vir::Type::Void;
    }
    if (t == vir::Type::Externref)
        return t;
    if (size == 8) {
        if (t == vir::Type::Ptr) {
            return vir::Type::Ptr;
        }
        return vir::Type::I64;
    }
    return vir::Type::I32;
}

VPRIV void virbuild_store(CodegenContext *e, int rs, const CodegenLvalue *l,
                          int size)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t v = virbuild_register_read_raw(e, rs), slot = 0, a = 0;
    vir::Type ty{};
    int64_t rel = 0;

    if (rs >= VIRBUILD_FLOAT_REGISTER_FIRST && rs < VIRBUILD_REGISTER_NONE)
        context->float_products[rs - VIRBUILD_FLOAT_REGISTER_FIRST] =
            0; /* (an assignment's value is not the product any more, as clang) */
    if (l->is_bitfield)
        virbuild_fail(e, VIRBUILD_FAILURE(bit_field_lvalue));
    if (l->kind == CodegenLvalueVariable) {
        vir::Type lt = virbuild_lvalue_type(e, l);

        if (lt == vir::Type::F32 || lt == vir::Type::F64 ||
            lt == vir::Type::Externref)
            v = virbuild_value_convert(e, v, lt);
        else {
            vir::Type selected{};
            if (size == 8) {
                if (lt == vir::Type::Ptr) {
                    selected = vir::Type::Ptr;
                } else {
                    selected = vir::Type::I64;
                }
            } else {
                selected = vir::Type::I32;
            }
            v = virbuild_value_convert(e, v, selected);
            if (size <
                4) /* the local's value is always its type's (normalized) */
                v = virbuild_insn_append(
                    e, vir::Op::Ext, vir::Type::I32,
                    virbuild_integer_log2(static_cast<uint64_t>(size)) |
                        (context->variable_is_signed
                                 [l->reference - VIRBUILD_LOCAL_VARIABLE_FIRST]
                             ? vir::VirInsnFlagMs
                             : 0),
                    v, 0, 0);
            v = virbuild_value_convert(e, v, lt);
        }
        virbuild_local_write(e, l, v);
        return;
    }
    {
        bool fw = size == 8 && virbuild_value_type(e, v) == vir::Type::F32;

        if (fw)
            size =
                4; /* (a float's word in an argument or temporary slot: its low 4 bytes) */
        ty = virbuild_store_type(e, v, size);
        if (ty == vir::Type::Void)
            virbuild_fail(e, VIRBUILD_FAILURE(float_store_size));
        a = virbuild_address_make(e, l, static_cast<uint64_t>(size), &slot,
                                  &rel);
        if (slot != VIRBUILD_BLOCK_NONE && context->slots[slot].size == 8 &&
            (fw || size == 8))
            context->slots[slot].float32_written =
                fw; /* (what a load of the word into a float name reads back) */
        if (slot != VIRBUILD_BLOCK_NONE)
            context->slots[slot].externref_written = ty == vir::Type::Externref;
    }
    v = virbuild_value_convert(e, v, ty);
    {
        uint32_t s = virbuild_insn_append(
            e, vir::Op::Store, vir::Type::Void,
            virbuild_memory_flags_make(size, l->align, false) |
                (e->volatile_untag_depth ? vir::VirInsnFlagVol : 0),
            a, v, 0);

        context->f.insns[s].c = e->access_alias_class;
    }
}

/* the vector of type vt loaded from the address in register r */
VPRIV uint32_t virbuild_vector_load(CodegenContext *e, vir::Type vt, int lane,
                                    int r, int at)
{
    uint32_t flags =
        virbuild_memory_flags_make(lane, static_cast<uint32_t>(lane), false);
    uint32_t a = virbuild_register_read(e, r, vir::Type::Ptr);

    if (at) {
        vir::Insn base = e->vir_builder->f.insns[a];
        if (base.op == vir::Op::Slotaddr &&
            e->vir_builder->slot_of[base.a] != VIRBUILD_BLOCK_NONE) {
            uint64_t offset = static_cast<uint64_t>(base.c) << 32 | base.b;
            a = virbuild_slot_address(e, e->vir_builder->slot_of[base.a],
                                      static_cast<int64_t>(offset) +
                                          static_cast<int64_t>(at));
        } else {
            a = virbuild_insn_append(
                e, vir::Op::Ptradd, vir::Type::Ptr, 0, a,
                virbuild_constant_integer(e, vir::Type::I64, at), 0);
        }
    }
    return virbuild_insn_append(e, vir::Op::Load, vt, flags, a, 0, 0);
}

/* v, a vector of type ty, stored at *d */
VPRIV void virbuild_vector_store(CodegenContext *e, uint32_t v, vir::Type ty,
                                 const CodegenLvalue *d)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t slot = 0;
    int64_t rel = 0;
    uint32_t to = virbuild_address_make(e, d, vir::type_size(ty), &slot, &rel);

    /* what was known of the slot's bytes is forgotten */
    if (slot != VIRBUILD_BLOCK_NONE)
        context->slots[slot].exposed = 1;
    /* (the width is the value's lanes': an f32x4 from a float operation
       stored as i64x2 bits is still four floats) */
    vir::Type vt = context->f.insns[v].type;
    uint32_t width = 8;
    if (vir::type_is_vector(vt))
        width = vir::type_lane_size(vt);
    virbuild_insn_append(
        e, vir::Op::Store, vir::Type::Void,
        virbuild_memory_flags_make(static_cast<int>(width), 8, false), to, v,
        0);
}

/* *d = x op y (code Op::X86's instruction) */
static void virbuild_vector_result(CodegenContext *e, vir::Op op, uint32_t code,
                                   vir::Type vt, int lane, uint32_t x,
                                   uint32_t y, const CodegenLvalue *d)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t flags =
        virbuild_memory_flags_make(lane, static_cast<uint32_t>(lane), false);
    uint32_t value = virbuild_insn_append(e, op, vt, 0, x, y, code);
    uint32_t slot = 0;
    int64_t rel = 0;
    uint32_t at = virbuild_address_make(e, d, vir::type_size(vt), &slot, &rel);

    /* what was known of the slot's bytes is forgotten */
    if (slot != VIRBUILD_BLOCK_NONE)
        context->slots[slot].exposed = 1;
    virbuild_insn_append(e, vir::Op::Store, vir::Type::Void, flags, at, value,
                         0);
}

/* *d = *ra op *rb, op a VIR operation on the vector type vt (code its third
   operand): the operands loaded as values, the result stored (a vector load or
   store moves 16 bytes and its width is the lane's, SPEC-vir 7.5.1).  rb < 0:
   one operand */
VPRIV void virbuild_vector_binary(CodegenContext *e, vir::Op op, uint32_t code,
                                  vir::Type vt, int lane, int ra, int rb,
                                  const CodegenLvalue *d, int at)
{
    uint32_t x = virbuild_vector_load(e, vt, lane, ra, at);
    uint32_t y = x;

    if (rb >= 0)
        y = virbuild_vector_load(e, vt, lane, rb, at);
    virbuild_vector_result(e, op, code, vt, lane, x, y, d);
}

/* a shuffle of the vectors at ra and rb (x64_x86_shuffle's instructions) */
VPRIV void virbuild_vector_shuffled(CodegenContext *e, const X64X86Shuffle *s,
                                    int ra, int rb, const CodegenLvalue *d)
{
    std::array<int, 2> operand = {ra, rb};
    std::array<uint32_t, 2> value = {0, 0};
    int count = 1;

    if (s->second >= 0)
        count = 2;
    for (int i = 0; i < count; i++) {
        int from = s->first;
        if (i)
            from = s->second;
        value[static_cast<size_t>(i)] = virbuild_vector_load(
            e, vir::Type::I64x2, 8, operand[static_cast<size_t>(from)], 0);
        for (int k = 0; k < s->steps; k++)
            value[static_cast<size_t>(i)] = virbuild_insn_append(
                e, vir::Op::X86, vir::Type::I64x2, 0,
                value[static_cast<size_t>(i)], value[static_cast<size_t>(i)],
                s->before[static_cast<size_t>(i)][static_cast<size_t>(k)]);
    }
    if (count == 1)
        value[1] = value[0];
    virbuild_vector_result(e, vir::Op::X86, s->code, vir::Type::I64x2, 8,
                           value[0], value[1], d);
}

/* ... the second operand the scalar in register rs: in every lane of `size`
   bytes (splat), or in lane 0 of 32-bit lanes with the rest zero (a shift's
   count) */
VPRIV void virbuild_vector_scalar(CodegenContext *e, vir::Op op, uint32_t code,
                                  vir::Type vt, int lane, int ra, int rs,
                                  unsigned size, bool splat,
                                  const CodegenLvalue *d, int at)
{
    uint32_t x = virbuild_vector_load(e, vt, lane, ra, at);
    uint32_t y = 0;

    if (splat && size == 8) {
        uint32_t s = virbuild_register_read(e, rs, vir::Type::I64);
        y = virbuild_insn_append(e, vir::Op::Vsplat, vir::Type::I64x2, 0, s, 0,
                                 0);
    } else {
        uint32_t s = virbuild_register_read(e, rs, vir::Type::I32);
        if (splat && size < 4) {
            /* the byte or word repeated through 32 bits */
            int64_t low = 0xffff, every = 0x10001;
            if (size == 1)
                low = 0xff, every = 0x01010101;
            s = virbuild_insn_append(
                e, vir::Op::And, vir::Type::I32, 0, s,
                virbuild_constant_integer(e, vir::Type::I32, low), 0);
            s = virbuild_insn_append(
                e, vir::Op::Mul, vir::Type::I32, 0, s,
                virbuild_constant_integer(e, vir::Type::I32, every), 0);
        }
        if (splat) {
            y = virbuild_insn_append(e, vir::Op::Vsplat, vir::Type::I32x4, 0, s,
                                     0, 0);
        } else {
            uint32_t zero = virbuild_insn_append(
                e, vir::Op::Vsplat, vir::Type::I32x4, 0,
                virbuild_constant_integer(e, vir::Type::I32, 0), 0, 0);
            y = virbuild_insn_append(e, vir::Op::Vinsert, vir::Type::I32x4, 0,
                                     zero, s, 0);
        }
    }
    virbuild_vector_result(e, op, code, vt, lane, x, y, d);
}

/* the address `at` bytes (a value) past the address in register r */
static uint32_t virbuild_address_plus(CodegenContext *e, int r, uint32_t at)
{
    uint32_t a = virbuild_register_read(e, r, vir::Type::Ptr);

    return virbuild_insn_append(e, vir::Op::Ptradd, vir::Type::Ptr, 0, a, at,
                                0);
}

static uint32_t virbuild_dword_load(CodegenContext *e, int r, uint32_t at)
{
    return virbuild_insn_append(e, vir::Op::Load, vir::Type::I32,
                                virbuild_memory_flags_make(4, 4, false),
                                virbuild_address_plus(e, r, at), 0, 0);
}

static uint32_t virbuild_integer(CodegenContext *e, vir::Type type, int64_t k)
{
    return virbuild_constant_integer(e, type, k);
}

/* movmskps of eight lanes at ra: the sign bit of lane i as bit i */
VPRIV uint32_t virbuild_vector_sign_bits(CodegenContext *e, int ra)
{
    uint32_t bits = virbuild_integer(e, vir::Type::I32, 0);

    for (int i = 0; i < 8; i++) {
        uint32_t lane = virbuild_dword_load(
            e, ra, virbuild_integer(e, vir::Type::I64, 4 * i));
        uint32_t sign =
            virbuild_insn_append(e, vir::Op::Lshr, vir::Type::I32, 0, lane,
                                 virbuild_integer(e, vir::Type::I32, 31), 0);
        uint32_t placed =
            virbuild_insn_append(e, vir::Op::Shl, vir::Type::I32, 0, sign,
                                 virbuild_integer(e, vir::Type::I32, i), 0);
        bits = virbuild_insn_append(e, vir::Op::Or, vir::Type::I32, 0, bits,
                                    placed, 0);
    }
    return bits;
}

/* vpermd: lane i of d is the lane of ra that lane i of rb numbers */
VPRIV void virbuild_vector_permute(CodegenContext *e, int ra, int rb,
                                   const CodegenLvalue *d)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t flags = virbuild_memory_flags_make(4, 4, false);

    for (int i = 0; i < 8; i++) {
        uint32_t index = virbuild_dword_load(
            e, rb, virbuild_integer(e, vir::Type::I64, 4 * i));
        index = virbuild_insn_append(e, vir::Op::And, vir::Type::I32, 0, index,
                                     virbuild_integer(e, vir::Type::I32, 7), 0);
        index = virbuild_insn_append(e, vir::Op::Shl, vir::Type::I32, 0, index,
                                     virbuild_integer(e, vir::Type::I32, 2), 0);
        uint32_t value = virbuild_dword_load(
            e, ra,
            virbuild_insn_append(e, vir::Op::Ext, vir::Type::I64, 2, index, 0,
                                 0));
        CodegenLvalue to = *d;
        to.offset += 4 * i;
        uint32_t slot = 0;
        int64_t rel = 0;
        uint32_t at = virbuild_address_make(e, &to, 4, &slot, &rel);
        if (slot != VIRBUILD_BLOCK_NONE)
            context->slots[slot].exposed = 1;
        virbuild_insn_append(e, vir::Op::Store, vir::Type::Void, flags, at,
                             value, 0);
    }
}

/* *d = the 16 bytes at `at` past the address in register ra */
VPRIV void virbuild_vector_half(CodegenContext *e, int ra, int at,
                                const CodegenLvalue *d)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t value = virbuild_vector_load(e, vir::Type::I64x2, 8, ra, at);
    uint32_t slot = 0;
    int64_t rel = 0;
    uint32_t to = virbuild_address_make(e, d, 16, &slot, &rel);

    if (slot != VIRBUILD_BLOCK_NONE)
        context->slots[slot].exposed = 1;
    virbuild_insn_append(e, vir::Op::Store, vir::Type::Void,
                         virbuild_memory_flags_make(8, 8, false), to, value, 0);
}

VPRIV int virbuild_laddr(CodegenContext *e, const CodegenLvalue *l)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t slot = 0, a = 0;
    int64_t rel = 0;
    int r = 0;

    if (l->kind == CodegenLvalueVariable ||
        l->kind == CodegenLvalueLocalRegister)
        virbuild_fail(e, VIRBUILD_FAILURE(register_variable_address));
    a = virbuild_address_make(e, l, 1, &slot, &rel);
    /* (the store table stays: a store through this address is a store to
       the slot (virbuild_address_make), and every other write through a
       pointer, a copy, a call or an atomic, clears it) */
    if (slot != VIRBUILD_BLOCK_NONE)
        context->slots[slot].exposed = 1;
    if (l->kind == CodegenLvalueRegister) {
        r = static_cast<int>(l->register_number);
    } else {
        r = virbuild_treg(e);
    }
    virbuild_register_write(e, r, a);
    return r;
}

/* the address of byte `at` of what a copy reads or writes */
static uint32_t virbuild_copy_address(CodegenContext *e, uint32_t value,
                                      uint64_t at)
{
    if (!at)
        return value;
    vir::Insn base = e->vir_builder->f.insns[value];
    if (base.op == vir::Op::Slotaddr &&
        e->vir_builder->slot_of[base.a] != VIRBUILD_BLOCK_NONE) {
        uint64_t offset = static_cast<uint64_t>(base.c) << 32 | base.b;
        return virbuild_slot_address(e, e->vir_builder->slot_of[base.a],
                                     static_cast<int64_t>(offset + at));
    }
    /* (a global's: its symbol further on, g+8(%rip) in one operand) */
    if (base.op == vir::Op::Symaddr &&
        CODEGEN_REFERENCE_KIND(base.a) == CodegenReferenceSymbol) {
        uint64_t offset = (static_cast<uint64_t>(base.c) << 32 | base.b) + at;
        if (static_cast<int64_t>(offset) == static_cast<int32_t>(offset))
            return virbuild_constant_make(e, vir::Op::Symaddr, vir::Type::Ptr,
                                          base.a, static_cast<uint32_t>(offset),
                                          static_cast<uint32_t>(offset >> 32));
    }
    return virbuild_insn_append(
        e, vir::Op::Ptradd, vir::Type::Ptr, 0, value,
        virbuild_constant_integer(e, vir::Type::I64, static_cast<int64_t>(at)),
        0);
}

/* a copy of 16 bytes: both words are read before either is written, for self-assignment.
   Each high word's address comes right before its access, which the lowering makes one
   operand: g+8(%rip), not a lea held across the copy */
static void virbuild_pair_copy(CodegenContext *e, uint32_t d, uint32_t s,
                               uint32_t load, uint32_t store)
{
    uint32_t lo =
        virbuild_insn_append(e, vir::Op::Load, vir::Type::I64, load, s, 0, 0);
    uint32_t from = virbuild_copy_address(e, s, 8);
    uint32_t hi = virbuild_insn_append(e, vir::Op::Load, vir::Type::I64, load,
                                       from, 0, 0);

    virbuild_insn_append(e, vir::Op::Store, vir::Type::Void, store, d, lo, 0);
    uint32_t to = virbuild_copy_address(e, d, 8);
    virbuild_insn_append(e, vir::Op::Store, vir::Type::Void, store, to, hi, 0);
}

/* the VIR type of a 16-byte vector type (of lanes VIR has no type for: two
   of 64 bits, which only copies see) and the lane's bytes */
VPRIV vir::Type virbuild_vector_type(CodegenContext *e, cc::AstQualifiedType vt,
                                     int *lane)
{
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType element = T(c, vt)->base;
    int size = static_cast<int>(codegen_type_size(c, element));

    *lane = 8;
    if (size == 4) {
        *lane = 4;
        if (codegen_type_is_float(c, element))
            return vir::Type::F32x4;
        return vir::Type::I32x4;
    }
    if (size == 8 && codegen_type_is_float(c, element))
        return vir::Type::F64x2;
    return vir::Type::I64x2;
}

/* the type of a 32- or 64-byte value the function being built may hold in one
 * register (AVX2, AVX-512BW), else Type::Void */
VPRIV vir::Type virbuild_wide_type(CodegenContext *e, uint64_t bytes)
{
    cc::Unit *c = e->compile_context;

    if (!CODEGEN_IS_X64(c) || (bytes != 32 && bytes != 64))
        return vir::Type::Void;
    unsigned feature = X86_FEATURE_AVX2;
    vir::Type type = vir::Type::I64x4;

    if (bytes == 64) {
        feature = X86_FEATURE_AVX512BW;
        type = vir::Type::I64x8;
    }
    if (!x86_feature_has(
            cc::x86_features_get(c, e->walk_state->function_symbol), feature))
        return vir::Type::Void;
    return type;
}

VPRIV bool virbuild_has_wasm_simd(const CodegenContext *e)
{
    const cc::Unit *c = e->compile_context;

    return CODEGEN_IS_WASM(c) &&
           (c->o->wasm_features & ::wasm::FeatureSimd128) != 0;
}

/* a copy one of whose sides is a volatile object: loads and stores of words, then of
   the 4, 2 and 1 bytes left, that side's volatile, which no pass drops as it does
   a memcpy into a slot that nothing reads.  A larger one is a volatile memcpy */
static bool virbuild_volatile_copy(CodegenContext *e, uint32_t d, uint32_t s,
                                   uint64_t n)
{
    const bool reads = e->copy_reads_volatile || e->volatile_untag_depth;
    const bool writes = e->copy_writes_volatile || e->volatile_untag_depth;

    if (!reads && !writes)
        return false;
    if (n > vir::VOLATILE_COPY_BYTES) {
        virbuild_insn_append(e, vir::Op::Memcpy, vir::Type::Void,
                             vir::VirInsnFlagCopyVolatile, d, s,
                             virbuild_constant_integer(
                                 e, vir::Type::I64, static_cast<int64_t>(n)));
        return true;
    }
    uint32_t load = 0, store = 0;
    if (reads)
        load = vir::VirInsnFlagVol;
    if (writes)
        store = vir::VirInsnFlagVol;
    if (n == 16) {
        const uint32_t word = virbuild_memory_flags_make(8, 1, false);
        virbuild_pair_copy(e, d, s, word | load, word | store);
        return true;
    }
    uint64_t size = 8;
    for (uint64_t at = 0; at < n; at += size) {
        while (size > n - at)
            size /= 2;
        vir::Type type = vir::Type::I64;
        if (size < 8)
            type = vir::Type::I32;
        const uint32_t width =
            virbuild_memory_flags_make(static_cast<int>(size), 1, false);
        uint32_t piece =
            virbuild_insn_append(e, vir::Op::Load, type, width | load,
                                 virbuild_copy_address(e, s, at), 0, 0);
        uint32_t to = virbuild_copy_address(e, d, at);
        virbuild_insn_append(e, vir::Op::Store, vir::Type::Void, width | store,
                             to, piece, 0);
    }
    return true;
}

VPRIV void virbuild_copy(CodegenContext *e, int rdst, int rsrc, uint64_t n)
{
    uint32_t d = virbuild_register_read(e, rdst, vir::Type::Ptr),
             s = virbuild_register_read(e, rsrc, vir::Type::Ptr);

    if (virbuild_volatile_copy(e, d, s, n))
        return;
    vir::Type wide = virbuild_wide_type(e, n);

    if ((n == 16 || wide != vir::Type::Void) && e->copied_vector &&
        (CODEGEN_IS_X64(e->compile_context) || virbuild_has_wasm_simd(e)) &&
        codegen_type_size(e->compile_context, e->copied_vector) == n &&
        !codegen_type_is_bool_vector(e->compile_context, e->copied_vector)) {
        /* a vector: one value, which slot promotion can keep in a register */
        int lane = 0;
        vir::Type type = virbuild_vector_type(e, e->copied_vector, &lane);

        if (wide != vir::Type::Void) {
            type = wide;
            lane = 8;
        }
        /* (a lane's alignment at least, as every vector's access; more is a promise that an SSE
           operation with the operand in memory relies on) */
        const auto least = static_cast<uint32_t>(lane);
        const uint32_t from = virbuild_memory_flags_make(
                           lane, std::max(least, e->copied_from_align), false),
                       to = virbuild_memory_flags_make(
                           lane, std::max(least, e->copied_to_align), false);

        virbuild_insn_append(
            e, vir::Op::Store, vir::Type::Void, to, d,
            virbuild_insn_append(e, vir::Op::Load, type, from, s, 0, 0), 0);
    } else if (e->copied_vector && CODEGEN_IS_X64(e->compile_context) &&
               n > 64 && n <= 512 &&
               !codegen_type_is_bool_vector(e->compile_context,
                                            e->copied_vector) &&
               codegen_type_size(e->compile_context, e->copied_vector) == n &&
               (virbuild_wide_type(e, 64) != vir::Type::Void ||
                virbuild_wide_type(e, 32) != vir::Type::Void) &&
               n % 32 == 0 &&
               (virbuild_wide_type(e, 64) == vir::Type::Void || n % 64 == 0)) {
        /* a vector of several registers: each register's worth in turn */
        uint64_t chunk = 32;
        vir::Type type = virbuild_wide_type(e, 32);

        if (virbuild_wide_type(e, 64) != vir::Type::Void) {
            chunk = 64;
            type = virbuild_wide_type(e, 64);
        }
        uint32_t fl = virbuild_memory_flags_make(8, 8, false);

        /* (every part is read before any is written: the two may overlap; 512 bytes are 16
           parts of 32) */
        std::array<uint32_t, 16> part;
        auto count = static_cast<uint32_t>(n / chunk);

        for (uint32_t k = 0; k < count; k++) {
            uint32_t from = s;

            if (k)
                from = virbuild_insn_append(
                    e, vir::Op::Ptradd, vir::Type::Ptr, 0, s,
                    virbuild_constant_integer(e, vir::Type::I64,
                                              static_cast<int64_t>(k * chunk)),
                    0);
            part[k] =
                virbuild_insn_append(e, vir::Op::Load, type, fl, from, 0, 0);
        }
        for (uint32_t k = 0; k < count; k++) {
            uint32_t to = d;

            if (k)
                to = virbuild_insn_append(
                    e, vir::Op::Ptradd, vir::Type::Ptr, 0, d,
                    virbuild_constant_integer(e, vir::Type::I64,
                                              static_cast<int64_t>(k * chunk)),
                    0);
            virbuild_insn_append(e, vir::Op::Store, vir::Type::Void, fl, to,
                                 part[k], 0);
        }
    } else if (n == 1 || n == 2 || n == 4 ||
               n ==
                   8) { /* one load and store (memcpy(&u, &d, 8)): promotable */
        uint32_t fl = virbuild_memory_flags_make(static_cast<int>(n), 1, false);

        vir::Type selected{};
        if (n == 8) {
            selected = vir::Type::I64;
        } else {
            selected = vir::Type::I32;
        }
        virbuild_insn_append(
            e, vir::Op::Store, vir::Type::Void, fl, d,
            virbuild_insn_append(e, vir::Op::Load, selected, fl, s, 0, 0), 0);
    } else if (n == 16 &&
               (e->vir_builder->f.insns[s].op == vir::Op::Slotaddr ||
                e->vir_builder->f.insns[d].op == vir::Op::Slotaddr)) {
        /* a local on either side can become two SSA fields */
        const uint32_t fl = virbuild_memory_flags_make(8, 1, false);
        virbuild_pair_copy(e, d, s, fl, fl);
    } else {
        virbuild_insn_append(e, vir::Op::Memcpy, vir::Type::Void, 0, d, s,
                             virbuild_constant_integer(
                                 e, vir::Type::I64, static_cast<int64_t>(n)));
    }
}

VPRIV void virbuild_zero(CodegenContext *e, int rdst, uint64_t n)
{
    uint32_t d = virbuild_register_read(e, rdst, vir::Type::Ptr);

    virbuild_insn_append(
        e, vir::Op::Memset, vir::Type::Void, 0, d,
        virbuild_constant_integer(e, vir::Type::I32, 0),
        virbuild_constant_integer(e, vir::Type::I64, static_cast<int64_t>(n)));
}

/* ---------------- locals ---------------- */

VPRIV void virbuild_locals_begin(CodegenContext *e, uint32_t s)
{
    (void)e, (void)s;
}

/* every eligible scalar local is a variable, keyed by (symbol, inline copy) */
/* the function being built calls __builtin_setjmp (CODEGEN_NODE_BUILTIN_SETJMP) */
VPRIV bool virbuild_function_has_builtin_setjmp(CodegenContext *e)
{
    return (e->unit->function_flags[e->walk_state->function_symbol] &
            CodegenNodeBuiltinSetjmp) != 0;
}

VPRIV bool virbuild_local(CodegenContext *e, uint32_t s, CodegenLvalue *l)
{
    VirbuildContext *context = e->vir_builder;
    cc::Unit *c = e->compile_context;
    cc::AstQualifiedType t = SymbolInfo::of(c, s, false).type;
    vir::Type ty{};
    uint32_t inst = e->walk_state->instance;

    /* -O0: every local and parameter stays in its frame slot, as clang's (a debugger finds
       it there, doc/PLAN-debuginfo.md) */
    if (!e->unit->options->opt || !em_local_eligible(e, s) ||
        codegen::virbuild_function_has_builtin_setjmp(e))
        return false;
    if (codegen_type_is_pointer(c, t))
        ty = vir::Type::Ptr;
    else if (codegen_type_is_integer(c, t) && !codegen_type_is_wide(c, t) &&
             codegen_type_size(c, t) - 1 < 8) {
        if (codegen_type_size(c, t) == 8) {
            ty = vir::Type::I64;
        } else {
            ty = vir::Type::I32;
        }
    } else if (KIND(c, t) == cc::AstTypeFloat)
        ty = vir::Type::F32;
    else if (KIND(c, t) == cc::AstTypeDouble)
        ty = vir::Type::F64;
    else if (KIND(c, t) == cc::AstTypeFloat16 ||
             KIND(c, t) == cc::AstTypeBfloat16)
        ty = vir::Type::I32; /* (a half's bits, SPEC-vir.md 7.6) */
    else if (codegen_type_is_externref(c, t))
        ty = vir::Type::Externref;
    else
        return false;
    uint32_t hash = common::hash_u64(common::pair_key(s, inst));
    uint32_t known = context->location_index.find(hash, [&](uint32_t i) {
        return context->locations[i].symbol == s &&
               context->locations[i].instance == inst;
    });
    if (known != common::no_index) {
        *l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueVariable,
                         .align = codegen_symbol_alignment(c, s),
                         .reference = VIRBUILD_LOCAL_VARIABLE_FIRST + known);
        return true;
    }
    /* (past the limit a new local stays in its slot) */
    if (context->locations.size() >= codegen::virbuild_local_variable_max(e))
        return false;
    context->location_index.insert(hash, context->locations.size());
    uint32_t slot = virbuild_slot_private(e, virbuild_type_bytes(ty));
    context->locations.push_back(VCC_LITERAL(VirbuildLocation, s, inst, slot));
    /* -g: the function's own local is described where it is first given its variable (its
       declaration, or a parameter's first use) */
    if (!inst && e->unit->options->debug) {
        uint32_t before = e->debug_locals.size();

        /* (a constant local has its entry already, in its declaration's scope) */
        uint32_t found = before;

        for (uint32_t k = before; k-- && found == before;)
            if (e->debug_locals[k].symbol == s &&
                e->debug_locals[k].is_variable && !e->debug_locals[k].variable)
                found = k;
        if (found == before)
            codegen_debug_local_add(e, s, 0, false, false);
        before = found;
        if (e->debug_locals.size() > before) {
            /* a slot local to -g: `promote` turns its records into values */
            e->debug_locals[before].is_variable = false;
            e->debug_locals[before].offset =
                context->slots[context->locations.back().slot].off;
        }
    }
    context->variable_types.push_back(ty);
    context->variable_is_signed.push_back(codegen_type_is_integer(c, t) &&
                                          codegen_type_is_signed(c, t));
    *l = VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueVariable,
                     .align = codegen_symbol_alignment(c, s),
                     .reference = VIRBUILD_LOCAL_VARIABLE_FIRST +
                                  context->locations.size() - 1);
    return true;
}

/* a local declared without an initializer: a value from an earlier pass through its scope
 * (a loop's) is not its value, so its variable or slot gets a definition here and a promoted
 * local is not carried around the loop.  (The value is 0: virbuild_undefined_value.) */
VPRIV void virbuild_undecl(CodegenContext *e, const CodegenLvalue *l, uint64_t)
{
    if (l->kind == CodegenLvalueVariable)
        virbuild_local_write(
            e, l, virbuild_undefined_value(e, virbuild_lvalue_type(e, l)));
}
} // namespace codegen
