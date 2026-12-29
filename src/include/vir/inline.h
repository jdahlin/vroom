/*
 * Inlining on VIR (doc/PLAN-vir-inline.md): a call or invoke of a function
 * whose VIR the host has is replaced by a copy of that function's blocks.
 * The callee is a saved, canonical function (vir::function_save) that nothing
 * changes while callers read it, so a caller's output does not depend on the
 * order the functions are compiled in.
 */
#ifndef VCC_VIR_INLINE_H
#define VCC_VIR_INLINE_H

#include "vir/vir.h"

namespace vir
{

/* a call or invoke of f that is asked about */
struct CallSite {
    const vir::Function *f = nullptr;
    uint32_t insn = 0;
    /* the call is in a block that is seldom reached: marked cold, or run on fewer than every fiftieth call
       of f (block_frequencies), as an arm of a large switch is */
    bool cold = false;
    /* it runs sixty times and more for each call of f: in a loop of a loop */
    bool hot = false;
};

struct InlineHost {
    void *context;
    /* the function to copy for a direct call of symbol, or null to keep the
       call; `site` is the call, null when no one call is meant */
    const vir::Function *(*callee)(void *context, uint32_t symbol,
                                   const vir::CallSite *site);
    /* whether symbol is always_inline: inlined through a musttail call, and
       with musttail calls of its own (LLVM inlines both: the copy leaves no
       frame to tail call from) */
    bool (*always)(void *context, uint32_t symbol);
    /* f's own */
    uint32_t symbol;
    /* whether no call of symbol returns, by its body: every way through it
       ends in a trap or another such call, or throws */
    bool (*never_returns)(void *context, uint32_t symbol);
    /* a caller stops growing at this many instructions */
    uint32_t caller_max;
    /* ... and those it is to inline whatever its size */
    uint32_t caller_always_max;
    /* calls inside an inlined copy are inlined too, to this depth */
    uint32_t rounds;
};

/* g has no `ret`: each way through it ends in a trap, a throw or a loop */
bool never_returns(const vir::Function *g);

/* the instructions of g that a copy is likely to leave: not its parameters,
   jumps, returns and the loads and stores of its own slots, which
   promotion removes */
uint32_t inline_cost(const vir::Function *g);

/* the same of a g that the passes are done with, as LLVM weighs a callee: without what an address
   or another type of the same bits takes no instruction for, and less when g is one block (which a
   copy leaves the caller's as well: +50% on the threshold) or computes with vectors (+150% when
   more than half its instructions do, +75% for more than a tenth).  A call costs its arguments
   too, and what the copy saves, the call of g and its arguments, is taken off.  At a site also the
   loads and stores of the caller's variables whose addresses it passes: they are values then */
uint32_t inline_optimized_cost(const vir::Function *g,
                               const vir::CallSite *site = nullptr);

/* f's `unwind`s are `resume`s: f is compiled now, and copied nowhere any more.  The selector's
   load goes with it */
void unwinds_resume(vir::Function *f);

/* the places f's slots propose (SPEC-vir.md 6.8), without the gaps that slots no longer used left:
   slots at one place stay at their distances, others stay apart.  A copy of f takes no more of its
   caller's frame then than it uses, and those made at different calls overlie each other */
void slot_places_pack(vir::Function *f);

/* f canonical, canonical again afterwards; the number of calls replaced.
   A failure (vir::is_failed) leaves f unusable */
uint32_t inline_calls(vir::Function *f, const vir::InlineHost &host);

} // namespace vir
#endif
