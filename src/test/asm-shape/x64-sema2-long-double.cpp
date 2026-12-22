/* sema2: long double's arithmetic is the x87's instructions, __float128's
 * compiler-rt's functions.
 *
 * Why: the value is an object in memory either way; a double's instructions
 * would round it.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _Z3addee: faddp
 * MATCH: _Z3mulee: fldt
 * MATCH: _Z3addgg: __addtf3
 * MATCH: _Z4lessgg: __lttf2
 */
long double add(long double a, long double b) { return a + b; }
long double mul(long double a, long double b) { return a * b; }
__float128 add(__float128 a, __float128 b) { return a + b; }
bool less(__float128 a, __float128 b) { return a < b; }
