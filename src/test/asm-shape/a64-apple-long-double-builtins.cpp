/* [ext:gnu_library_builtins] __builtin_powil is the run-time helper's call (long double is double here), __builtin_acoshl a call of acoshl.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z1ge: (.*\n)*?\tbl?\t_acoshl\n
 * MATCH: __Z1hei: (.*\n)*?\tbl?\t___powidf2\n
 */
long double g(long double x) { return __builtin_acoshl(x); }
long double h(long double x, int n) { return __builtin_powil(x, n); }
