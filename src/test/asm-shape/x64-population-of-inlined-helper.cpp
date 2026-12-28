/* Whether there is POPCNT is asked of the function a count of bits ends up in, not of the header's
 * helper it was written in (simdjson's _popcnt64, 15 instructions a word in its Haswell kernel);
 * where there is none, the sums of bit fields are made as before.
 *
 * TARGET: x86_64-linux-gnu
 * WITH: with_popcnt: popcntq
 * WITHOUT: with_popcnt: imulq
 * WITH: without_popcnt: imulq
 * WITHOUT: without_popcnt: popcntq
 */
static inline __attribute__((always_inline)) int ones(unsigned long long x)
{
	return __builtin_popcountll(x);
}

extern "C" {
__attribute__((target("popcnt"))) int with_popcnt(unsigned long long x)
{
	return ones(x);
}

int without_popcnt(unsigned long long x)
{
	return ones(x);
}
}
