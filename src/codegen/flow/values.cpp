/* A fixed-size direct-mapped table; collisions discard opportunities only. */
#include <bit>
#include "common/literal.h"
#include "../codegen-internal.h"
namespace codegen
{

static_assert(std::has_single_bit(static_cast<unsigned>(EM_VALUES_SLOTS)),
              "value table size must be a power of two");

static uint32_t em_values_hash(EmValueKey k)
{
    uint64_t h = (static_cast<uint64_t>(k.operation) << 32) | k.type;
    h ^= static_cast<uint64_t>(k.left) * UINT64_C(0x9e3779b185ebca87);
    h ^= static_cast<uint64_t>(k.right) * UINT64_C(0xc2b2ae3d27d4eb4f);
    h ^= k.immediate * UINT64_C(0x165667b19e3779f9);
    h ^= h >> 33;
    return static_cast<uint32_t>(h) & (EM_VALUES_SLOTS - 1);
}

static bool em_values_step(EmValueTable *t)
{
    if (!t->active || !t->budget) {
        t->active = false;
        return false;
    }
    --t->budget;
    return true;
}

VPRIV void em_values_reset(EmValueTable *t, uint32_t budget)
{
    memset(t->entries, 0, sizeof(t->entries));
    t->budget = budget;
    t->active = budget != 0;
}

VPRIV uint32_t em_values_lookup(EmValueTable *t, EmValueKey key)
{
    if (!em_values_step(t))
        return 0;
    const EmValueEntry *e = &t->entries[em_values_hash(key)];
    const EmValueKey *k = &e->key;
    if (e->value && k->operation == key.operation && k->type == key.type &&
        k->left == key.left && k->right == key.right &&
        k->immediate == key.immediate) {
        return e->value;
    }
    return 0;
}

VPRIV bool em_values_insert(EmValueTable *t, EmValueKey key, uint32_t value)
{
    if (!em_values_step(t) || !value)
        return false;
    t->entries[em_values_hash(key)] =
        VCC_LITERAL(EmValueEntry, .key = key, .value = value);
    return true;
}
} // namespace codegen
