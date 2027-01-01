/* diag-flags: -pedantic-errors -Wno-error=excess-initializers -Wno-macro-redefined */
/* what the standard has not is an error, also where the warning is on without
   -pedantic; an option for the group wins */
char *s = "\q";
int a[1] = {1, 2};
#define M 1
#define M 2
int f(int c) { return c ?: 1; }
int g(void) { int v; return v; }
