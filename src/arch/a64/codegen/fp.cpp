/* vcc code generator: floating point (long double through libcalls) */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

enum { Fv0 = 16, Fv1 = 17 };

/* an FP value of sz bytes (4, 8, 16) between v<vr> and memory at base + off, through x16 */
void vr_store(CodegenContext *e, int sz, int vr, int base, int64_t off)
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
I128 ld_of_d(double x)
{
    return static_cast<I128>(common::softfloat_of_double(x));
}
} // namespace codegen

} // extern "C++"
