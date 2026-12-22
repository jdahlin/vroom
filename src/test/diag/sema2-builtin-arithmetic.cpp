/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: the operands popcountg and mul_overflow reject */
int signed_(int i) { return __builtin_popcountg(i); }
bool constant(int i, unsigned u, const int *p) { return __builtin_mul_overflow(i, u, p); }
bool floating(unsigned u, unsigned *p) { return __builtin_mul_overflow(1.0, u, p); }
bool f(const int (&out)[1]) { return __builtin_mul_overflow(2, 3, out); }
