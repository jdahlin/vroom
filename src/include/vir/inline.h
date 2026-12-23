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

struct InlineHost {
    void *context;
    /* the function to copy for a direct call of symbol from f, or null to
       keep the call */
    const vir::Function *(*callee)(void *context, uint32_t symbol);
    /* whether symbol is always_inline: inlined through a musttail call, and
       with musttail calls of its own (LLVM inlines both: the copy leaves no
       frame to tail call from) */
    bool (*always)(void *context, uint32_t symbol);
    /* a caller stops growing at this many instructions */
    uint32_t caller_max;
    /* calls inside an inlined copy are inlined too, to this depth */
    uint32_t rounds;
};

/* the instructions of g that a copy is likely to leave: not its parameters,
   jumps, returns and the loads and stores of its own slots, which
   promotion removes */
uint32_t inline_cost(const vir::Function *g);

/* f canonical, canonical again afterwards; the number of calls replaced.
   A failure (vir::is_failed) leaves f unusable */
uint32_t inline_calls(vir::Function *f, const vir::InlineHost &host);

} // namespace vir
#endif
