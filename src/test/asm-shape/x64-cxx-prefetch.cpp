/* C++: __builtin_prefetch emits the instruction its arguments pick, as clang does.
 *
 * Why: the C++ builder evaluated the arguments and emitted nothing, while the C walker
 * emitted the prefetch.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: _Z4readPKc: \tprefetcht0\t
 * MATCH: _Z5lowlyPKc: \tprefetchnta\t
 */
void read(const char *p) { __builtin_prefetch(p); }
void lowly(const char *p) { __builtin_prefetch(p, 0, 0); }
