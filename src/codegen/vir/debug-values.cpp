/* -g through the VIR builder: the locals' records (PLAN-debuginfo D5) and the location lists. */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

module codegen;

import :internal;
import :builder;
import :function;

extern "C++" {

namespace codegen
{

/* ---------------- debug values (PLAN-debuginfo D5b) ---------------- */

/* the parameters of function s whose values are arguments of f in registers */
static void debug_arguments_find(CodegenContext *e, const vir::Function *f,
                                 const vir::TargetRegisters *regs, uint32_t s)
{
    const cc::Unit *c = e->compile_context;
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    const uint32_t parameters = y.parameter_count(c);

    for (const vir::DebugValue &d :
         common::vspan(f->debug_values, f->debug_value_count)) {
        /* (a narrow one is the low part of its register) */
        uint32_t value = d.value;
        while (f->insns[value].op == vir::Op::Trunc ||
               f->insns[value].op == vir::Op::Ext)
            value = f->insns[value].a;
        if (!value || f->insns[value].op != vir::Op::Param)
            continue;
        bool is_wanted = false;
        for (uint32_t i = 0; i < parameters && !is_wanted; i++)
            is_wanted = y.parameter(c, i) == d.variable;
        for (const DebugArgument &a : e->vir_builder->debug_arguments)
            is_wanted &= a.variable != d.variable;
        if (!is_wanted)
            continue;
        vir::RegisterConstraint constraint = vir::fix_none();
        regs->fixed(f, value, &constraint, regs->context);
        if (constraint.result != vir::VirRegisterNone)
            e->vir_builder->debug_arguments.push_back(
                {.variable = d.variable, .register_byte = constraint.result});
    }
}

void debug_locations_build(CodegenContext *e, vir::Function *f,
                           const vir::TargetRegisters *regs, uint32_t s)
{
    VirbuildContext *context = e->vir_builder;

    vir::debug_locations_free(&context->debug_locations);
    context->debug_points.clear();
    context->debug_arguments.clear();
    e->debug_ranges.clear();
    if (!e->unit->options->debug || !f->debug_value_count)
        return;
    vir::debug_locations_build(f, regs, &context->allocation,
                               &context->debug_locations);
    debug_arguments_find(e, f, regs, s);
    context->debug_points.clear();
    for (const auto &r : context->debug_locations.runs) {
        context->debug_points.push_back(r.start);
        context->debug_points.push_back(r.end);
    }
    std::sort(context->debug_points.begin(), context->debug_points.end(),
              [](uint32_t a, uint32_t b) { return a < b; });
    context->debug_points.resize(
        static_cast<size_t>(std::unique(context->debug_points.begin(),
                                        context->debug_points.end()) -
                            context->debug_points.begin()));
}

void debug_points_lower(CodegenContext *e, VirbuildLowering *d,
                        void (*mark)(CodegenContext *, uint32_t),
                        const uint32_t *record_count)
{
    VirbuildContext *context = e->vir_builder;

    if (context->debug_points.empty() && context->debug_arguments.empty())
        return;
    context->debug_point_done.assign(context->debug_points.size(), 0);
    d->mark = mark;
    d->points = context->debug_points.data();
    d->point_count = context->debug_points.size();
    d->point_done = context->debug_point_done.data();
    context->debug_folded.assign(d->f->insn_count + size_t{1}, 0);
    d->folded = context->debug_folded.data();
    d->record_count = record_count;
    mark(e, context->debug_points.size()); /* (the body's first record) */
}

namespace
{
/* a point's mark, if the lowering made it (UINT32_MAX: none) */
uint32_t debug_point_mark(const VirbuildContext *context, uint32_t point)
{
    const uint32_t *p = std::lower_bound(
        context->debug_points.begin(), context->debug_points.end(), point,
        [](uint32_t a, uint32_t b) { return a < b; });
    auto id = static_cast<uint32_t>(p - context->debug_points.begin());

    if (id == context->debug_points.size() || *p != point ||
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

void debug_ranges_make(CodegenContext *e, const vir::Function *f,
                       const int64_t *slot_offsets,
                       const int64_t *spill_offsets,
                       int (*dwarf_register)(uint8_t))
{
    const VirbuildContext *context = e->vir_builder;

    e->debug_ranges.clear();
    /* (the prologue leaves the arguments' registers alone, and a debugger may
       stop before it) */
    const auto body = static_cast<uint32_t>(context->debug_points.size());
    for (const DebugArgument &a : context->debug_arguments)
        if (const int n = dwarf_register(a.register_byte); n >= 0)
            e->debug_ranges.push_back(
                {.symbol = a.variable,
                 .start = body,
                 .end = body,
                 .kind = codegen::DebugRangeKind::Register,
                 .reg = static_cast<uint8_t>(n),
                 .value = 0,
                 .is_from_entry = true});
    for (const auto &r : context->debug_locations.runs) {
        codegen::DebugRange q = {.symbol = r.variable,
                                 .start = debug_point_mark(context, r.start),
                                 .end = debug_point_mark(context, r.end),
                                 .kind = codegen::DebugRangeKind::Register,
                                 .reg = 0,
                                 .value = 0,
                                 .is_from_entry = false};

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

} // namespace codegen

} // extern "C++"
