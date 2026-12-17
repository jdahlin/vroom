/* -g through the VIR builder: the locals' records (PLAN-debuginfo D5) and the location lists. */
#include <algorithm>
#include "lowering-driver.h"
#include <array>
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "builder.h"
namespace codegen
{

/* ---------------- debug values (PLAN-debuginfo D5b) ---------------- */

namespace
{
/* -g at -O1 and up: a named local's variable of the function itself (not an inlined copy's,
   D7) takes a value from the next instruction on; false: no block, the code is unreachable */
bool debug_note_open(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    if (!context || context->current_block == VIRBUILD_BLOCK_NONE ||
        !e->is_reachable)
        return false;
    vir::Block &k = context->f.blocks[context->current_block];

    if (k.first == VIRBUILD_BLOCK_NONE) /* (the record is the block's) */
        k.first = context->f.insn_count;
    return true;
}
} // namespace

VPRIV void debug_local_declared(CodegenContext *e, uint32_t local)
{
    if (!e->unit->options->debug || !debug_note_open(e))
        return;
    VirbuildContext *context = e->vir_builder;

    if (context->debug_memory_record_count + 2 >
        context->debug_memory_record_capacity) {
        uint32_t capacity = 2 * context->debug_memory_record_capacity + 64;
        void *grown = realloc(context->debug_memory_records,
                              capacity * sizeof *context->debug_memory_records);

        if (!grown)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        context->debug_memory_records = static_cast<uint32_t *>(grown);
        context->debug_memory_record_capacity = capacity;
    }
    context->debug_memory_records[context->debug_memory_record_count++] =
        context->f.debug_value_count;
    context->debug_memory_records[context->debug_memory_record_count++] = local;
    vir::debug_value_add(&context->f, e->debug_locals[local].symbol, 0);
}

VPRIV void debug_local_constant(CodegenContext *e, uint32_t s, int64_t value,
                                bool wide)
{
    uint32_t before = e->debug_local_count;

    if (!e->unit->options->debug || !e->vir_builder)
        return;
    codegen_debug_local_add(e, s, 0, false, false);
    if (e->debug_local_count == before)
        return;
    /* (a variable with no slot: its declaration's `mem` record is dropped at the end) */
    e->debug_locals[before].is_variable = true;
    if (!debug_note_open(e))
        return;
    vir::Function *f = &e->vir_builder->f;
    auto bits = static_cast<uint64_t>(value);
    vir::Type type = vir::Type::I64;

    if (!wide) {
        type = vir::Type::I32;
        bits = static_cast<uint32_t>(bits);
    }
    vir::debug_value_add(f, e->debug_locals[before].symbol, 0);
    if (!vir::is_failed())
        f->debug_values[f->debug_value_count - 1].constant =
            vir::Insn{.op = vir::Op::Iconst,
                      .type = type,
                      .b = static_cast<uint32_t>(bits),
                      .c = static_cast<uint32_t>(bits >> 32)};
}

/* the named locals left in frame slots: a `mem` record at the entry (their scope's blocks say
   where they are seen), which promotion on VIR turns into values; not at -O0, where the slot
   is the debugger's (debug-frame.cpp) */
VPRIV void debug_locals_in_memory(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;
    uint32_t n = context->debug_memory_record_count, dropped = 0;

    context->debug_memory_record_count = 0;
    if (!n)
        return;
    SlotAtOffset *index = slots_by_offset(context);

    for (uint32_t p = 0; p < n; p += 2) {
        vir::DebugValue &r = f->debug_values[context->debug_memory_records[p]];
        const CodegenDebugLocal &l =
            e->debug_locals[context->debug_memory_records[p + 1]];
        uint32_t limit = context->slot_count;

        if (l.is_variable) { /* (a constant: it has its own record) */
            r.sequence = UINT32_MAX;
            dropped++;
            continue;
        }
        if (l.is_indirect)
            continue; /* (none: the slot holds its address) */
        if (l.slot_limit && l.slot_limit < limit)
            limit = l.slot_limit;
        /* the latest slot at its offset, whatever it is */
        uint32_t k = slot_at_offset_find(index, context->slot_count, l.offset,
                                         limit, [](uint32_t) { return true; });

        if (k == VIRBUILD_BLOCK_NONE)
            continue;
        const VirbuildSlot &s = context->slots[k];

        if (s.final_slot != VIRBUILD_BLOCK_NONE && !s.incoming_object)
            r.constant = vir::Insn{.op = vir::Op::Slotaddr,
                                   .type = vir::Type::Ptr,
                                   .flags = vir::VIR_DEBUG_VALUE_MEMORY,
                                   .a = s.final_slot,
                                   .b = 0,
                                   .c = 0};
    }
    free(index);
    if (!dropped)
        return;
    uint32_t kept = 0;

    for (const auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (d.sequence != UINT32_MAX)
            f->debug_values[kept++] = d;
    f->debug_value_count = kept;
}

VPRIV void debug_locations_build(CodegenContext *e, vir::Function *f,
                                 const vir::TargetRegisters *regs)
{
    VirbuildContext *context = e->vir_builder;

    vir::debug_locations_free(&context->debug_locations);
    context->debug_point_count = 0;
    e->debug_range_count = 0;
    if (!e->unit->options->debug || !f->debug_value_count)
        return;
    vir::debug_locations_build(f, regs, &context->allocation,
                               &context->debug_locations);
    uint32_t n = 0;

    auto *points = static_cast<uint32_t *>(
        realloc(context->debug_points,
                (2ull * context->debug_locations.run_count + 1) * 4));

    if (!points)
        common::out_of_memory();
    context->debug_points = points;
    auto *done = static_cast<uint8_t *>(
        realloc(context->debug_point_done,
                2ull * context->debug_locations.run_count + 1));

    if (!done)
        common::out_of_memory();
    context->debug_point_done = done;
    for (const auto &r : common::vspan(context->debug_locations.runs,
                                       context->debug_locations.run_count)) {
        context->debug_points[n++] = r.start;
        context->debug_points[n++] = r.end;
    }
    std::sort(context->debug_points, context->debug_points + n,
              [](uint32_t a, uint32_t b) { return a < b; });
    context->debug_point_count = static_cast<uint32_t>(
        std::unique(context->debug_points, context->debug_points + n) -
        context->debug_points);
}

VPRIV void debug_points_lower(CodegenContext *e, VirbuildLowering *d,
                              void (*mark)(CodegenContext *, uint32_t),
                              const uint32_t *record_count)
{
    VirbuildContext *context = e->vir_builder;

    if (!context->debug_point_count)
        return;
    memset(context->debug_point_done, 0, context->debug_point_count);
    d->mark = mark;
    d->points = context->debug_points;
    d->point_count = context->debug_point_count;
    d->point_done = context->debug_point_done;
    auto *folded = static_cast<uint8_t *>(
        realloc(context->debug_folded, d->f->insn_count + 1ull));

    if (!folded)
        common::out_of_memory();
    context->debug_folded = folded;
    memset(folded, 0, d->f->insn_count + 1ull);
    d->folded = folded;
    d->record_count = record_count;
}

namespace
{
/* a point's mark, if the lowering made it (UINT32_MAX: none) */
uint32_t debug_point_mark(const VirbuildContext *context, uint32_t point)
{
    const uint32_t *p =
        std::lower_bound(context->debug_points,
                         context->debug_points + context->debug_point_count,
                         point, [](uint32_t a, uint32_t b) { return a < b; });
    auto id = static_cast<uint32_t>(p - context->debug_points);

    if (id == context->debug_point_count || *p != point ||
        !context->debug_point_done[id])
        return UINT32_MAX;
    return id;
}

/* an integer constant's value (false: another kind of constant) */
bool debug_constant_value(const vir::Insn &in, int64_t *value)
{
    if (in.op != vir::Op::Iconst)
        return false;
    *value = static_cast<int64_t>(static_cast<uint64_t>(in.c) << 32 | in.b);
    return true;
}
} // namespace

VPRIV void debug_ranges_make(CodegenContext *e, const vir::Function *f,
                             const int64_t *slot_offsets,
                             const int64_t *spill_offsets,
                             int (*dwarf_register)(uint8_t))
{
    const VirbuildContext *context = e->vir_builder;

    e->debug_range_count = 0;
    for (const auto &r : common::vspan(context->debug_locations.runs,
                                       context->debug_locations.run_count)) {
        codegen::DebugRange q = {.symbol = r.variable,
                                 .start = debug_point_mark(context, r.start),
                                 .end = debug_point_mark(context, r.end),
                                 .kind = codegen::DebugRangeKind::Register,
                                 .reg = 0,
                                 .value = 0};

        if (q.start == UINT32_MAX || q.end == UINT32_MAX)
            continue;
        /* (a value folded into what reads it is in no register or spill slot) */
        if ((r.kind == vir::DebugLocation::Register ||
             r.kind == vir::DebugLocation::Spill) &&
            context->debug_folded[f->debug_values[r.record].value])
            continue;
        switch (r.kind) {
        case vir::DebugLocation::Register: {
            int n = dwarf_register(static_cast<uint8_t>(r.number));

            if (n < 0)
                continue;
            q.reg = static_cast<uint8_t>(n);
            break;
        }
        case vir::DebugLocation::Spill:
            q.kind = codegen::DebugRangeKind::Frame;
            q.value = spill_offsets[r.number];
            break;
        case vir::DebugLocation::Frame:
            q.kind = codegen::DebugRangeKind::Frame;
            q.value = slot_offsets[r.number];
            break;
        case vir::DebugLocation::Constant: {
            const vir::Insn *in = &f->debug_values[r.record].constant;

            if (r.number)
                in = &f->insns[r.number];
            q.kind = codegen::DebugRangeKind::Constant;
            if (!debug_constant_value(*in, &q.value))
                continue;
            break;
        }
        }
        codegen::debug_range_add(e, q);
    }
}

VPRIV void debug_scope_values_end(CodegenContext *e, uint32_t scope)
{
    if (!e->unit->options->debug || !debug_note_open(e))
        return;
    for (uint32_t i = e->debug_scopes[scope].locals; i;
         i = e->debug_locals[i - 1].next_in_scope)
        vir::debug_value_add(&e->vir_builder->f, e->debug_locals[i - 1].symbol,
                             0);
}
} // namespace codegen
