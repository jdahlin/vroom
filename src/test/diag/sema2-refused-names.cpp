/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: a declaration whose analysis was refused declares nothing, and
   its names' later uses are refused with it, quietly, not reported as
   undeclared; a name that was never declared still is */
typedef int __attribute__((matrix_type(2, 2))) v4;
v4 a;
struct S {
    typedef int __attribute__((matrix_type(2, 2))) w;
    w b;
};
int c = S().w0;
__builtin_va_list l;
int d = undeclared;
