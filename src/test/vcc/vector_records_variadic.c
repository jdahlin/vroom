/* Records of one 16-byte vector through an ellipsis: a struct, unions with another member before
   and after the vector.  Refused on x86-64 before, or read from the wrong place. */
#include <stdarg.h>

int printf(const char *, ...);

typedef double v2 __attribute__((vector_size(16)));
struct plain { v2 a; };
union after { float f; v2 a; };
union doubles { double d[2]; v2 a; };
union integer { int i; v2 a; };

#define LISTED(T, name)                                  \
    __attribute__((noinline)) double name(int n, ...)    \
    {                                                    \
        double sum = 0;                                  \
        va_list ap;                                      \
        va_start(ap, n);                                 \
        for (int i = 0; i < n; i++) {                    \
            T x = va_arg(ap, T);                         \
            sum = sum * 10 + x.a[0] + 2 * x.a[1];        \
            sum += va_arg(ap, int) + va_arg(ap, double); \
        }                                                \
        va_end(ap);                                      \
        return sum;                                      \
    }
LISTED(struct plain, plain)
LISTED(union after, after)
LISTED(union doubles, doubles)
LISTED(union integer, integer)

#define CALL(name, x) printf(#name ": %.1f\n", name(6, x, 1, 0.5, x, 1, 0.5, x, 1, 0.5, x, 1, 0.5, \
                                                    x, 1, 0.5, x, 1, 0.5))

int main(void)
{
    v2 v = {1, 2};
    struct plain p = {v};
    union after a = {.a = v};
    union doubles d = {.a = v};
    union integer i = {.a = v};

    CALL(plain, p);
    CALL(after, a);
    CALL(doubles, d);
    CALL(integer, i);
    return 0;
}
