/* arm64 lowering of VIR: returns, jumps between blocks and sibling-call candidates. */
module;

#include <stdint.h>
#include "port/stack-guard.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

/* the block a branch to t ends up in: past blocks that are a lone br without moves */
uint32_t a64_vir_block_chase(A64VirContext *context, uint32_t t)
{
    return context->chases[t];
}

/* a return: the epilogue and ret, or a jump to the shared one (a64_function_finish decides) */
void a64_vir_return_lower(A64VirContext *context)
{
    CodegenContext *e = context->context;
    A64Record *t = nullptr;

    if (!e->is_reachable)
        return;
    a64_vir_scalable_callee_saved(context, true, RX16);
    a64_vir_scalable_result_load(context);
    if (e->canary_needed)
        codegen::a64_canary_check_emit(e);
    t = a64_record_emit(e, A64OpTail);
    t->condition = 4;
    t->shift = context->is_before_save_point;
    t->label = context->return_label;
    e->label_reference_counts[context->return_label]++;
    e->is_reachable = false;
}

/*
 * Block t may be copied to the end of a block that jumps to it (tail duplication, as
 * LLVM's block placement): a return (its epilogue, or the jump to the shared one,
 * a64_function_finish's choice), and a lone br (its edge's moves, then on) up to 8 deep.
 * Copies of blocks with work in them (a loop's test at the end of the latch) measured
 * more instructions on speedtest1: their constants and edge moves are lowered again.
 */
/* from block b's code, on to block t (an edge without moves left): a jump, or a copy of t */
void a64_vir_goto_emit(A64VirContext *context, uint32_t b, uint32_t t)
{
    /* into a loop whose test is at its bottom (a64_vir_blocks_order): a copy of the test here, so that
	 * the way in costs no jump (loop rotation with the guard, as LLVM's) */

    if (context->is_before_save_point &&
        vir::block_dominates(
            context->function, context->save_point,
            t)) { /* to the save point: its code runs behind the prologue */
        a64_jump_emit(context->context, context->labels[t]);
        return;
    }
    if (vir::layout_duplicate(context->function, context->loops,
                              a64_vir_thread_state_instance.head_labels.data(),
                              b, t, a64_vir_block_fallthrough(context),
                              static_cast<unsigned>(context->dup))) {
        int d = context->dup++;

        virbuild_lower_block(&context->drv, t);
        context->dup = d;
        return;
    }
    a64_jump_emit(context->context, a64_vir_block_label(context, t));
}

/* the call at i will be a sibling call (a64_vir_call_lower's test, before the registers are known) */
bool a64_vir_call_is_sibling_candidate(A64VirContext *context, uint32_t b,
                                       uint32_t i)
{
    const vir::Function *f = context->function;
    uint32_t ng = a64::vir_signature_word_count(&f->extra[f->insns[i].b]);
    auto *a = VALLOCA(A64VirArgument, ng + 1);
    int32_t stk = 0;

    a64_vir_arguments_assign(f->target, &f->extra[f->insns[i].b],
                             common::vspan(a, ng), &stk);
    return !stk &&
           virbuild_call_is_sibling(context->context, context->function,
                                    context->ret32, context->tail, b, i);
}

/* instruction i of block b, its operands collected; res its result's register */
} // namespace codegen

} // extern "C++"
