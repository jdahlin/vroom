/* builder.cpp: the state of a function's compilation through VIR (VirbuildContext): made, asked and freed. */
module;

#include "port/jump.h"
#include <algorithm>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include "common/attributes.h"
#include "common/fail.h"

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

VirbuildContext *virbuild_context_get(CodegenContext *e)
{
    if (!e->vir_builder) {
        e->vir_builder =
            static_cast<VirbuildContext *>(calloc(1, sizeof(VirbuildContext)));
        if (!e->vir_builder)
            common::out_of_memory();
    }
    return e->vir_builder;
}

VNORETURN VCOLD void virbuild_fail(CodegenContext *e, const char *why)
{
    if (!e->vir_failure_reason)
        e->vir_failure_reason = why;
    VLONGJMP(e->bail_jump, 1);
}

/* Each request invalidates earlier views into this worker's scratch storage. */
void *virbuild_pass_scratch_get(CodegenContext *e, uint64_t bytes)
{
    void *buf = nullptr;
    if (bytes <= SIZE_MAX) {
        buf = common::vscratch_get(&e->vir_builder->pass_scratch,
                                   static_cast<size_t>(bytes));
    } else {
        buf = nullptr;
    }
    if (!buf)
        virbuild_fail(e, virbuild_failure(VirbuildFailureOutOfMemory));
    return buf;
}

vir::Target virbuild_target(const cc::Unit *c)
{
    if (target_is_x64(c))
        return vir::Target::X8664linux;
    if (target_is_darwin(c))
        return vir::Target::A64Darwin;
    if (target_is_winarm64(c))
        return vir::Target::A64Windows;
    if (c->o->target == pp::PpWasm32)
        return vir::Target::Wasm32;
    if (target_is_wasm(c))
        return vir::Target::Wasm64;
    return vir::Target::A64Linux;
}

bool virbuild_reads_floating_environment(const CodegenContext *e)
{
    return e->unit->options->fp_environment ||
           e->compile_context->floating_environment ||
           (e->vir_builder->f.flags & vir::VirFunctionFlagFenv);
}

void indirect_target_add(CodegenContext *e, uint32_t ref, uint32_t block)
{
    VirbuildContext *context = e->vir_builder;
    context->indirect_targets.push_back({.reference = ref, .block = block});
}

void virbuild_ecx_free(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    if (!context)
        return;
    common::vscratch_destroy(&context->pass_scratch);
    context->indirect_targets.release();
    context->label_places.release();
    vir::debug_locations_free(&context->debug_locations);
    context->debug_points.release();
    context->debug_arguments.release();
    context->debug_point_done.release();
    context->debug_folded.release();
    context->lowering_slots.release(), context->lowering_spills.release(),
        context->lowering_labels.release(), context->lowering_uses.release(),
        context->lowering_jumps.release(),
        context->lowering_edge_labels.release(),
        context->lowering_edge_written.release(),
        context->lowering_layout.release();
    context->lowering_parameters.release();
    free(context);
    e->vir_builder = nullptr;
}

} // namespace codegen

} // extern "C++"
