/* interposition-none.c for arm64.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * FLAGS: -fPIC -fno-semantic-interposition
 * MATCH: calls: bl\s+\.Lshown\$local
 * MATCH: jumps: b\s+\.Lshown\$local
 * MATCH: reads: :lo12:\.Lvariable\$local
 * NO-MATCH: reads: :got
 * MATCH: calls_weak: bl\s+may_be_replaced
 */
int variable = 4;
__attribute__((noinline)) int shown(int x) { return x * x * x; }
__attribute__((weak)) int may_be_replaced(void) { return 1; }

int calls(int x) { return shown(x) + 2; }
int jumps(int x) { return shown(x + 1); }
int reads(void) { return variable; }
int calls_weak(void) { return may_be_replaced() + 1; }
