/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* va_start, va_arg, va_copy and va_end built through VIR (AAPCS64's va_list:
 * the general and FP/SIMD register save areas, then __stack; System V's on
 * x86-64: gp_offset, fp_offset, then overflow_arg_area): ints, doubles,
 * floats promoted, small and large records, HFAs, 16-aligned
 * values, and enough arguments to go past the save areas onto the stack. */
#include <stdarg.h>
#include <stdio.h>

struct small {
    char c;
    short s;
    int i;
};
struct pair {
    long a, b;
};
struct big {
    long v[5];
};
struct hfa2 {
    double x, y;
};
struct hfa3f {
    float a, b, c;
};
struct hfa4 {
    double v[4];
};
struct al16 {
    _Alignas(16) long a;
    long b;
};

__attribute__((noinline)) static long ints(int n, ...)
{
    va_list ap;
    long s = 0;

    va_start(ap, n);
    for (int i = 0; i < n; i++)
        s = s * 3 + va_arg(ap, int);
    va_end(ap);
    return s;
}

__attribute__((noinline)) static double doubles(int n, ...)
{
    va_list ap;
    double s = 0;

    va_start(ap, n);
    for (int i = 0; i < n; i++)
        s = s * 1.5 + va_arg(ap, double);
    va_end(ap);
    return s;
}

/* named arguments in both register files first: the unnamed ones start
 * after them */
__attribute__((noinline)) static double mixed(int a, double b, int c, ...)
{
    va_list ap;
    double s = a + b + c;

    va_start(ap, c);
    for (int i = 0; i < 12; i++) {
        s += va_arg(ap, long) * 2;
        s += va_arg(ap, double);
    }
    va_end(ap);
    return s;
}

__attribute__((noinline)) static long records(int n, ...)
{
    va_list ap;
    long s = 0;

    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        struct small m = va_arg(ap, struct small);
        struct pair p = va_arg(ap, struct pair);
        struct big g = va_arg(ap, struct big);
        struct al16 q = va_arg(ap, struct al16);

        s = s * 7 + m.c + m.s + m.i;
        s = s * 7 + p.a - p.b;
        for (int k = 0; k < 5; k++)
            s = s * 7 + g.v[k];
        s = s * 7 + q.a + q.b;
    }
    va_end(ap);
    return s;
}

__attribute__((noinline)) static double hfas(int n, ...)
{
    va_list ap;
    double s = 0;

    va_start(ap, n);
    for (int i = 0; i < n; i++) {
        struct hfa2 a = va_arg(ap, struct hfa2);
        struct hfa3f b = va_arg(ap, struct hfa3f);
        struct hfa4 c = va_arg(ap, struct hfa4);

        s = s * 1.25 + a.x - a.y;
        s = s * 1.25 + b.a + b.b * 2 + b.c * 3;
        s = s * 1.25 + c.v[0] + c.v[1] * 2 + c.v[2] * 3 + c.v[3] * 4;
    }
    va_end(ap);
    return s;
}

__attribute__((noinline)) static long sum_list(int n, va_list ap)
{
    long s = 0;

    for (int i = 0; i < n; i++)
        s = s * 5 + va_arg(ap, int);
    return s;
}

/* va_copy: the copy reads the same arguments again, independently */
__attribute__((noinline)) static long copies(int n, ...)
{
    va_list ap, aq;
    long s;

    va_start(ap, n);
    va_copy(aq, ap);
    s = sum_list(n, ap);
    s = s * 1000 + sum_list(n, aq);
    va_end(aq);
    va_end(ap);
    return s;
}

/* pointers and floats (promoted to double) */
__attribute__((noinline)) static int format(char *out, const char *f, ...)
{
    va_list ap;
    int n = 0;

    va_start(ap, f);
    for (; *f; f++)
        switch (*f) {
        case 'd':
            n += sprintf(out + n, "%d,", va_arg(ap, int));
            break;
        case 's':
            n += sprintf(out + n, "%s,", va_arg(ap, const char *));
            break;
        case 'f':
            n += sprintf(out + n, "%g,", va_arg(ap, double));
            break;
        }
    va_end(ap);
    return n;
}

int main(void)
{
    struct small m = {1, 2, 3};
    struct pair p = {40, 5};
    struct big g = {{1, 2, 3, 4, 5}};
    struct al16 q = {6, 7};
    struct hfa2 a = {1.5, 0.25};
    struct hfa3f b = {1, 2, 3};
    struct hfa4 c = {{0.5, 1, 1.5, 2}};
    char buf[128];
    float fl = 2.5f;

    printf("%ld\n", ints(12, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12));
    printf("%g\n", doubles(11, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0,
                           10.0, 11.0));
    printf("%g\n", mixed(1, 2.5, 3, 1L, 0.5, 2L, 1.5, 3L, 2.5, 4L, 3.5, 5L,
                         4.5, 6L, 5.5, 7L, 6.5, 8L, 7.5, 9L, 8.5, 10L, 9.5,
                         11L, 10.5, 12L, 11.5));
    printf("%ld\n", records(3, m, p, g, q, m, p, g, q, m, p, g, q));
    printf("%g\n", hfas(3, a, b, c, a, b, c, a, b, c));
    printf("%ld\n", copies(10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    format(buf, "dsfdf", 42, "str", fl, -7, 1e10);
    puts(buf);
    return 0;
}
