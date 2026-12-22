/* -fsema2's accesses of _Atomic objects are the instructions clang picks: a
 * seq_cst load is a plain load, a seq_cst store an exchange, an addition a
 * locked one and any other read-modify-write a compare-exchange loop.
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
 */
_Atomic(int) v;
extern "C" {
int load() { return v; }
void store(int x) { v = x; }
int post() { return v++; }
void add(int x) { v += x; }
void multiply(int x) { v *= x; }
}
