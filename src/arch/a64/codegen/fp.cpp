/* vcc code generator: floating point (long double through libcalls) */
#include "../../../codegen/codegen-internal.h"
#include "common/softfloat.h"

enum { FV0 = 16, FV1 = 17 };

VPRIV int fpk(codegen_context *e, cc::ast_qualified_type t)
{
    uint64_t sz = codegen_type_size(e->compile_context, t);

    if (sz != 2 && sz != 4 && sz != 8)
        codegen_fatal_report(e, e->current_location,
                             "%s floating point is not supported",
                             sz == 2 ? "16-bit" : "128-bit");
    return sz == 8;
}

/* an FP value of sz bytes (4, 8, 16) between v<vr> and memory at base + off, through x16 */
VPRIV void vr_store(codegen_context *e, int sz, int vr, int base, int64_t off)
{
    a64_record_emit_word(e, a64_word_fmov_from_vector(sz >= 8, R_X16, vr));
    int selected;
    if (sz >= 8) {
        selected = 3;
    } else if (sz == 2) {
        selected = 1;
    } else {
        selected = 2;
    }
    a64_record_emit_memory(e, A64_OP_ST, selected, 0, R_X16, base, off);
    if (sz == 16) {
        a64_record_emit_word(e, a64_word_fmov_high_from_vector(R_X16, vr));
        a64_record_emit_memory(e, A64_OP_ST, 3, 0, R_X16, base, off + 8);
    }
}

/* host side: binary128 bits of a double (exact), and back (nearest) */
VPRIV i128 ld_of_d(double x)
{
    return static_cast<i128>(common::softfloat_of_double(x));
}
