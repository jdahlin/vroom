/* -O1: a small C++ template function (a linkonce definition) is inlined into its caller, as
 * clang -O1's inliner does; the call to it is gone, and the caller's body is the arithmetic.
 * Before, only -O2 inlined functions built directly from C++.
 *
 * Why: llvm-test-suite Adobe-C++/loop_unroll at -O1: hash_func2<int> and complete_hash_func<int>
 * stayed calls and the program ran 11x clang's instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-TEXT: _Z3usei: \tcall
 * NO-TEXT: _Z3usei: \tjmp
 */
template <typename T> T step(T x) { return 914237 * (x + 12345) - 13; }
template <typename T> T chain(T x) { return step(step(step(x))); }
int use(int x) { return chain(x); }
