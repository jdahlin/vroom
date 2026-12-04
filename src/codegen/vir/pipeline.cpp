/* The builder's pipeline: the pass table run in order (pass-table.c), sealing, the dead-slot scan and the emission into VIR. */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "vectorize.h"
#include "pass-table.h"
#include "common/span.h"

/* seal: every placeholder gets its operands, then trivial ones go */
VPRIV void virbuild_blocks_seal(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;

    V->sealing = true;
    VIRBUILD_ARRAY_GROW(V->forward, 0, V->forward_capacity, V->insn_count + 1);
    for (uint32_t i = 0; i < V->insn_count; i++)
        V->forward[i] = i;
    virbuild_dominator_ssa_begin(e);
    for (auto entry : V->block_order_range()) {
        uint32_t b = entry;

        for (uint32_t p = V->blocks[b].first_parameter; p; p = V->insns[p].next)
            if (V->insns[p].insn.b == VIRBUILD_BLOCK_NONE)
                virbuild_parameter_operands_fill(e, p, b);
    }
    virbuild_dominator_ssa_end(e);
}

/* stores to a slot that is not exposed and that nothing reads are dead */
VPRIV void virbuild_slot_uses_compute(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;

    for (uint32_t s = 0; s < V->slot_count; s++)
        V->slots[s].used = 0, V->slots[s].final_slot = VIRBUILD_BLOCK_NONE;
    for (auto entry : V->block_order_range())
        for (uint32_t q = V->blocks[entry].first_insn; q; q = V->insns[q].next)
            if (V->insns[q].insn.op == vir::VIR_OP_LOAD &&
                V->insns[q].slot_plus_one)
                V->slots[V->insns[q].slot_plus_one - 1].used = 1;
}

/* emission */
VPRIV bool virbuild_function_to_vir(codegen_context *e)
{
    virbuild_context *V = e->vir_builder;
    cc::Context *c = e->compile_context;
    vir::Function *f = &V->f;
    uint32_t lastloc = UINT32_MAX;

    uint32_t selected;
    if ((T(c, c->syms[e->walk_state->function_symbol].ty)->flags &
         cc::AST_TYPE_FLAG_VARIADIC)) {
        selected = vir::VIR_FUNCTION_FLAG_VARIADIC;
    } else {
        selected = 0;
    }
    vir::function_begin(f,
                        CODEGEN_IS_X64(c)      ? vir::VIR_TARGET_X86_64_LINUX
                        : CODEGEN_IS_DARWIN(c) ? vir::VIR_TARGET_A64_DARWIN
                                               : vir::VIR_TARGET_A64_LINUX,
                        CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL,
                                               e->walk_state->function_symbol),
                        selected);
    if (V->eh_used) { /* exceptions: the personality routine (frontend/c ast_builder_exceptions_ready) */
        f->flags |= vir::VIR_FUNCTION_FLAG_EH;
        f->personality = CODEGEN_REFERENCE_MAKE(CODEGEN_REFERENCE_SYMBOL,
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
    for (uint32_t i = 0; i < V->block_order_count; i++) {
        uint32_t b = V->block_order[i];

        if (vir::block_add(f, 0) == VIR_BLOCK_NONE)
            return false;
        if (V->blocks[b].is_landing_pad) {
            /* (a pad takes no parameters: 8.8; values reach it through
               slots.  One the SSA construction placed and found trivial
               is forwarded: it is none) */
            bool live = false;
            for (uint32_t p = V->blocks[b].first_parameter; p;
                 p = V->insns[p].next)
                live = live || V->forward[p] == p;
            if (live) {
                V->failure_reason = VIRBUILD_FAILURE(exceptions);
                snprintf(V->failure_detail, sizeof V->failure_detail,
                         "a landing pad takes parameters");
                return false;
            }
            f->blocks[f->block_count - 1].flags |= vir::VIR_BLOCK_FLAG_LPAD;
        }
        for (uint32_t p = V->blocks[b].first_parameter; p; p = V->insns[p].next)
            if (V->forward[p] == p && !(V->value_map[p] = vir::insn_add(
                                            f, vir::VIR_OP_BPARAM,
                                            V->insns[p].insn.type, 0, 0, 0, 0)))
                return false;
        for (uint32_t q = V->blocks[b].first_insn; q; q = V->insns[q].next) {
            virbuild_preir_insn *x = &V->insns[q];

            if (virbuild_value_resolve(V, q) != q)
                continue;
            if (virbuild_promote_store_is_dead(V, q) ||
                (x->insn.op == vir::VIR_OP_MEMSET &&
                 (x->insn.flags & VIRBUILD_MEMSET_LIFETIME_FLAG)) ||
                (x->insn.op == vir::VIR_OP_STORE && x->slot_plus_one &&
                 !(x->insn.flags & vir::VIR_INSN_FLAG_VOL) &&
                 !V->slots[x->slot_plus_one - 1].exposed &&
                 !V->slots[x->slot_plus_one - 1].is_pinned &&
                 !V->slots[x->slot_plus_one - 1].used))
                continue; /* (a dead store) */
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
        if (!virbuild_to_vir_insn_emit(e, V->blocks[b].terminator, b))
            return false;
    }
    if (V->indirect_count && V->indirect_dispatch != VIRBUILD_BLOCK_NONE) {
        if (!V->blocks[V->indirect_dispatch].is_reachable)
            virbuild_fail(e, VIRBUILD_FAILURE(label_address));
        uint32_t list =
            V->insns[V->blocks[V->indirect_dispatch].terminator].insn.c;
        for (uint32_t k = 0; k < V->indirect_count; k++)
            f->blocks[V->blocks[V->extra[list + 1 + k]].final_block].flags |=
                vir::VIR_BLOCK_FLAG_ADDR;
    }
    if (vir::is_failed())
        return false;
    return true;
}

/* the passes of the table (pass-table.c) in order; with -fvir-passes given, through the instrumented
   step (timing, leaving out, checking); false: the function cannot go through VIR (V->why) */
VPRIV bool virbuild_function_emit(codegen_context *e)
{
    const virbuild_pass_switch *w = &e->unit->vir_pass_switch;
    uint32_t n, valid = 0;
    const virbuild_pass *t = virbuild_pass_list(&n);
    bool last =
        false; /* what the last row without VIRBUILD_PASS_FLAG_IF_PREVIOUS_CHANGED returned */

    for (uint32_t i = 0; i < n; i++) {
        const virbuild_pass *p = &t[i];
        bool changed;

        if (e->unit->options->opt < 2 && !w->active &&
            !(p->flags & VIRBUILD_PASS_FLAG_REQUIRED))
            continue;
        if ((p->flags & VIRBUILD_PASS_FLAG_IF_PREVIOUS_CHANGED) && !last)
            continue;
        if (!w->active)
            changed = virbuild_pass_step(e, p);
        else if (w->skip >> i & 1)
            changed = false;
        else
            changed = virbuild_pass_step_instrumented(e, i, &valid);
        if (!(p->flags & VIRBUILD_PASS_FLAG_IF_PREVIOUS_CHANGED))
            last = changed;
    }
    return true;
}
