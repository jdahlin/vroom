/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: the calls of builtins sema2 rejects */
int *address() { return __builtin_addressof(1); }
long few(long x) { return __builtin_expect(x); }
void *none() { return __builtin_alloca(); }
int two(int x) { return __builtin_constant_p(x, x); }
bool evaluated() { return __builtin_is_constant_evaluated(1); }
