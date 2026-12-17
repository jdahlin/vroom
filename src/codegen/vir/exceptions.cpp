/*
 * Exceptions in the VIR builder (SPEC-vir.md 8.8, doc/PLAN-vir-eh.md E5).  In a function where the
 * walker keeps an exception table (walk.h eh_fn: cleanup variables, -fexceptions), a call made while
 * cleanups are live ends its block with an invoke: the normal block continues the walk, the unwind
 * edge goes to the landing pad of the walker's cleanup node live there (walk_eh_call_node), made on
 * first use.  At the end of the body, virbuild_eh_pads builds those pads as x86-64's direct emitter
 * does (arch/x64/codegen/eh.cpp): the landingpad keeps the exception in a variable, each node's
 * cleanup runs and then its parent's, to _Unwind_Resume (resume).  A cleanup's call there unwinds
 * to the terminate pad (catch-all: C++'s __cxa_begin_catch and std::terminate, C's abort).
 *
 * The pads run after the cleanup variables' scopes have ended, when the builder's slot for a
 * variable's frame offset may be another object's (X2): each node keeps the slot its variable had
 * when the node's first call was built, and a pad's cleanup finds that one.
 */
#include <array>
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "builder.h"
#include "common/vector.h"
namespace codegen
{

/* at the start of a function's build: nothing kept from the last one */
VPRIV void virbuild_eh_function_begin(CodegenContext *e)
{
    VirbuildContext *context =
        virbuild_context_get(e); /* (made on a thread's first function) */

    if (context->eh_used && context->eh_node_count) {
        memset(context->eh_pad_blocks, 0,
               context->eh_node_count * sizeof *context->eh_pad_blocks);
        memset(context->eh_node_slots, 0,
               context->eh_node_count * sizeof *context->eh_node_slots);
        memset(context->eh_run_blocks, 0,
               context->eh_node_count * sizeof *context->eh_run_blocks);
    }
    context->eh_terminate_block = 0;
    context->eh_used = false;
}

namespace
{

/* the per-node arrays for nodes 0 .. count - 1, the new entries zero (no limit: a function of thousands of
   cleanup variables) */
void virbuild_eh_nodes_reserve(VirbuildContext *context, uint32_t count)
{
    if (count <= context->eh_node_count)
        return;
    context->eh_pad_blocks = static_cast<uint32_t *>(common::vector_reserve(
        context->eh_pad_blocks, &context->eh_pad_block_capacity, count,
        sizeof *context->eh_pad_blocks));
    context->eh_node_slots = static_cast<uint32_t *>(common::vector_reserve(
        context->eh_node_slots, &context->eh_node_slot_capacity, count,
        sizeof *context->eh_node_slots));
    context->eh_run_blocks = static_cast<uint32_t *>(common::vector_reserve(
        context->eh_run_blocks, &context->eh_run_block_capacity, count,
        sizeof *context->eh_run_blocks));
    uint32_t added = count - context->eh_node_count;
    memset(context->eh_pad_blocks + context->eh_node_count, 0,
           added * sizeof *context->eh_pad_blocks);
    memset(context->eh_node_slots + context->eh_node_count, 0,
           added * sizeof *context->eh_node_slots);
    memset(context->eh_run_blocks + context->eh_node_count, 0,
           added * sizeof *context->eh_run_blocks);
    context->eh_node_count = count;
}

} // namespace

/* the variable a node's pad works on: a cleanup variable, or a catch scope's exception variable */
static uint32_t virbuild_eh_node_variable(CodegenContext *e, uint32_t node)
{
    cc::Context *c = e->compile_context;
    uint32_t s = e->walk_state->cleanup_nodes[node].symbol;

    if (codegen_symbol_attributes(c, s)->catch_count)
        return c->lists[codegen_symbol_attributes(c, s)->catch_list];
    return s;
}

/* a cleanup node's variables: their slots, now, while they are in scope */
static void virbuild_eh_node_slots_note(CodegenContext *e, uint32_t node)
{
    VirbuildContext *context = e->vir_builder;
    WalkState *state = e->walk_state;

    codegen::virbuild_eh_nodes_reserve(context, state->cleanup_node_count + 1);
    for (uint32_t m = node; m && !context->eh_node_slots[m];
         m = state->cleanup_nodes[m].parent) {
        int64_t rel = 0;
        uint32_t s = virbuild_slot_find(
            e, virbuild_walk_local_slot(e, virbuild_eh_node_variable(e, m)), 1,
            &rel);

        context->eh_node_slots[m] = s + 1;
    }
}

/* the block a call made now unwinds to (VIRBUILD_BLOCK_NONE: it is a plain call) */
VPRIV uint32_t virbuild_eh_unwind_block(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    uint32_t node = virbuild_walk_eh_call_node(e);

    if (!node)
        return VIRBUILD_BLOCK_NONE;
    context->eh_used = true;
    if (node == UINT32_MAX) {
        if (!context->eh_terminate_block) {
            context->eh_terminate_block = virbuild_block_new(e);
            context->f.blocks[context->eh_terminate_block].flags |=
                vir::VirBlockFlagLpad;
        }
        return context->eh_terminate_block;
    }
    codegen::virbuild_eh_nodes_reserve(context, node + 1);
    if (!context->eh_pad_blocks[node]) {
        context->eh_pad_blocks[node] = virbuild_block_new(e);
        context->f.blocks[context->eh_pad_blocks[node]].flags |=
            vir::VirBlockFlagLpad;
    }
    virbuild_eh_node_slots_note(e, node);
    return context->eh_pad_blocks[node];
}

/* in a landing pad (the current block): its landingpad with the clauses of chain k (the catch types, a cleanup
   flag), the exception, and with catch scopes the selector in its variable.  Returns the exception. */
static uint32_t virbuild_eh_landingpad(CodegenContext *e,
                                       const CodegenEhChain *k, bool selector)
{
    std::array<uint32_t, 2 + 2 * CODEGEN_EH_CHAIN_TYPES> clauses;
    uint32_t n = 2;

    /* (the landingpad keeps no sign of clauses left out) */
    if (k->overflow)
        codegen_fatal_report(e, 0,
                             "too many exception handlers or allowed types");
    clauses[0] = k->cleanup;
    for (uint32_t i = 0; i < k->count; i++) {
        if (k->types[i] == CODEGEN_EH_FILTER) {
            clauses[n++] = vir::LANDINGPAD_FILTER | k->filter_count;
            for (uint32_t j = 0; j < k->filter_count; j++) {
                codegen_reference_note(
                    e, CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol,
                                              k->filter[j]));
                clauses[n++] = CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol,
                                                      k->filter[j]) +
                               1;
            }
        } else if (k->types[i]) {
            clauses[n++] =
                CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol, k->types[i]) + 1;
        } else {
            clauses[n++] = 0;
        }
    }
    clauses[1] = n - 2;
    uint32_t list = virbuild_extra_append(e, clauses.data(), n);
    uint32_t lp = virbuild_insn_append(e, vir::Op::Landingpad, vir::Type::Multi,
                                       0, list, 0, 0);

    if (selector)
        virbuild_variable_write(
            e, VIRBUILD_SELECTOR_VARIABLE, e->vir_builder->current_block,
            virbuild_insn_append(e, vir::Op::Proj, vir::Type::I32, 0, lp, 1,
                                 0));
    return virbuild_insn_append(e, vir::Op::Proj, vir::Type::Ptr, 0, lp, 0, 0);
}

