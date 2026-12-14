#include <assert.h>
#include "codegen/flow/values.cpp"
namespace codegen
{
int test_main()
{
 EmValueTable t = {.entries[0].key.operation=0};
 EmValueKey a = {.operation=1, .type=2, .left=3, .right=4, .immediate=5}, b = a;
 assert(!em_values_lookup(&t, a));
 em_values_reset(&t, 100);
 assert(!em_values_lookup(&t, a));
 assert(!em_values_insert(&t, a, 0));
 assert(em_values_insert(&t, a, 11));
 assert(em_values_lookup(&t, a) == 11);
 b.type++;
 assert(!em_values_lookup(&t, b));
 b = a; b.left++;
 assert(!em_values_lookup(&t, b));
 b = a; b.right++;
 assert(!em_values_lookup(&t, b));
 b = a; b.immediate++;
 assert(!em_values_lookup(&t, b));
 b = a; b.operation++;
 assert(!em_values_lookup(&t, b));
 /* Find a real collision; eviction must never return the wrong identity. */
 b = a;
 do { b.immediate++; } while (em_values_hash(a) != em_values_hash(b));
 assert(em_values_insert(&t, b, 12));
 assert(!em_values_lookup(&t, a));
 assert(em_values_lookup(&t, b) == 12);
 /* A block boundary discards all previous identities. */
 em_values_reset(&t, 2);
 assert(!em_values_lookup(&t, b));
 assert(em_values_insert(&t, a, 13));
 assert(!em_values_lookup(&t, a)); /* budget exhausted: no stale facts */
 assert(!em_values_insert(&t, a, 14));
 em_values_reset(&t, 1);
 assert(!em_values_lookup(&t, a));
 em_values_reset(&t, 0);
 assert(!em_values_insert(&t, a, 15));
 assert(!em_values_lookup(&t, a));
 return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
