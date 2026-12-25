/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [ext:gnu_compound_literals]: an array's outside any function is an object of
   static storage duration, of constant elements.  The lines are clang's. */
typedef int *unbound[];
int a, b;
int run();
int **x = (unbound){&a, &b};
int *y = (int[]){1, 2, 3};
int *z = (int[]){1, run(), 3};
static_assert(sizeof((int[]){1, 2, 3}) == 3 * sizeof(int));
