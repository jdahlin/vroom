// An over-aligned homogeneous aggregate that no longer fits in the vector
// registers is on the stack at the next 8 bytes (AAPCS64 C.4: its members'
// alignment, not the class's), where va_arg looks for it.
#include <stdarg.h>

struct __attribute__((aligned(32))) V {
    double a, b, c, d;
};

__attribute__((noinline)) V take(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    while (n--)
        va_arg(ap, double);
    V v = va_arg(ap, V);
    va_end(ap);
    return v;
}

int main()
{
    V in = {1, 2, 3, 4};
    V out = take(9, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0, in);
    return out.a != 1 || out.b != 2 || out.c != 3 || out.d != 4;
}
