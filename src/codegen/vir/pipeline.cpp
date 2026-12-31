/* The builder's pipeline: the pass table run in order (pass-table.c), and the end of the walk. */
module;

#include <algorithm>
#include <stdint.h>

#include <stdlib.h>
#include <string.h>
module codegen;

import :internal;
import :walk;
import :builder;

extern "C++" {

namespace codegen
{

/* a block with nothing in it that only jumps on: its predecessors jump on directly */
static void virbuild_empty_blocks_thread(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;

    if (f->debug_value_count)
        vir::debug_values_sort(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Insn *t =
            &f->insns[f->blocks[b].first + f->blocks[b].insn_count - 1];
        vir::OperandIterator it = {};
        uint32_t *to = nullptr;

        /* (an invoke's normal block has it as its only predecessor; its
           unwind block is a pad; an asm goto's targets are its own) */
        if (!f->blocks[b].insn_count ||
            b == e->vir_builder->indirect_dispatch ||
            t->op == vir::Op::Invoke || t->op == vir::Op::Asmgoto)
            continue;
        it = vir::operand_iterator(f, t, true);
        while ((to = vir::operand_iterator_next(&it)))
            for (int hop = 0; hop < 64 && *to; hop++) {
                const vir::Block &q = f->blocks[*to];
                const vir::Insn &jump = f->insns[q.first];
                /* (-g: a scope that ends in it keeps it) */
                const vir::DebugValue *begin = f->debug_values;
                const vir::DebugValue *end = begin + f->debug_value_count;
                const vir::DebugValue *at = std::lower_bound(
                    begin, end, q.first,
                    [](const vir::DebugValue &d, uint32_t first) {
                        return d.before < first;
                    });

                /* (a marked back edge is delete-loops' to read) */
                if (q.insn_count != 1 || (q.pad & VIRBUILD_BLOCK_WRITES) ||
                    (at != end && at->before == q.first) ||
                    jump.op != vir::Op::Br ||
                    (jump.flags & vir::VirInsnFlagFinite) || jump.a == *to)
                    break;
                *to = jump.a;
            }
    }
}

/* what the walk left, made a VIR function: its signature, the blocks no
   one filled, the address-taken labels, the joins */
bool virbuild_function_finish(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    cc::Unit *c = e->compile_context;
    vir::Function *f = &context->f;

    if (context
            ->eh_used) { /* exceptions: the personality routine (frontend/cplusplus/c ast_builder_exceptions_ready) */
        f->flags |= vir::VirFunctionFlagEh;
        f->personality =
            reference_make(CodegenReferenceSymbol, c->eh_personality_sym);
    }
    f->signature = context->function_signature;
    codegen::debug_locals_in_memory(e);
    context->current_block = VIRBUILD_BLOCK_NONE; /* (no more records) */
    if (!context->indirect_targets.empty() &&
        context->indirect_dispatch != VIRBUILD_BLOCK_NONE) {
        uint32_t list =
            f->insns[f->blocks[context->indirect_dispatch].first +
                     f->blocks[context->indirect_dispatch].insn_count - 1]
                .c;

        for (uint32_t k = 0; k < context->indirect_targets.size(); k++)
            f->blocks[f->extra[list + 1 + k]].flags |= vir::VirBlockFlagAddr;
    }
    /* a label nothing defines: its block is reached by nothing, and canon drops it */
    uint32_t unfilled = 0;

    for (uint32_t b = 0; b < f->block_count; b++) {
        vir::Block &k = f->blocks[b];

        if (k.first != VIRBUILD_BLOCK_NONE && k.insn_count) {
            if (!vir::opcode_is_terminator(
                    f->insns[k.first + k.insn_count - 1].op))
                virbuild_fail(
                    e, virbuild_failure(VirbuildFailureBlockWithoutTerminator));
            continue;
        }
        k.first = VIRBUILD_BLOCK_NONE;
        k.insn_count = 0;
        virbuild_block_insn_append(e, b, vir::Op::Trap, vir::Type::Void, 0, 0,
                                   0, 0);
        k.pad |= VIRBUILD_BLOCK_UNFILLED;
        unfilled++;
    }
    virbuild_empty_blocks_thread(e);
    /* the joins' predecessors, and what is reached where that matters */
    bool check = unfilled || !context->indirect_targets.empty();

    if (check) {
        if (!vir::dominators_build(f))
            return false;
    } else if (!vir::cfg_build(f)) {
        return false;
    }
    if (check)
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block &k = f->blocks[b];
            bool reached = k.immediate_dominator != vir::BLOCK_NONE;

            if (reached && (k.pad & VIRBUILD_BLOCK_UNFILLED))
                virbuild_fail(
                    e, virbuild_failure(VirbuildFailureBlockWithoutTerminator));
            if (!reached && !context->indirect_targets.empty() &&
                b == context->indirect_dispatch)
                virbuild_fail(e, virbuild_failure(VirbuildFailureLabelAddress));
        }
    for (auto &block : common::vspan(f->blocks, f->block_count))
        block.pad = 0;
    context->is_walked = true;
    return virbuild_joins_store(e) && !vir::is_failed();
}

/* whether a target's own row is of the target compiled for */
static bool virbuild_pass_is_of_target(const CodegenContext *e,
                                       const struct VirbuildPass *p)
{
    if ((p->flags & VirbuildPassFlagTargetX64) &&
        target_is_x64(e->compile_context))
        return true;
    return (p->flags & VirbuildPassFlagTargetWasmSimd) &&
           virbuild_has_wasm_simd(e);
}

/* each `data` is an address in the object behind the function (function-data.cpp), equal ones the same.  Behind
   the passes and no row of theirs: a dump of the function would not have what is in the tables */
static void virbuild_data_place(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;
    const uint32_t symbol = e->walk_state->function_symbol;
    common::vector<uint32_t> words;
    bool any = false;

    for (uint32_t v = f->constant_count; v < f->insn_count && !any; v++)
        any = f->insns[v].op == vir::Op::Data;
    if (!any) {
        e->function_data.clear();
        return;
    }
    const uint32_t count = f->block_count;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < count; b++) {
        const vir::Block block = f->blocks[b];
        bool has = false;

        for (uint32_t v = block.first; v < block.first + block.insn_count; v++)
            has = has || f->insns[v].op == vir::Op::Data;
        if (!has)
            continue;
        ed.block_restart(b);
        for (uint32_t v = block.first; v < block.first + block.insn_count;
             v++) {
            if (f->insns[v].op != vir::Op::Data) {
                ed.copy(v);
                continue;
            }
            const uint32_t *own = &f->extra[f->insns[v].a];
            uint32_t at = 0; /* (aligned as a 64-bit element is) */
            while (at < words.size() &&
                   (at + own[0] > words.size() ||
                    !std::equal(own + 1, own + 1 + own[0], &words[at])))
                at += 2;
            if (at >= words.size()) {
                at = words.size();
                for (uint32_t i = 0; i < own[0]; i++)
                    words.push_back(own[1 + i]);
                if (words.size() % 2)
                    words.push_back(0);
            }
            ed.replace(v, ed.insert({.op = vir::Op::Symaddr,
                                     .type = vir::Type::Ptr,
                                     .a = reference_make(CodegenReferenceTable,
                                                         symbol),
                                     .b = at * 4},
                                    v));
        }
    }
    function_data_queue(e, symbol, words.data(), words.size());
    if (!ed.finish())
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
}

