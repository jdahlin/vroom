/* cxx-run-flags: -std=c++20 -fsema2 */
/* [ext:gnu_compound_literals]: arrays of namespace scope, objects of static
   storage duration (seen refused before) */
extern "C" int printf(const char *, ...);
typedef int *t[];
int a = 1, b = 2;
int **x = (t){&a, &b};
int *y = (int[]){1, 2, 3};
const char **names = (const char *[]){"one", "two"};
struct P { int v; const int *w; };
P ps[] = {{2, (int[]){5, 6}}, {1, (int[3]){7}}};
const int *c = (const int[]){9, 8};
unsigned long n = sizeof((int[]){1, 2, 3, 4});
namespace { double *d = (double[]){1.5, 2.5}; }
int first = ((int[]){4, 5})[1];
int main() {
    y[1] += 40; *x[1] = 7;
    printf("%d %d %d %s %d %d %d %d %lu %g %d\n", *x[0], b, y[1], names[1], ps[0].w[1], ps[1].w[0], ps[1].w[2], c[1], n, d[1], first);
}
