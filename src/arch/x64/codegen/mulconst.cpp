/* One scaled LEA for the shared 3/5/9 multiplication recipe. */
#include "x64-internal.h"

VPRIV bool x64_mulconst(codegen_context *e, int size, int r, i128 rhs)
{
    if (e->unit->options->opt < 1 || e->unit->cleanups_disabled ||
        (size != 4 && size != 8))
        return false;
    unsigned shift = em_mulconst(static_cast<unsigned>(size) * 8, rhs);
    if (!shift)
        return false;
    x64_record_emit_three_registers(e, X64_OP_LEASCALE, size, r, r, r)->shift =
        static_cast<uint8_t>(shift);
    return true;
}
