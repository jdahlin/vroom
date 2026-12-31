/* Which way a branch goes, guessed from the code (vir/branch-prediction.cpp). */
#ifndef VCC_VIR_BRANCH_PREDICTION_H
#define VCC_VIR_BRANCH_PREDICTION_H
#include "vir/vir.h"

namespace vir
{

/* the chance is counted in parts of this */
constexpr uint32_t CHANCE_ONE = 1024;

/* some return of f gives back what it computed: where another gives back a constant, that says something */
bool returns_vary(const vir::Function *f);

/* the chance that block b, which ends in a brif to two blocks, goes to the first of them.  The
   dominators and predecessors are the current ones; `vary`: returns_vary of f. */
uint32_t branch_chance(const vir::Function *f, uint32_t b, bool vary);

} // namespace vir
#endif
