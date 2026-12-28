/*
 * The VIR builder's passes as one table (pass-table.c), in the order virbuild_function_emit
 * (pipeline.cpp) runs them, and -fvir-passes, the switch that times, skips
 * and checks them by name (SPEC-vir.md 16).
 */
#ifndef VCC_CODEGEN_VIR_PASS_TABLE_H
#define VCC_CODEGEN_VIR_PASS_TABLE_H

#include "vir/pass.h"
namespace codegen
{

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
    VirbuildPassFlagRestart =
        32, /* a change starts the table again from the row `canon` (RESTART_MAX times) */
    VirbuildPassFlagOwnForm =
        64, /* chooses the form of the function's own memory and vectors: not run on one that is
               optimized to be inlined (virbuild_functions_reduce), whose caller knows more of what
               is loaded and stored */
    PassOffByDefault =
        128, /* skipped unless -fvir-passes says +NAME or only=...NAME */
    VirbuildPassFlagPassesLast =
        256, /* a conversion row: the next conditional row asks about the row before it */
    VirbuildPassFlagTargetX64 =
        512, /* a target's own pass (arch/x64/vir/): runs for x86-64 alone; the next conditional
                row asks about the row before it */
    VirbuildPassFlagTargetAsked =
        4096, /* with TargetX64: ... asks about this row all the same (elsewhere it changed
                 nothing) */
    VirbuildPassFlagBelowO2 =
        1024, /* runs at -O0 and -O1 alone (what a later row of -O2 does in full); not
                 required: -fvir-passes=-NAME leaves it out */
    VirbuildPassFlagFromO1 =
        2048, /* also runs at -O1 (not at -O0): the passes that make SSA values of the walker's
                 slots and clean them up, as clang's and GCC's -O1 do */
    VirbuildPassFlagEveryLevel =
        8192, /* runs at -O0 and -O1 too; not required: -fvir-passes=-NAME leaves it out */
    VirbuildPassFlagWithPrevious =
        16384, /* the next conditional row asks whether this row or the one before it changed
                  something: rows that clean up for one simplifier */
    VirbuildPassFlagTargetWasmSimd =
        32768, /* as TargetX64, for WebAssembly with simd128; with both, for either */
    VirbuildPassFlagsTarget = VirbuildPassFlagTargetX64 |
        VirbuildPassFlagTargetWasmSimd,
};

struct VirbuildPass {
    const char *name; /* stable; -fvir-passes and the statistics use it */
    bool (*run)(
        CodegenContext *
            e); /* returns whether it changed anything; a failure is virbuild_fail */
    uint16_t flags; /* PASS_* */
    const vir::PassInfo
        *vir; /* a VIR pass's row: its registry entry (vir/pass.h), run by
				   virbuild_pass_vir_run; run is NULL then, and the names agree */
    bool cc::Optimizations::*
        option; /* a VIR pass's -fNAME (CC_OPTIMIZATIONS): it runs only when that is on */
};

/* (the switch -fvir-passes fills, virbuild_pass_switch, is the code generator's: codegen-internal.h) */

/* pass-table.c */
VPRIV const VirbuildPass *virbuild_pass_list(uint32_t *n);
VPRIV bool virbuild_pass_step(CodegenContext *e, const VirbuildPass *p);
VPRIV bool virbuild_pass_step_instrumented(CodegenContext *e, uint32_t i);
VPRIV void virbuild_pass_note(CodegenUnit *unit, uint32_t row,
                              uint64_t instructions);
VPRIV void virbuild_pass_stats_print(CodegenUnit *codegen_unit);
/* the rows of virbuild_pass_note that are not passes: the whole build (walk and passes) and the lowering, so that a pass's share of either can be computed; the
   instructions spent timing the passes inside are taken off */
constexpr uint32_t virbuild_pass_row_build(uint32_t n)
{
    return n;
}
constexpr uint32_t virbuild_pass_row_lower(uint32_t n)
{
    return n + 1;
}

/* pipeline.c */

/* arch/x64/vir/operators.cpp: the x86-operators row; whether it changed f */
VPRIV bool x64_vir_operators_combine(cc::Unit *c, vir::Function *f, bool sse41,
                                     uint64_t *changes);
/* arch/x64/vir/vector-elements.cpp: the x86-vector-elements row; the loads replaced */
VPRIV uint32_t x64_vir_vector_elements_build(vir::Function *f);
/* arch/x64/vir/population.cpp: the x86-population row; whether it changed f */
VPRIV bool x64_vir_population_expand(vir::Function *f);
/* arch/wasm/vir/operators.cpp: the wasm-operators row; whether it changed f */
VPRIV bool wasm_vir_operators_combine(vir::Function *f, uint64_t *changes);
} // namespace codegen
#endif
