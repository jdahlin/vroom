/* diag-vxx-flags: -Wunused-variable */
/* a warning group's severity before, inside, between and after nested pushes, and
   where several pragmas are at one token (_Pragma in a macro) */
int a(int x) { int u1; return 0; }
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-variable"
int b(int x) { int u2; return 0; }
#pragma clang diagnostic push
#pragma clang diagnostic error "-Wunused-variable"
#pragma clang diagnostic warning "-Wunused-variable"
int c(int x) { int u3; return 0; }
#pragma clang diagnostic pop
int d(int x) { int u4; return 0; }
#pragma clang diagnostic pop
int e(int x) { int u5; return 0; }
#define P _Pragma("clang diagnostic push") _Pragma("clang diagnostic ignored \"-Wunused-variable\"") int u6; _Pragma("clang diagnostic pop") int u7;
int f(int x) { P return 0; }
