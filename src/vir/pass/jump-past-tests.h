#ifndef VIR_PASS_JUMP_PAST_TESTS_H
#define VIR_PASS_JUMP_PAST_TESTS_H

#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

/* a branch on a constant is a jump, and a jump that passes a constant to a block that only tests it goes where that
   goes; the blocks and their dominators are known.  Whether any: they are not known then */
bool jumps_past_tests(vir::Function *f, vir::PassContext *ctx);

} // namespace vir

#endif
