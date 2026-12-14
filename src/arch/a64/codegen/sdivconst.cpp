/* Signed constant division: explicit signed high product and truncation to zero. */
#include <bit>
#include "../../../codegen/codegen-internal.h"
namespace codegen
{

VPRIV bool a64_sdivconst_ok(CodegenContext *e, CodegenValue a,
                            const EmSdivconstRecipe *r)
{
    unsigned available = CODEGEN_TEMPORARY_COUNT -
                         static_cast<unsigned>(std::popcount(
                             (e->temporaries_in_use | e->temporaries_reserved) &
                             ((1u << CODEGEN_TEMPORARY_COUNT) - 1)));
    unsigned needed =
        (a.kind != CodegenValueRegister) + 1 + (r->add || r->remainder);
    return available >= needed;
}

VPRIV CodegenValue a64_sdivconst(CodegenContext *e, CodegenValue a,
                                 const EmSdivconstRecipe *r)
{
    int x = r->bits == 64, n = toreg(e, &a);
    int q = 0;
    if (r->add || r->remainder) {
        q = treg(e);
    } else {
        q = n;
    }
    int m = treg(e);

    if (!x)
        extend(e, n, n, 4, true);
    a64_record_emit_move_immediate(e, 1, m, r->magic);
    if (x)
        a64_record_emit_three_registers(e, A64OpSmulh, 1, q, n, m);
    else {
        /* Both inputs are sign-extended32; the full product fits in64. */
        a64_record_emit_four_registers(e, A64OpMadd, 1, q, n, m, Zr);
        shift_imm(e, A64OpAsrv, 1, q, q, 32);
    }
    if (r->add)
        a64_record_emit_three_registers(e, A64OpAdd, x, q, q, n);
    if (r->shift)
        shift_imm(e, A64OpAsrv, x, q, q, r->shift);
    shift_imm(e, A64OpLsrv, x, m, q, r->bits - 1);
    a64_record_emit_three_registers(e, A64OpAdd, x, q, q, m);
    if (r->remainder) {
        a64_record_emit_move_immediate(e, x, m,
                                       static_cast<int64_t>(r->divisor));
        a64_record_emit_four_registers(e, A64OpMsub, x, n, q, m, n);
    } else {
        if (r->negative)
            a64_record_emit_three_registers(e, A64OpSub, x, q, Zr, q);
        if (q != n)
            a64_record_emit_move(e, x, n, q);
    }
    if (q != n)
        tfree(e, q);
    tfree(e, m);
    return a;
}
} // namespace codegen
