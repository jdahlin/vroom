/* Direct register-only sibling calls. The shared proof limits this to exact
   forwarding wrappers; a terminal marker keeps ABI arguments live to exit. */
module;

#include <stdint.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

uint32_t x64_tail_ref(const CodegenContext *e)
{
    const X64LoweringContext *context = e->x64_context;

    /* Only the common return label may follow this slice's terminal marker. */
    for (uint32_t k = context->record_count; k-- > 0;)
        if (context->records[k].opcode != X64OpLabel) {
            if (context->records[k].opcode == X64OpTail) {
                return context->records[k].reference;
            }
            return 0;
        }
    return 0;
}
} // namespace codegen

} // extern "C++"
