#ifndef VCC_CPLUSPLUS_NOTHROW_INFERENCE_H
#define VCC_CPLUSPLUS_NOTHROW_INFERENCE_H

/*
 * [except.spec]/5 (LLVM's nounwind inference): the functions defined in the
 * unit that cannot throw though not declared so: no throw of their own and
 * every call to a function that cannot either.  From plain records, so
 * both lowerings can use it (doc/PLAN-cxx-emit.md U4).
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* one function body defined here: whether it throws or calls through a
   pointer or a function with no definition here (direct), and the callees
   it names, callees[first, first + count) */
struct ThrowSummary {
    EntityIndex function;
    bool direct = false;
    uint32_t first = 0, count = 0;
};

/* by entity: 1 for a function in summaries that may throw.  A callee with
   no summary may throw; mutually recursive functions without a throw
   cannot throw either. */
void infer_may_throw(size_t entity_count,
                     const OwnedArray<ThrowSummary> &summaries,
                     const OwnedArray<sema::Function> &callees,
                     OwnedArray<uint8_t, EntityIndex> &may_throw);

} // namespace cplusplus

#endif
