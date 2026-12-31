/*
 * How often each block of a function runs for one call of it, estimated from the control flow alone: for
 * what weighs one place against another (the inliner's call sites).
 */
#pragma once
#include "vir/vir.h"

namespace vir
{

/* the entry's; a block that runs on no more than every hundredth call still has some thousands */
inline constexpr uint64_t BLOCK_FREQUENCY_ENTRY = uint64_t{1} << 20;

/* frequency[b], of f's block_count: BLOCK_FREQUENCY_ENTRY times how often block b runs on a call.  A loop
   takes 32 rounds, fewer with several ways out: what leaves it is what came in; a branch goes each way as
   often, but seldom out of a loop or to a cold block, and a switch to each of its cases.  f is canonical; false: it has a target out of range */
bool block_frequencies(vir::Function *f, uint64_t *frequency);

} // namespace vir
