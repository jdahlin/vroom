/*
 * The VIR builder's passes as one table (pass-table.c), in the order virbuild_function_emit
 * (pipeline.c) runs them, and -fvir-passes, the switch that times, skips
 * and checks them by name (doc/quality/WORK-vir.md step 2b, SPEC-vir.md 16).
 *
 * A row names facts about the pre-IR, not arrays, so that a row can later run
 * on another form (WORK-vir.md, "Owner's decision"): the facts it reads
 * (needs), the ones it computes (makes) and the ones still valid after it
 * (keeps; the others are cleared).  Nothing recomputes a fact on demand yet:
 * the table is checked once, when the switch is read, so that no pass is
 * left without a fact it needs whichever passes the switch leaves out.
 */
#ifndef VCC_CODEGEN_VIR_PASS_TABLE_H
#define VCC_CODEGEN_VIR_PASS_TABLE_H

#include "vir/pass.h"
namespace codegen
{

/* facts about the pre-IR */
enum {
    VirbuildFactOrder =
        1, /* V->order: the reachable blocks, each once (virbuild_block_order_compute) */
    VirbuildFactPreds =
        2, /* V->pr, pred, npred: distinct predecessors that agree with the successors (virbuild_block_predecessors_compute) */
    VirbuildFactDoms =
        4, /* dominators: no pass keeps them yet (the VIR passes build their own) */
};

/* flags of a row */
enum {
    VirbuildPassFlagRequired =
        1, /* later code relies on it: -fvir-passes cannot leave it out */
    VirbuildPassFlagIfPreviousChanged =
        4, /* runs only if the last row without this flag ran and changed something */
    VirbuildPassFlagVectorGate =
        8, /* under the vectorizer's gate (-fvectorize, -fhoist-loop-constants, -mgeneral-regs-only), which
					   the pass tests itself */
    VirbuildPassFlagFixedPoint =
        16, /* run again while it changes something (virbuild_parameters_trivial_remove) */
    VirbuildPassFlagChangeUnknown =
        32, /* returns nothing: its "changed" is not counted */
    VirbuildPassFlagOnVir =
        64, /* works on VIR (V->f), not the pre-IR: checked by vir_verify */
    PassOffByDefault =
        128, /* skipped unless -fvir-passes says +NAME or only=...NAME */
    VirbuildPassFlagPassesLast =
        256, /* a conversion row: the next conditional row asks about the row before it */
    VirbuildPassFlagTargetX64 =
        512, /* a target's own pass (arch/x64/vir/): runs for x86-64 alone; the next conditional
                row asks about the row before it */
    VirbuildPassFlagBelowO2 =
        1024, /* runs at -O0 and -O1 alone (what a later row of -O2 does in full); not
                 required: -fvir-passes=-NAME leaves it out */
    VirbuildPassFlagFromO1 =
        2048, /* also runs at -O1 (not at -O0): the passes that make SSA values of the walker's
                 slots and clean them up, as clang's and GCC's -O1 do */
};

struct VirbuildPass {
    const char *name; /* stable; -fvir-passes and the statistics use it */
    bool (*run)(
        CodegenContext *
            e); /* returns whether it changed anything; a failure is virbuild_fail */
    uint8_t needs; /* PIR_*: facts it reads */
    uint8_t makes; /* PIR_*: facts it computes */
    uint8_t
        keeps; /* PIR_*: the facts still valid after it; the others are cleared */
    uint16_t flags; /* PASS_* */
    const vir::PassInfo *
        vir; /* a VIR pass's row (needs VIRBUILD_PASS_FLAG_ON_VIR): its registry entry (vir/pass.h), run by
				   virbuild_pass_vir_run; run is NULL then, and the names agree */
    bool cc::Optimizations::*
        option; /* a VIR pass's -fNAME (CC_OPTIMIZATIONS): it runs only when that is on */
};

/* (the switch -fvir-passes fills, virbuild_pass_switch, is the code generator's: codegen-internal.h) */

/* pass-table.c */
VPRIV const VirbuildPass *virbuild_pass_list(uint32_t *n);
VPRIV bool virbuild_pass_step(CodegenContext *e, const VirbuildPass *p);
VPRIV bool virbuild_pass_step_instrumented(CodegenContext *e, uint32_t i,
                                           uint32_t *valid);
VPRIV void virbuild_pass_note(CodegenUnit *E, uint32_t row,
                              uint64_t instructions);
VPRIV void virbuild_pass_stats_print(CodegenUnit *E);
/* the rows of virbuild_pass_note that are not passes: the whole build (walk, passes, to-vir,
   canon) and the lowering, so that a pass's share of either can be computed; the
   instructions spent timing the passes inside are taken off */
#define VIRBUILD_PASS_ROW_BUILD(n) (n)
#define VIRBUILD_PASS_ROW_LOWER(n) ((n) + 1)

/* pipeline.c */
VPRIV void virbuild_blocks_seal(CodegenContext *e);
VPRIV bool virbuild_function_to_vir(CodegenContext *e);

/* preir-check.c: the pre-IR's invariants (preir.h, quality-vir-build.md section 2) as far as
   the facts in `valid` allow; NULL when they hold, else the first broken one (in buf) */
VPRIV const char *virbuild_preir_check(CodegenContext *e, uint32_t valid,
                                       char *buf, size_t n);

/* arch/x64/vir/operators.cpp: the x86-operators row; whether it changed f */
VPRIV bool x64_vir_operators_combine(vir::Function *f, uint64_t *changes);
/* arch/x64/vir/vector-elements.cpp: the x86-vector-elements row; the loads replaced */
VPRIV uint32_t x64_vir_vector_elements_build(vir::Function *f);
} // namespace codegen
#endif
