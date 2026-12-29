/*
 * What a block makes of a value that it is passed, in a few steps with constants: a `bool` extended, compared with 0,
 * and inverted.  With it a jump that passes a constant knows which way the branch behind it goes.
 */
#ifndef VIR_PASS_CONDITION_CHAIN_H
#define VIR_PASS_CONDITION_CHAIN_H

#include <array>
#include "../vir-internal.h"

namespace vir
{

/* the operations between a parameter and the branch on it, or the block it is handed to */
constexpr uint32_t CHAIN_MAX = 4;

/* the steps from a parameter of block m to a value: each an operation on the one before and constants */
struct Chain {
    uint32_t parameter = 0; /* 0: the value is none such */
    uint32_t count = 0;
    std::array<uint32_t, CHAIN_MAX> step = {}; /* the last one first */
};

/* the operand of `in` that is no constant, when `in` is an operation chain_value knows; else 0 */
uint32_t chain_operand(const vir::Function *f, const vir::Insn &in);

/* the steps to v, which block m computes */
Chain chain_find(const vir::Function *f, uint32_t v, const vir::Block &m);

/* what the chain makes of the constant *value; false: it has no value (a trap) */
bool chain_value(const vir::Function *f, const Chain &chain, int64_t *value);

/* whether a condition of this type, which the chain makes of `value`, takes its branch; false: the
   chain has no value for it */
bool chain_branches(const vir::Function *f, const Chain &chain, vir::Type type,
                    int64_t value, bool *taken);

} // namespace vir

#endif
