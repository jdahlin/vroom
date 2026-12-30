/* x86 GPR writes whose result is already zero-extended from 32 bits.
 * Inspect only the immediately preceding record: no scan, facts or allocation.
 */
module;

#include <stdint.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

bool x64_last_u32(const CodegenContext *e, int r)
{
    const X64LoweringContext *x = e->x64_context;
    if (r < 0 || r >= Xmm0 || !x->record_count)
        return false;
    const Record *i = &x->records[x->record_count - 1];
    if (i->registers[0] != r)
        return false;
    if (i->opcode == X64OpMovi)
        return static_cast<uint64_t>(i->immediate) <= UINT32_MAX;
    if (i->opcode == X64OpLd || i->opcode == X64OpLdx || i->opcode == X64OpExt)
        return !i->condition && (i->size == 1 || i->size == 2 || i->size == 4);
    if (i->size != 4)
        return false;
    switch (i->opcode) {
    case X64OpMov:
    case X64OpLea:
    case X64OpLeascale:
    case X64OpAdd:
    case X64OpSub:
    case X64OpAnd:
    case X64OpAndn:
    case X64OpTzcnt:
    case X64OpLzcnt:
    case X64OpBlsr:
    case X64OpBlsi:
    case X64OpBlsmsk:
    case X64OpOr:
    case X64OpXor:
    case X64OpImul:
    case X64OpAdc:
    case X64OpSbb:
    case X64OpAddi:
    case X64OpSubi:
    case X64OpAndi:
    case X64OpOri:
    case X64OpXori:
    case X64OpImuli:
    case X64OpNeg:
    case X64OpNot:
    case X64OpBswap:
    case X64OpSetcc:
    case X64OpFsetcc:
        return true;
    default:
        /* Shifts by zero and BSF/BSR with zero inputs need special care.
		 * Unknown, partial, signed and non-writing records prove nothing. */
        return false;
    }
}
} // namespace codegen

} // extern "C++"
