/* Which way a branch goes, guessed from the code (vir/branch-prediction.cpp). */
#ifndef VCC_VIR_BRANCH_PREDICTION_H
#define VCC_VIR_BRANCH_PREDICTION_H
#include "vir/vir.h"

namespace vir
{

/* the chance is counted in parts of this */
constexpr uint32_t CHANCE_ONE = 1024;

/* the chance that block b, which ends in a brif to two blocks, goes to the first of them.  The
   dominators and predecessors are the current ones. */
uint32_t branch_chance(const vir::Function *f, uint32_t b);

} // namespace vir
#endif
