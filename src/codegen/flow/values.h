/* Bounded block-local expression identities. This is not an instruction IR. */
#ifndef VCC_EMIT_FLOW_VALUES_H
#define VCC_EMIT_FLOW_VALUES_H
#include "common/attributes.h"
#include <stdbool.h>
#include <stdint.h>
namespace codegen
{

inline constexpr auto EM_VALUES_SLOTS = 32;
/* The caller assigns immutable nonzero IDs to operand values. Redefinitions
 * get fresh IDs; a table reset is required before an ID can be reused. Keys
 * describe only operations the caller has proved pure and nontrapping. */
struct EmValueKey {
    uint32_t operation, type, left, right;
    uint64_t immediate;
};
struct EmValueEntry {
    EmValueKey key;
    uint32_t value;
};
struct EmValueTable {
    EmValueEntry entries[EM_VALUES_SLOTS];
    uint32_t budget;
    bool active;
};

/* At a block boundary or opaque effect, reset to prevent facts crossing it.
 * On budget exhaustion all lookups fail until the next reset. A returned ID
 * is an abstract value, not a live machine register: each adapter must prove
 * that a usable location still holds it before eliminating an operation. */
VPRIV void em_values_reset(EmValueTable *t, uint32_t budget) VUNUSED;
VPRIV uint32_t em_values_lookup(EmValueTable *t, EmValueKey key) VUNUSED;
VPRIV bool em_values_insert(EmValueTable *t, EmValueKey key,
                            uint32_t value) VUNUSED;
} // namespace codegen
#endif
