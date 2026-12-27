/* cxx-run-requires: os!=windows */
/* Classes whose first eight bytes are an unnamed bit-field, and unions of a long double and
   integers: returned, nine by name and nine through an ellipsis, past the registers. */
#include <stdarg.h>

extern "C" int printf(const char *, ...);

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

union words { long double a; long b[2]; };
union bytes { long double a; char b[9]; };
__attribute__((noinline)) words words_made(long a) { words x; x.b[0] = a; x.b[1] = a + 1; return x; }
__attribute__((noinline)) bytes bytes_made(int a)
{
    bytes x = {};
    x.b[0] = (char)a;
    x.b[8] = (char)(a + 1);
    return x;
}
__attribute__((noinline)) long words_named(int k, words a, words b, words c)
{
    return k + a.b[0] + 10 * a.b[1] + 100 * b.b[0] + 1000 * b.b[1] + 10000 * c.b[0] + 100000 * c.b[1];
}
__attribute__((noinline)) long bytes_named(int k, bytes a, bytes b, bytes c)
{
    return k + a.b[0] + 10 * a.b[8] + 100 * b.b[0] + 1000 * b.b[8] + 10000 * c.b[0] + 100000 * c.b[8];
}

int main()
{
    SHOW(second_long);
    SHOW(second_double);
    SHOW(second_float);
    printf("%ld\n", words_named(1000000, words_made(1), words_made(3), words_made(5)));
    printf("%ld\n", bytes_named(1000000, bytes_made(1), bytes_made(3), bytes_made(5)));
}
