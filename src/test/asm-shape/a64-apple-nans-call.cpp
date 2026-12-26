/* [ext:clang_builtin_functions] __builtin_nans of a string that is not a literal reads it at run time: libm's nans and nansf.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z1aPKc: (.*\n)*?\tbl?\t_nans\n
 * MATCH: __Z1bPKc: (.*\n)*?\tbl?\t_nansf\n
 */
double a(const char *s) { return __builtin_nans(s); }
float b(const char *s) { return __builtin_nansf(s); }
