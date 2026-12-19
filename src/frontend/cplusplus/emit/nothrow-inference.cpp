/* nothrow-inference.cpp: which functions defined here cannot throw (nothrow-inference.h) */
#include "frontend/cplusplus/nothrow-inference.h"

namespace cplusplus
{

void infer_may_throw(size_t entity_count,
                     const OwnedArray<ThrowSummary> &summaries,
                     const OwnedArray<sema::Function> &callees,
                     OwnedArray<uint8_t, EntityIndex> &may_throw)
{
    /* 1 for a function defined here whose body throws only through its
       callees (assumed not to throw until one is found to) */
    OwnedArray<uint8_t, EntityIndex> candidate;
    for (size_t i = 0; i < entity_count; i++) {
        may_throw.append(0);
        candidate.append(0);
    }
    for (const ThrowSummary &r : summaries) {
        candidate[r.function] = 1;
        if (r.direct)
            may_throw[r.function] = 1;
    }
    /* a callee without a definition here may throw */
    for (bool changed = true; changed;) {
        changed = false;
        for (const ThrowSummary &r : summaries) {
            if (may_throw[r.function])
                continue;
            for (uint32_t i = 0; i < r.count; i++) {
                sema::Function callee = callees[r.first + i];
                if (!candidate[callee] || may_throw[callee]) {
                    may_throw[r.function] = 1;
                    changed = true;
                    break;
                }
            }
        }
    }
}

} // namespace cplusplus