/* the clauses of the pad of walker node m: every catch type of the scopes around it (to the first catch (...)), a
   cleanup flag when a cleanup runs on the way */
static void virbuild_eh_chain(CodegenContext *e, uint32_t m, CodegenEhChain *k)
{
    WalkState *state = e->walk_state;

    memset(k, 0, sizeof *k);
    for (; m; m = state->cleanup_nodes[m].parent)
        codegen_eh_chain_node(k, e->compile_context,
                              state->cleanup_nodes[m].symbol);
}

static void virbuild_eh_runtime_call(CodegenContext *e, uint32_t fn,
                                     uint32_t exception)
{
    uint32_t ref = CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol, fn);

    codegen_reference_note(e, ref);
    if (exception) { /* fn(exception), through a slot as the walker passes arguments */
        int64_t slot = virbuild_walk_slot_permanent(e, 8, 8);
        CodegenLvalue l = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = slot};
        int r = virbuild_treg(e);

        virbuild_register_write(e, r, exception);
        virbuild_store(e, r, &l, 8);
        virbuild_tfree(e, r);
        virbuild_walk_call_slot_argument(e, fn, slot);
        return;
    }
    CodegenValue v = virbuild_call(e, ref, nullptr, nullptr, 0, false, nullptr,
                                   codegen_type_primitive(cc::AstTypeVoid));
    (void)v;
}

