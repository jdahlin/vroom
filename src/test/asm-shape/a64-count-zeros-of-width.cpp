/* __builtin_clzg(x, width) and __builtin_ctzg(x, width), as std::countl_zero
 * and std::countr_zero have them: clz's own answer for zero is the width, so
 * nothing tests x.  Another answer for zero is selected.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fvir-verify
 * MATCH: leading: \.LBB\d+_0:\n\tclz\tw0, w0\n\.LBB\d+_1:\n\tret
 * MATCH: trailing: \.LBB\d+_0:\n\trbit\tx0, x0\n\tclz\tx0, x0\n
 * MATCH: other: \tsubs\twzr, w0, #0\n
 */
extern "C" int leading(unsigned x) { return __builtin_clzg(x, 32); }
extern "C" int trailing(unsigned long x) { return __builtin_ctzg(x, 64); }
extern "C" int other(unsigned x) { return __builtin_clzg(x, 33); }
