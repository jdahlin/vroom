/* -fno-semantic-interposition: a shared library calls the functions it defines and shows itself, by a local label, as
 * clang.  A variable keeps its shown name: a program that reaches it directly has a copy, which the library must use too.  So do
 * what the linker chooses among several, what is elsewhere and an address in data.
 *
 * Why: CPython's configure asks for it on Linux (--enable-optimizations), for libpython's calls of its own functions, each
 * of which went through a stub and the offset table.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * FLAGS: -fPIC -fno-semantic-interposition
 * MATCH: calls: call\w*\s+\.Lshown\$local
 * MATCH: jumps: jmp\w*\s+\.Lshown\$local
 * MATCH: reads: variable@GOTPCREL
 * MATCH: takes_address: \.Lshown\$local\(%rip\)
 * MATCH: calls_weak: may_be_replaced@PLT
 * MATCH: reads_elsewhere: elsewhere@GOTPCREL
 */
int variable = 4;
extern int elsewhere;
__attribute__((noinline)) int shown(int x) { return x * x * x; }
__attribute__((weak)) int may_be_replaced(void) { return 1; }

int calls(int x) { return shown(x) + 2; }
int jumps(int x) { return shown(x + 1); }
int reads(void) { return variable; }
int (*takes_address(void))(int) { return shown; }
int calls_weak(void) { return may_be_replaced() + 1; }
int reads_elsewhere(void) { return elsewhere; }
