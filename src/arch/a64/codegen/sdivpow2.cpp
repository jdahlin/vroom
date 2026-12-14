/*
 * sdivpow2.cpp: arm64's signed division and remainder by a power of two:
 * the shared recipe (rounding toward zero) emitted as records.
 */
#include "../../../codegen/codegen-internal.h"
namespace codegen
{

/* The shared recipe specifies rounding; this adapter owns registers. */
VPRIV CodegenValue a64_sdivpow2(CodegenContext *e, CodegenValue a,
                                const EmSdivpow2Recipe *r)
{
    int x = r->bits == 64, ra = toreg(e, &a), bias = 0;

    if (!r->shift) {
        if (r->remainder)
            a64_record_emit_move_immediate(e, x, ra, 0);
        else if (r->negative)
            a64_record_emit_three_registers(e, A64OpSub, x, ra, Zr, ra);
        return a;
    }
    bias = treg(e);
    shift_imm(e, A64OpAsrv, x, bias, ra, r->bits - 1);
    shift_imm(e, A64OpLsrv, x, bias, bias, r->bits - r->shift);
    a64_record_emit_three_registers(e, A64OpAdd, x, ra, ra, bias);
    if (r->remainder) {
        a64_record_emit_bitfield(e, A64OpUbfm, x, ra, ra, 0, r->shift - 1);
        a64_record_emit_three_registers(e, A64OpSub, x, ra, ra, bias);
    } else {
        shift_imm(e, A64OpAsrv, x, ra, ra, r->shift);
        if (r->negative)
            a64_record_emit_three_registers(e, A64OpSub, x, ra, Zr, ra);
    }
    tfree(e, bias);
    return a;
}
} // namespace codegen
