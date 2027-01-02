/* The builder's pipeline: the pass table run in order (pass-table.c), and the end of the walk. */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include "common/fail.h"

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

/* the target is WebAssembly with simd128 */
static bool virbuild_has_wasm_simd(const CodegenContext *e)
{
    const cc::Unit *c = e->compile_context;

    return target_is_wasm(c) &&
           (c->o->wasm_features & ::wasm::FeatureSimd128) != 0;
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
    const uint32_t symbol = e->function_state->function_symbol;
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

/* which VIR passes have nothing left to do: what they last left alone is as it was */
struct SettledPasses {
    static constexpr uint32_t PASSES = 160;
    const vir::PassInfo *first;
    uint32_t version =
        1; /* of the function: a row that changes it makes another */
    uint32_t insn_count = 0, block_count = 0;
    std::array<uint32_t, PASSES> settled =
        {}; /* per pass: the version it has nothing to do in, 0 none */

    SettledPasses()
    {
        uint32_t count = 0;
        first = vir::pass_list(&count);
        if (count > PASSES)
            VBUG("SettledPasses::PASSES is less than there are VIR passes");
    }
    size_t place(const VirbuildPass *p) const
    {
        return static_cast<size_t>(p->vir - first);
    }
    bool has(const VirbuildPass *p) const
    {
        return p->vir && settled[place(p)] == version;
    }
    void ran(const VirbuildPass *p, const vir::Function &f, bool changed)
    {
        /* (a pass that only drops what nothing reads may not call that a change) */
        if (changed || f.insn_count != insn_count ||
            f.block_count != block_count)
            version++;
        insn_count = f.insn_count;
        block_count = f.block_count;
        /* (the simplifier, and a row with this flag, ran until there was no more) */
        if (p->vir && (!changed || p->vir->run == vir::simplify_run ||
                       (p->flags & VirbuildPassFlagFixedPoint)))
            settled[place(p)] = version;
    }
};

/* the rows of the table (pass-table.c) from first_row up to end_row in order; with -fvir-passes given, through the instrumented
   step (timing, leaving out, checking); false: the function cannot go through VIR (V->why) */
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
    /* (without optimization all that the source names is emitted, as by clang) */
    const bool notes_first =
        !e->unit->options->opt && !measures && !e->saves_functions;
    if (notes_first)
        virbuild_references_note(e);
    if (virbuild_reads_floating_environment(e))
        e->vir_builder->f.flags |= vir::VirFunctionFlagFenv;
    /* (here and not in a pass: a pass does not change what a call is) */
    if (e->unit->options->opt >= 1)
        virbuild_calls_note_purity(e);
    bool last =
        false; /* what the last row without VIRBUILD_PASS_FLAG_IF_PREVIOUS_CHANGED returned */

    /* (LLVM's inliner stops at as many rounds of calls that became direct) */
    constexpr uint32_t RESTART_MAX = 4;
    uint32_t restarts = 0;
    SettledPasses passes;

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
        if (e->unit->options->opt == 0 && (p->flags & VirbuildPassFlagFromO1))
            continue;
        if ((p->flags & VirbuildPassFlagIfPreviousChanged) && !last)
            continue;
        if (e->reduces_functions && !(p->flags & VirbuildPassFlagReduces))
            continue;
        /* (a function with a target's instructions is not inlined) */
        if ((p->flags & VirbuildPassFlagsTarget) &&
            (e->reduces_functions || !virbuild_pass_is_of_target(e, p))) {
            if (p->flags & VirbuildPassFlagTargetAsked)
                last = false;
            continue;
        }
        if (w->skip.has(i) || passes.has(p))
            changed = false;
        else if (!w->active || measures)
            changed = virbuild_pass_step(e, p);
        else
            changed = virbuild_pass_step_instrumented(e, i);
        if (!w->skip.has(i)) /* (one left out may yet have something to do) */
            passes.ran(p, e->vir_builder->f, changed);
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
    if (!measures && !e->saves_functions) {
        if (!notes_first)
            virbuild_references_note(e);
        virbuild_data_place(e);
    }
    return true;
}
} // namespace codegen

} // extern "C++"
