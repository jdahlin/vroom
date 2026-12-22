/* -fsema2's accesses of _Atomic objects are the instructions clang picks: a
 * seq_cst load is a plain load, a seq_cst store an exchange, an addition a
 * locked one and any other read-modify-write a compare-exchange loop.  A
 * builtin's access and an addition of a 16-byte object call libatomic's
 * functions of that size, as clang does.
 *
 * Why: a plain store is not sequentially consistent, and nothing else shows
 * that it was one: the programs' results are the same.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * TEXT: load: \tmovl\tv\(%rip\), %eax
 * TEXT: store: \txchgl\t
 * MATCH: post: \tlock xaddl\t
 * MATCH: add: \tlock xaddl\t
 * MATCH: multiply: \tlock cmpxchgl\t
 * MATCH: load_wide: __atomic_load_16
 * MATCH: add_wide: __atomic_fetch_add_16
 * MATCH: swap_wide: __atomic_compare_exchange_16
 */
_Atomic(int) v;
extern "C" {
int load() { return v; }
void store(int x) { v = x; }
int post() { return v++; }
void add(int x) { v += x; }
void multiply(int x) { v *= x; }
_Atomic(__int128) w;
void load_wide(__int128 *out) { *out = __c11_atomic_load(&w, 5); }
void add_wide(__int128 x) { w += x; }
void swap_wide(__int128 *e, __int128 x)
{
    __c11_atomic_compare_exchange_strong(&w, e, x, 5, 5);
}
}
