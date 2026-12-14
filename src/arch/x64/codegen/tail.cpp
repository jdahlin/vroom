/* Direct register-only sibling calls. The shared proof limits this to exact
   forwarding wrappers; a terminal marker keeps ABI arguments live to exit. */
#include "x64-internal.h"
namespace codegen
{

VPRIV uint32_t x64_tail_ref(const CodegenContext *e)
{
    const X64LoweringContext *X = e->x64_context;

    /* Only the common return label may follow this slice's terminal marker. */
    for (uint32_t k = X->record_count; k-- > 0;)
        if (X->records[k].opcode != X64OpLabel) {
            if (X->records[k].opcode == X64OpTail) {
                return X->records[k].reference;
            }
            return 0;
        }
    return 0;
}
} // namespace codegen
