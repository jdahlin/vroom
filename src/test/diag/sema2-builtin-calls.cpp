/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [impl.clang]: the calls of builtins sema2 rejects */
int *address() { return __builtin_addressof(1); }
long few(long x) { return __builtin_expect(x); }
