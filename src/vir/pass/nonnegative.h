#ifndef VIR_PASS_NONNEGATIVE_H
#define VIR_PASS_NONNEGATIVE_H

#include "../vir-internal.h"

namespace vir
{

/* v is never negative, by what it is made of; false: not known.  forward: per value, what replaces
   it in an edit under way (itself: nothing), or nullptr */
bool is_nonnegative(const vir::Function *f, uint32_t v,
                    const uint32_t *forward = nullptr);

} // namespace vir

#endif
