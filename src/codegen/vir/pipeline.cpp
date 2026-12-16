/* The builder's pipeline: the pass table run in order (pass-table.c), sealing, the dead-slot scan and the emission into VIR. */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "pass-table.h"
#include "common/span.h"
namespace codegen
{

/* emission */
VPRIV bool virbuild_function_to_vir(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    cc::Context *c = e->compile_context;
    vir::Function *f = &V->f;
    uint32_t lastloc = UINT32_MAX;

    for (uint32_t s = 0; s < V->slot_count; s++)
        V->slots[s].final_slot = VIRBUILD_BLOCK_NONE;

    uint32_t selected = 0;
    if ((T(c, SymbolInfo::of(c, e->walk_state->function_symbol, false).type)
             ->flags &
         cc::AstTypeFlagVariadic)) {
        selected = vir::VirFunctionFlagVariadic;
    } else {
        selected = 0;
    }
    vir::Target target = vir::Target::A64Linux;
    if (CODEGEN_IS_X64(c))
        target = vir::Target::X8664linux;
    else if (CODEGEN_IS_DARWIN(c))
        target = vir::Target::A64Darwin;
    vir::function_begin(f, target,
                        CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol,
                                               e->walk_state->function_symbol),
                        selected);
    if (V->eh_used) { /* exceptions: the personality routine (frontend/c ast_builder_exceptions_ready) */
        f->flags |= vir::VirFunctionFlagEh;
        f->personality = CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol,
                                                c->eh_personality_sym);
    }
    VIRBUILD_ARRAY_GROW(V->value_map, 0, V->value_map_capacity,
                        V->insn_count + 1);
    memset(V->value_map, 0,
           static_cast<size_t>(V->insn_count) * sizeof *V->value_map);
    for (uint32_t i = 0; i < V->block_order_count; i++)
        V->blocks[V->block_order[i]].final_block = i;
    f->signature = vir::extra_add(
        f, &V->extra[V->function_signature],
        3 + 2 * VIR_SIGNATURE_GROUP_COUNT(V->extra[V->function_signature]));
    codegen::debug_values_sort(e);
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];
        uint32_t debug_next = 0;

        if (vir::block_add(f, 0) == VIR_BLOCK_NONE)
            return false;
        if (V->blocks[b].is_landing_pad)
            f->blocks[f->block_count - 1].flags |= vir::VirBlockFlagLpad;
        if (V->debug_value_count) { /* (the block's noted values: sorted by block) */
            uint32_t lo = 0, hi = V->debug_value_count;

            while (lo < hi) {
                uint32_t m = (lo + hi) / 2;

                if (V->debug_values[m].block < b)
                    lo = m + 1;
                else
                    hi = m;
            }
            debug_next = lo;
        }
        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next) {
            VirbuildPreirInsn *x = &V->insns[q];

            codegen::debug_values_emit(e, b, &debug_next, q);
            if (x->insn.op == vir::Op::Memset &&
                (x->insn.flags & VIRBUILD_MEMSET_LIFETIME_FLAG))
                continue; /* (a lifetime marker) */
            if (x->location != lastloc) {
                vir::location_add(f, x->location);
                lastloc = x->location;
            }
            if (!virbuild_to_vir_insn_emit(e, q, b))
                return false;
        }
        if (!V->blocks[b].terminator) {
            V->failure_reason = VIRBUILD_FAILURE(block_without_terminator);
            return false;
        }
        codegen::debug_values_emit(e, b, &debug_next, 0);
        if (!virbuild_to_vir_insn_emit(e, V->blocks[b].terminator, b))
            return false;
    }
    codegen::debug_locals_in_memory(e);
    if (V->indirect_count && V->indirect_dispatch != VIRBUILD_BLOCK_NONE) {
        if (!V->blocks[V->indirect_dispatch].is_reachable)
            virbuild_fail(e, VIRBUILD_FAILURE(label_address));
        uint32_t list =
            V->insns[V->blocks[V->indirect_dispatch].terminator].insn.c;
        for (uint32_t k = 0; k < V->indirect_count; k++)
            f->blocks[V->blocks[V->extra[list + 1 + k]].final_block].flags |=
                vir::VirBlockFlagAddr;
    }
    if (vir::is_failed())
        return false;
    return true;
}

/* the passes of the table (pass-table.c) in order; with -fvir-passes given, through the instrumented
   step (timing, leaving out, checking); false: the function cannot go through VIR (V->why) */
VPRIV bool virbuild_function_emit(CodegenContext *e, uint32_t first_row)
{
    const VirbuildPassSwitch *w = &e->unit->vir_pass_switch;
    uint32_t n = 0, valid = 0;
    const VirbuildPass *t = virbuild_pass_list(&n);
    bool last =
        false; /* what the last row without VIRBUILD_PASS_FLAG_IF_PREVIOUS_CHANGED returned */

    for (uint32_t i = first_row; i < n; i++) {
        const VirbuildPass *p = &t[i];
        bool changed = false;

        /* (-O1 runs the required rows alone, whatever -fvir-passes asks: verify or time at -O1
           checks -O1's pipeline) */
        uint32_t below = VirbuildPassFlagRequired | VirbuildPassFlagBelowO2;

        if (e->unit->options->opt == 1)
            below |= VirbuildPassFlagFromO1;
        if (e->unit->options->opt < 2 && !(p->flags & below))
            continue;
        if (e->unit->options->opt >= 2 && (p->flags & VirbuildPassFlagBelowO2))
            continue;
        /* (BelowO2 and FromO1: -O1 alone) */
        if (e->unit->options->opt == 0 &&
            (p->flags & VirbuildPassFlagBelowO2) &&
            (p->flags & VirbuildPassFlagFromO1))
            continue;
        if ((p->flags & VirbuildPassFlagIfPreviousChanged) && !last)
            continue;
        if ((p->flags & VirbuildPassFlagTargetX64) &&
            !CODEGEN_IS_X64(e->compile_context))
            continue;
        if (w->skip.has(i))
            changed = false;
        else if (!w->active)
            changed = virbuild_pass_step(e, p);
        else
            changed = virbuild_pass_step_instrumented(e, i, &valid);
        if (!(p->flags &
              (VirbuildPassFlagIfPreviousChanged | VirbuildPassFlagPassesLast |
               VirbuildPassFlagTargetX64)))
            last = changed;
        if (w->dump_after == i + 1 ||
            (w->dump_after_all && i + 1 >= w->dump_after &&
             !(w->skip.has(i)))) {
            codegen::virbuild_function_dump_after(e, i);
            if (e->compile_context->o->vir_aid.dump_only && !w->dump_after_all)
                break; /* (-fvir-dump-only: the later passes are not wanted) */
        }
    }
    if (w->dump_after_all)
        codegen::virbuild_dump_slots_unnumber(e);
    return true;
}
} // namespace codegen
