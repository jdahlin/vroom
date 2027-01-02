/*
 * Whether a call keeps an address that it is passed: when it returns, nothing else has it, so that only later
 * calls that are passed it too may reach what is there.  Known from the callee's body, where the caller has it.
 */
#ifndef VIR_PASS_KEPT_ADDRESSES_H
#define VIR_PASS_KEPT_ADDRESSES_H

#include "../vir-internal.h"
#include "vir/pass.h"

namespace vir
{

/* the value that parameter (group, piece) of its callee is in call's list */
uint32_t call_argument(const vir::Function *f, const vir::Insn &call,
                       uint32_t group, uint32_t piece);

/* call keeps an address of slot of f that is among its arguments, or may.  True also where the slot itself is an
   argument (a class passed in memory) */
bool call_keeps_slot(const vir::Function *f, const vir::PassContext *ctx,
                     const vir::Insn &call, uint32_t slot);

} // namespace vir

#endif
