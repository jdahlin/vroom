/* Bounded direct sibling calls. Park arguments before assigning ABI registers
 * so permutations never overwrite another argument's incoming value.
 */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* Keep the zero-code terminal marker to preserve debug record indices. */
uint32_t a64_tail_ref(const CodegenContext *e)
{
    uint32_t k = e->record_count;

    while (k && e->records[k - 1].opcode == A64OpLabel)
        k--;
    if (k && e->records[k - 1].opcode == A64OpTail &&
        !e->records[k - 1].condition) {
        return e->records[k - 1].reference;
    }
    return 0;
}
} // namespace codegen

} // extern "C++"
