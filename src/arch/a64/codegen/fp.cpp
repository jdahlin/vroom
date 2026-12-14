/* vcc code generator: floating point (long double through libcalls) */
#include "../../../codegen/codegen-internal.h"
#include "common/softfloat.h"
namespace codegen
{

enum { Fv0 = 16, Fv1 = 17 };

VPRIV int fpk(CodegenContext *e, cc::AstQualifiedType t)
{
    uint64_t sz = codegen_type_size(e->compile_context, t);

    if (sz != 2 && sz != 4 && sz != 8)
        codegen_fatal_report(e, e->current_location,
                             "%s floating point is not supported",
                             sz == 2 ? "16-bit" : "128-bit");
    return sz == 8;
}

/* an FP value of sz bytes (4, 8, 16) between v<vr> and memory at base + off, through x16 */
VPRIV void vr_store(CodegenContext *e, int sz, int vr, int base, int64_t off)
{
    a64_record_emit_word(e, a64_word_fmov_from_vector(sz >= 8, RX16, vr));
    int selected = 0;
    if (sz >= 8) {
        selected = 3;
    } else if (sz == 2) {
        selected = 1;
    } else {
        selected = 2;
    }
    a64_record_emit_memory(e, A64OpSt, selected, 0, RX16, base, off);
    if (sz == 16) {
        a64_record_emit_word(e, a64_word_fmov_high_from_vector(RX16, vr));
        a64_record_emit_memory(e, A64OpSt, 3, 0, RX16, base, off + 8);
    }
}

/* host side: binary128 bits of a double (exact), and back (nearest) */
VPRIV I128 ld_of_d(double x)
{
    return static_cast<I128>(common::softfloat_of_double(x));
}
} // namespace codegen
