/* Unions of one scalar as unnamed arguments and through a pointer to a
 * function, whose type names the scalar. */
#include <stdarg.h>
#include <stdio.h>

union word { int a; };
struct holder { union word u; };
union real { double d; };

__attribute__((noinline)) static double sum(int n, ...)
{
    va_list list;
    double all = n;
    va_start(list, n);
    all += va_arg(list, union word).a;
    all += va_arg(list, struct holder).u.a;
    all += va_arg(list, union real).d;
    all += va_arg(list, int);
    va_end(list);
    return all;
}
__attribute__((noinline)) static union word next(union word w)
{
    w.a++;
    return w;
}
union word (*volatile step)(union word) = next;

int main(void)
{
    union word w = {1};
    struct holder h = {{20}};
    union real r = {300.5};
    printf("%g %d\n", sum(4000, w, h, r, 50000), step(w).a);
    return 0;
}
