/* vcc code generator, x86-64: the x87 instruction record that VIR's lowering
 * of long double uses (x64.cppm). */
module;

#include <stdint.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

/* an x87 instruction, with its memory operand l (NULL: none) */
void x64_x87(CodegenContext *e, int xf, const CodegenLvalue *l, int sz)
{
    x64_nofp(e);
    if (l && (l->offset < INT32_MIN || l->offset > INT32_MAX)) {
        uint32_t live = e->x64_context->temporaries_in_use;
        if (l->kind == CodegenLvalueRegister && l->register_number < 32)
            e->x64_context->temporaries_in_use |= 1u << l->register_number;
        int address = x64_treg(e);
        x64_record_emit_memory(e, X64OpLea, 8, address, l, false);
        CodegenLvalue at = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(address)};
        x64_x87(e, xf, &at, sz);
        e->x64_context->temporaries_in_use = live;
        return;
    }
    uint32_t ref = 0;
    int base = 0;
    if (l) {
        base = x64_memory_base_register(e, l, &ref);
    } else {
        base = 0;
    }
    Record *i = x64_record_emit(e, X64OpX87);

    i->condition = static_cast<uint8_t>(xf);
    i->size = static_cast<uint8_t>(sz);
    if (l) {
        i->offset = static_cast<int32_t>(l->offset);
        i->registers[1] = static_cast<uint8_t>(base);
        i->reference = ref;
    }
}
} // namespace codegen

} // extern "C++"
