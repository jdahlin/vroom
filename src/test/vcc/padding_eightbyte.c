/*% skip when=arch:wasm32 why=assumes LP64 (a 64-bit long or pointer): with clang it passes for wasm64 and fails its own checks for wasm32 */
/* Records whose first eight bytes are an unnamed bit-field: returned, nine by name and nine through
   an ellipsis, past the registers. */
#include <stdarg.h>

int printf(const char *, ...);

typedef struct { int : 5; long a; } second_long;
typedef struct { int : 5; double a; } second_double;
typedef struct { long : 40; int : 5; float a; } second_float;

#define LISTED(T)                                                           \
    __attribute__((noinline)) double T##_sum(int n, ...)                    \
    {                                                                       \
        double sum = 0;                                                     \
        va_list ap;                                                         \
        va_start(ap, n);                                                    \
        for (int i = 0; i < n; i++)                                         \
            sum = sum * 10 + va_arg(ap, T).a;                               \
        va_end(ap);                                                         \
        return sum;                                                         \
    }                                                                       \
    __attribute__((noinline)) double T##_named(T a, T b, T c, T d, T e, T f, \
                                               T g, T h, T i)               \
    {                                                                       \
        return ((((((((a.a * 10. + b.a) * 10 + c.a) * 10 + d.a) * 10 + e.a) * 10 + \
                   f.a) * 10 + g.a) * 10 + h.a) * 10 + i.a);                \
    }                                                                       \
    __attribute__((noinline)) T T##_made(int a) { T x; x.a = a; return x; }
LISTED(second_long)
LISTED(second_double)
LISTED(second_float)

#define M(T, n) T##_made(n)
#define NINE(T) M(T, 1), M(T, 2), M(T, 3), M(T, 4), M(T, 5), M(T, 6), M(T, 7), M(T, 8), M(T, 9)
#define SHOW(T) printf(#T ": %.0f %.0f\n", T##_sum(9, NINE(T)), T##_named(NINE(T)))

int main(void)
{
    SHOW(second_long);
    SHOW(second_double);
    SHOW(second_float);
    return 0;
}
