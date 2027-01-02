/* slot-placement.cpp: where a target's frame has the slots of a VIR function, and -g -O0's named locals in them. */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "common/literal.h"

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

/* ---------------- slots and memory ---------------- */

/* -g -O0: each named local is where the lowering put its VIR slot (offsets: per VIR slot) */
void virbuild_debug_locals_place(CodegenContext *e, const int64_t *offsets)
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
                        ast_type_kind(
                            c, SymbolInfo::of(c, l.symbol, false).type) !=
                            cc::AstTypeKind::Pointer;
                    l.is_placed = true;
                }
}

/* The VIR slots' frame objects: one that vir::slots_pack lays out, where slots
 * whose lifetimes never overlap share storage.  A slot it keeps
 * alone (the function is too large to analyse) is
 * laid out by its hint, if its maker gave one: two slots whose ranges (hint, size) overlap never
 * live at once.  Each run of overlapping ranges becomes one object, its slots at the hints'
 * distances.  An -O0 named local's slot keeps its own object (the
 * debugger reads it anywhere in its scope, and -g must not change the code),
 * and a call that returns twice
 * keeps every slot apart (a second return revives lifetimes the CFG does not
 * show).  allocate(e, size, align) is the target's frame allocator;
 * offsets[k] receives slot k's offset. */
void virbuild_slots_place(CodegenContext *e, vir::Function *f, int64_t *offsets,
                          int64_t (*allocate)(CodegenContext *e, uint64_t size,
                                              uint32_t align))
{
    const uint32_t n = f->slot_count;

    if (!n)
        return;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn *in = &f->insns[i];

        if ((in->op != vir::Op::Call && in->op != vir::Op::Invoke) ||
            in->a >= f->insn_count ||
            !virbuild_call_returns_twice(e, &f->insns[in->a]))
            continue;
        for (uint32_t k = 0; k < n; k++)
            offsets[k] = allocate(e, std::max<uint64_t>(f->slot[k].size, 1),
                                  f->slot[k].align);
        return;
    }
    common::Owned<common::vector<uint8_t>> apart, alone;
    common::Owned<common::vector<uint64_t>> packed_offsets;
    apart.resize(n);
    alone.resize(n);
    packed_offsets.resize(n);
    /* -O0's named locals stay where the source put them, with or without -g
     * (the debugger's view, and -g must not change the code) */
    for (uint32_t k = 0; k < n; k++)
        if (f->slot[k].flags & vir::VirSlotFlagPinned)
            apart[k] = 1;
    const vir::SlotsPacked packed =
        vir::slots_pack(f, apart.data(), packed_offsets.data(), alone.data());
    /* the slots kept alone that a hint places: by hint, then
     * each run of overlapping ranges as one object.  (A retargeted copy's
     * destination is written before it was given its range, while an
     * earlier owner of those bytes may still be live: its own object) */
    common::Owned<common::vector<uint32_t>> order;
    for (uint32_t k = 0; k < n; k++)
        if (alone[k] && !apart[k] &&
            !(f->slot[k].flags &
              (vir::VirSlotFlagEarly | vir::VirSlotFlagParam)) &&
            f->slot[k].hint != INT64_MIN && f->slot[k].size &&
            f->slot[k].size <= INT32_MAX)
            order.push_back(k);
    std::sort(order.begin(), order.end(), [f](uint32_t x, uint32_t y) {
        return f->slot[x].hint < f->slot[y].hint;
    });
    for (uint32_t i = 0; i < order.size();) {
        int64_t start = f->slot[order[i]].hint,
                end = start + static_cast<int64_t>(f->slot[order[i]].size);
        uint32_t a = f->slot[order[i]].align, j = i + 1;

        for (; j < order.size() && f->slot[order[j]].hint < end; j++) {
            end =
                std::max(end, f->slot[order[j]].hint +
                                  static_cast<int64_t>(f->slot[order[j]].size));
            a = std::max(a, f->slot[order[j]].align);
        }
        start &= -static_cast<int64_t>(a);
        int64_t base = allocate(e, static_cast<uint64_t>(end - start), a);
        for (; i < j; i++) {
            offsets[order[i]] = base + (f->slot[order[i]].hint - start);
            apart[order[i]] = 2; /* (placed) */
        }
    }
    /* the most aligned first: no padding between them */
    for (uint32_t want = 1u << 31; want; want >>= 1) {
        if (packed.size && packed.align == want) {
            const int64_t base = allocate(e, packed.size, packed.align);
            for (uint32_t k = 0; k < n; k++)
                if (!alone[k])
                    offsets[k] = base + static_cast<int64_t>(packed_offsets[k]);
        }
        for (uint32_t k = 0; k < n; k++)
            if (alone[k] && apart[k] != 2 &&
                std::max(f->slot[k].align, 1u) == want)
                offsets[k] =
                    allocate(e, std::max<uint64_t>(f->slot[k].size, 1), want);
    }
}

} // namespace codegen

} // extern "C++"
