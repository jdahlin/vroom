#ifndef VCC_CPLUSPLUS_EMISSION_WORKLIST_H
#define VCC_CPLUSPLUS_EMISSION_WORKLIST_H

/*
 * The unit's emission order (doc/PLAN-cxx-emit.md U4): functions that wait
 * for a use are defined once something used them, which may use further
 * ones, until none is left; the others have no code.  Both lowerings drive
 * their definitions through these two loops, so the order of the symbols in
 * the object is decided here.
 */

#include "frontend/cplusplus/sema.h"

namespace cplusplus
{

/* defines each waiting function that is used, until no used one is left;
   define(e) returns false to stop (a refusal).  A function's definition may
   append to `waiting` (by index: the array grows while it is walked) and
   mark further ones used. */
template <class Define>
bool drain_waiting_functions(OwnedArray<EntityIndex> &waiting,
                             const OwnedArray<uint8_t, EntityIndex> &used,
                             OwnedArray<uint8_t, EntityIndex> &is_waiting,
                             Define define)
{
    for (bool progress = true; progress;) {
        progress = false;
        size_t i = 0;
        while (i < waiting.size()) {
            size_t at = i++;
            EntityIndex e = waiting[at];
            if (!e || !used[e])
                continue;
            waiting[at] = EntityIndex{};
            is_waiting[e] = 0;
            progress = true;
            if (!define(e))
                return false;
        }
    }
    return true;
}

/* defines the complete object variant of each structor that is wanted
   (`wanted(e)`), until none is left; a variant's definition may append to
   `structors` */
template <class Wanted, class Define>
bool drain_variants(OwnedArray<EntityIndex> &structors, Wanted wanted,
                    Define define)
{
    for (bool again = true; again;) {
        again = false;
        size_t i = 0;
        while (i < structors.size()) {
            size_t at = i++;
            EntityIndex e = structors[at];
            if (!e || !wanted(e))
                continue;
            structors[at] = EntityIndex{};
            again = true;
            if (!define(e))
                return false;
        }
    }
    return true;
}

} // namespace cplusplus

#endif
