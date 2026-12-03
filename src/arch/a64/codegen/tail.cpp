/* Bounded direct sibling calls. Park arguments before assigning ABI registers
 * so permutations never overwrite another argument's incoming value.
 */
#include "../../../codegen/codegen-internal.h"

/* Keep the zero-code terminal marker to preserve debug record indices. */
VPRIV uint32_t a64_tail_ref(const codegen_context *e)
{
    uint32_t k = e->record_count;

    while (k && e->records[k - 1].opcode == A64_OP_LABEL)
        k--;
    if (k && e->records[k - 1].opcode == A64_OP_TAIL &&
        !e->records[k - 1].condition) {
        return e->records[k - 1].reference;
    } else {
        return 0;
    }
}
