/* C++: an int result is returned as the 32-bit operation left it, as clang does; no movslq.
 *
 * Why: the C++ builder widened every 4-byte argument and result to its 64-bit ABI piece by its
 * signedness, a movslq per call; the upper half is unspecified in both ABIs, and the zero
 * extension it now uses is free after a 32-bit operation (llvm-test-suite Adobe-C++
 * loop_unroll's hash_func2: three calls per element).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: _Z1hi: \tmovslq\t%e
 */
int h(int seed) { return (914237 * (seed + 12345)) - 13; }
