/* -fsemantic-interposition: a function that a shared library shows may be replaced by one that does something else, so it is
 * called and not inlined; a static or hidden one may not.  Without the option, as clang, the replacement is taken to mean the
 * same.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2 -O3
 * FLAGS: -fPIC -fsemantic-interposition
 * MATCH: calls: shown@PLT
 * NO-MATCH: calls_own: callq|jmp
 */
int shown(int x) { return x + 1; }
static int own(int x) { return x + 2; }
__attribute__((visibility("hidden"))) int hidden(int x) { return x + 3; }

int calls(int x) { return shown(x) * 2; }
int calls_own(int x) { return own(x) * hidden(x); }
