/* va_arg of a homogeneous vector aggregate larger than 16 bytes once the
   vector registers are used up: on arm64's stack it is 16-byte aligned (the
   int before it leaves the area at 8). */
#include <stdarg.h>
#include <stdio.h>
typedef float Lanes __attribute__((vector_size(16)));
struct Pair {
    Lanes a, b;
};
static void __attribute__((noinline)) read_all(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    for (int k = 0; k < n; k++) {
        int i = va_arg(ap, int);
        struct Pair x = va_arg(ap, struct Pair);
        double z = va_arg(ap, double);
        printf("%d %g %g %g\n", i, (double)x.a[1], (double)x.b[0], z);
    }
    va_end(ap);
}
#define ARGS(k) k, (struct Pair){{1, k + 2}, {k + 3, 4}}, k + 0.5
int main(void)
{
    read_all(6, ARGS(0), ARGS(1), ARGS(2), ARGS(3), ARGS(4), ARGS(5));
    return 0;
}
