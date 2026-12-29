#ifndef VIR_PASS_INTEGER_FOLD_H
#define VIR_PASS_INTEGER_FOLD_H

#include "../vir-internal.h"

namespace vir
{

/* how many operands `in` computes an integer from: 1 or 2 when it is an addition, subtraction,
   product, division, bitwise operation or shift of i32 or i64; 0: it is none of them */
uint32_t integer_operands(const vir::Insn &in);

/* the value of `in` with constants k and k2 (k2: 0 with one operand) as its operands, a signed
   number of its type, in *r; false: it would trap, or is none of the operations above */
bool integer_fold(const vir::Insn &in, int64_t k, int64_t k2, int64_t *r);

/* ... or of an icmp, an ext or a trunc in f as well */
bool constant_fold(const vir::Function *f, const vir::Insn &in, int64_t k,
                   int64_t k2, int64_t *r);

} // namespace vir

#endif
