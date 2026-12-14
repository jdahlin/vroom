// [ext:clang_builtin_functions] __builtin_nans of a string that is not a literal reads it at run time: libm's nans and nansf.
// CHECK: __Z1aPKc: (.*\n)*?\tbl?\t_nans\n
// CHECK: __Z1bPKc: (.*\n)*?\tbl?\t_nansf\n
double a(const char *s) { return __builtin_nans(s); }
float b(const char *s) { return __builtin_nansf(s); }