/* the rows of the table (pass-table.c) from first_row up to end_row in order; with -fvir-passes given, through the instrumented
   step (timing, leaving out, checking); false: the function cannot go through VIR (V->why) */
static const char *const hack_skip = getenv("HACK_SKIP");
bool virbuild_function_emit(CodegenContext *e, uint32_t first_row,
                            uint32_t end_row)
{
    const VirbuildPassSwitch *w = &e->unit->vir_pass_switch;
    uint32_t n = 0;
    const VirbuildPass *t = virbuild_pass_list(&n);
    const bool measures = e->measures_inline_cost;
    /* (all is also what is done to a function before it is inlined, for vtest vir-equiv) */
    const bool dumps = !measures || (e->reduces_functions && w->dump_after_all);
    n = std::min(n, end_row);
    if (e->unit->options->fp_environment ||
        e->compile_context->floating_environment)
        e->vir_builder->f.flags |= vir::VirFunctionFlagFenv;
    /* (here and not in a pass: a pass does not change what a call is) */
    if (e->unit->options->opt >= 1)
        virbuild_calls_note_purity(e);
    bool last =
        false; /* what the last row without VIRBUILD_PASS_FLAG_IF_PREVIOUS_CHANGED returned */

    /* (LLVM's inliner stops at as many rounds of calls that became direct) */
    constexpr uint32_t RESTART_MAX = 4;
    uint32_t restarts = 0;
    uint32_t hack_until =
        e->hack_reduced ? virbuild_pass_row("if-conversion") : 0;

    for (uint32_t i = first_row; i < n; i++) {
        const VirbuildPass *p = &t[i];
        bool changed = false;

        /* (-O1 runs the required rows alone, whatever -fvir-passes asks: verify or time at -O1
           checks -O1's pipeline) */
        uint32_t below = VirbuildPassFlagRequired | VirbuildPassFlagBelowO2 |
                         VirbuildPassFlagEveryLevel;

        if (e->unit->options->opt == 1)
            below |= VirbuildPassFlagFromO1;
        if (e->unit->options->opt < 2 && !(p->flags & below))
            continue;
        if (e->unit->options->opt >= 2 && (p->flags & VirbuildPassFlagBelowO2))
            continue;
        /* (with BelowO2: -O1 alone; a required row too is for what -O1 leaves it) */
        if (hack_skip && e->unit->options->opt == 0 && strstr(hack_skip, p->name)) /* HACK */
            continue;
        if (e->unit->options->opt == 0 && (p->flags & VirbuildPassFlagFromO1))
            continue;
        if (hack_until && i <= hack_until &&
            !(p->flags & (VirbuildPassFlagOwnForm | VirbuildPassFlagsTarget)))
            continue;
        if ((p->flags & VirbuildPassFlagIfPreviousChanged) && !last)
            continue;
        if ((p->flags & VirbuildPassFlagOwnForm) && e->reduces_functions)
            continue;
        /* (a function with a target's instructions is not inlined) */
        if ((p->flags & VirbuildPassFlagsTarget) &&
            (e->reduces_functions || !virbuild_pass_is_of_target(e, p))) {
            if (p->flags & VirbuildPassFlagTargetAsked)
                last = false;
            continue;
        }
        if (w->skip.has(i))
            changed = false;
        else if (!w->active || measures)
            changed = virbuild_pass_step(e, p);
        else
            changed = virbuild_pass_step_instrumented(e, i);
        if (changed) /* (what the reduction did not see: the rest is of use again) */
            hack_until = 0;
        if (changed && (p->flags & VirbuildPassFlagRestart) &&
            restarts < RESTART_MAX) {
            restarts++;
            last = false;
            i = virbuild_pass_row("canon") - 1;
            continue;
        }
        if (!(p->flags &
              (VirbuildPassFlagIfPreviousChanged | VirbuildPassFlagPassesLast |
               VirbuildPassFlagsTarget)) ||
            (p->flags & VirbuildPassFlagTargetAsked))
            last =
                changed || ((p->flags & VirbuildPassFlagWithPrevious) && last);
        if (!dumps) /* (the function comes again, to be compiled) */
            continue;
        if (w->dump_after == i + 1 ||
            (w->dump_after_all && i + 1 >= w->dump_after &&
             !(w->skip.has(i)))) {
            codegen::virbuild_function_dump_after(e, i);
            if (e->compile_context->o->vir_aid.dump_only && !w->dump_after_all)
                break; /* (-fvir-dump-only: the later passes are not wanted) */
        }
    }
    if (w->dump_after_all && dumps)
        codegen::virbuild_dump_slots_unnumber(e);
    if (!measures && !e->saves_functions)
        virbuild_data_place(e);
    return true;
}
} // namespace codegen

} // extern "C++"