/* the landing pads, at the end of the body (in front of the return label, which the body jumps to) */
VPRIV void virbuild_eh_pads(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    WalkState *state = e->walk_state;
    cc::Context *c = e->compile_context;
    uint32_t n = state->cleanup_node_count, resume = 0;
    bool any = false, catches = false;

    if (!context->eh_used)
        return;
    codegen::virbuild_eh_nodes_reserve(context, n + 1);
    uint32_t *run = context->eh_run_blocks;
    for (uint32_t m = 1; m <= n; m++)
        if (context->eh_pad_blocks[m])
            for (uint32_t k = m; k && k <= n && !run[k];
                 k = state->cleanup_nodes[k].parent) {
                uint32_t count = 0;
                const uint32_t *h = codegen_catch_scope(
                    c, state->cleanup_nodes[k].symbol, &count);
                bool closes = false;

                run[k] = virbuild_block_new(e), any = true;
                if (h)
                    catches = true;
                for (uint32_t i = 0; h && i < count; i++)
                    if (!h[2 * i])
                        closes =
                            true; /* (a catch (...): nothing outside it is reached) */
                if (closes)
                    break;
            }
    /* (unreachable too: the block after a noreturn call, which the walker
       leaves open, as a label after it would close it with a branch) */
    virbuild_jump(e, state->return_label);
    state->eh_in_pads = 1;
    resume = virbuild_block_new(e);
    /* the pads: the exception kept, then the node's cleanups */
    for (uint32_t m = 1; m <= n; m++) {
        if (!context->eh_pad_blocks[m])
            continue;
        CodegenEhChain chain;

        context->current_block = context->eh_pad_blocks[m];
        e->is_reachable = true;
        virbuild_eh_chain(e, m, &chain);
        virbuild_variable_write(e, VIRBUILD_EXCEPTION_VARIABLE,
                                context->current_block,
                                virbuild_eh_landingpad(e, &chain, catches));
        virbuild_branch_emit(e, run[m]);
    }
    /* each node's cleanup, then its parent's (the outermost's: resume) */
    for (uint32_t m = n; any && m >= 1; m--) {
        if (!run[m])
            continue;
        uint32_t p = state->cleanup_nodes[m].parent, next = resume, count = 0;
        const uint32_t *h =
            codegen_catch_scope(c, state->cleanup_nodes[m].symbol, &count);

        if (p && p <= n && run[p])
            next = run[p];
        context->current_block = run[m];
        e->is_reachable = true;
        /* the variable's own slot, whatever owns its offset now */
        VIRBUILD_ARRAY_GROW(context->active_slots, context->active_slot_count,
                            context->active_slot_capacity, 1);
        context->active_slots[context->active_slot_count++] =
            context->eh_node_slots[m] - 1;
        uint32_t depth = context->active_slot_count;

        if (h) { /* a catch scope: the exception to its variable, then each handler whose type the selector names */
            CodegenLvalue var = {.kind = CodegenLvalueFrame,
                                 .align = 8,
                                 .offset = virbuild_walk_local_slot(
                                     e, virbuild_eh_node_variable(e, m))};
            int r = virbuild_treg(e);
            bool all = false;

            virbuild_register_write(
                e, r,
                virbuild_variable_read(e, VIRBUILD_EXCEPTION_VARIABLE, run[m],
                                       vir::Type::Ptr));
            virbuild_store(e, r, &var, 8);
            virbuild_tfree(e, r);
            for (uint32_t i = 0; i < count && !all; i++) {
                uint32_t target =
                    virbuild_walk_user_label_find(e, h[2 * i + 1]);

                if (!h[2 * i]) {
                    virbuild_jump(e, target);
                    all = true;
                    break;
                }
                if (h[2 * i] & AST_CATCH_FILTER) {
                    /* a filter's selector is negative */
                    uint32_t sel = virbuild_value_convert(
                        e,
                        virbuild_variable_read(e, VIRBUILD_SELECTOR_VARIABLE,
                                               context->current_block,
                                               vir::Type::I32),
                        vir::Type::I32);
                    uint32_t zero =
                        virbuild_constant_integer(e, vir::Type::I32, 0);
                    uint32_t cond =
                        virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                             virbuild_integer_condition_code(
                                                 lex::LexTokenLess, true),
                                             sel, zero, 0);

                    virbuild_branch_if(e, cond, target, true);
                    continue;
                }
                uint32_t id = virbuild_insn_append(
                    e, vir::Op::Ehtypeid, vir::Type::I32, 0,
                    CODEGEN_REFERENCE_MAKE(
                        CodegenReferenceSymbol,
                        codegen_symbol_canonical(c, h[2 * i])),
                    0, 0);
                uint32_t sel = virbuild_value_convert(
                    e,
                    virbuild_variable_read(e, VIRBUILD_SELECTOR_VARIABLE,
                                           context->current_block,
                                           vir::Type::I32),
                    vir::Type::I32);
                uint32_t cond =
                    virbuild_insn_append(e, vir::Op::Icmp, vir::Type::I32,
                                         virbuild_integer_condition_code(
                                             lex::LexTokenEqualEqual, false),
                                         sel, id, 0);

                virbuild_branch_if(e, cond, target, true);
            }
            if (context->active_slot_count == depth)
                context->active_slot_count--;
            if (!all)
                virbuild_branch_emit(e, next);
            continue;
        }
        state->eh_in_pads = 2;
        virbuild_walk_cleanup_call(e, state->cleanup_nodes[m].symbol);
        state->eh_in_pads = 1;
        if (context->active_slot_count == depth)
            context->active_slot_count--;
        virbuild_branch_emit(e, next);
    }
    context->current_block = resume;
    e->is_reachable = true;
    virbuild_block_terminate(e, vir::Op::Resume,
                             virbuild_variable_read(e,
                                                    VIRBUILD_EXCEPTION_VARIABLE,
                                                    resume, vir::Type::Ptr),
                             0, 0, 0);
    /* the terminate pad, of a cleanup's call that throws ([except.terminate]) */
    if (context->eh_terminate_block) {
        context->current_block = context->eh_terminate_block;
        e->is_reachable = true;
        CodegenEhChain all;

        memset(&all, 0, sizeof all);
        all.types[all.count++] = 0;
        all.closed = true;
        uint32_t x = virbuild_eh_landingpad(e, &all, catches);

        if (c->eh_begin_catch_sym)
            virbuild_eh_runtime_call(e, c->eh_begin_catch_sym, x);
        virbuild_eh_runtime_call(e, c->eh_terminate_sym, 0);
        virbuild_block_terminate(e, vir::Op::Trap, 0, 0, 0, 0);
    }
    e->is_reachable = false;
    state->eh_in_pads = 0;
}
} // namespace codegen
