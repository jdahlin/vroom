/* cxx-run-vflags: -fvir-cxx=only */
/* [ext:gnu_va_arg] [expr.call]/12 va_arg of every register class, past the
   registers into the stack, of aggregates, and a va_list copied, passed on
   and referred to. */
typedef __builtin_va_list va_list;

struct Pair { long a, b; };
struct Floats { float x, y, z; };
struct Doubles { double v[4]; };
struct Mixed { double d; int i; };
struct Big { long v[5]; };
struct Small { char c[3]; };
struct Empty {};

static long ints(int n, ...)
{
    va_list ap, copy;
    __builtin_va_start(ap, n);
    __builtin_va_copy(copy, ap);
    long s = 0;
    for (int i = 0; i < n; i++)
        s = s * 3 + __builtin_va_arg(ap, int);
    for (int i = 0; i < n; i++)
        s -= __builtin_va_arg(copy, int);
    __builtin_va_end(copy);
    __builtin_va_end(ap);
    return s;
}

static double reals(int n, ...)
{
    va_list ap;
    __builtin_va_start(ap, n);
    double s = 0;
    for (int i = 0; i < n; i++)
        s = s * 2 + __builtin_va_arg(ap, double);
    __builtin_va_end(ap);
    return s;
}

static long aggregates(int n, ...)
{
    va_list ap;
    __builtin_va_start(ap, n);
    long s = 0;
    for (int i = 0; i < n; i++) {
        Pair p = __builtin_va_arg(ap, Pair);
        Floats f = __builtin_va_arg(ap, Floats);
        Doubles d = __builtin_va_arg(ap, Doubles);
        Mixed m = __builtin_va_arg(ap, Mixed);
        __builtin_va_arg(ap, Empty);
        Big b = __builtin_va_arg(ap, Big);
        Small c = __builtin_va_arg(ap, Small);
        int k = __builtin_va_arg(ap, int);
        s = s * 7 + p.a + p.b * 3 + (long)(f.x + f.y * 2 + f.z * 4) +
            (long)(d.v[0] + d.v[3] * 5) + (long)m.d + m.i + b.v[0] + b.v[4] +
            c.c[0] + c.c[2] + k;
    }
    __builtin_va_end(ap);
    return s;
}

static long wide(int n, ...)
{
    va_list ap;
    __builtin_va_start(ap, n);
    long s = 0;
    for (int i = 0; i < n; i++) {
        s += __builtin_va_arg(ap, int);
        __int128 w = __builtin_va_arg(ap, __int128);
        long double q = __builtin_va_arg(ap, long double);
        s = s * 5 + (long)(w >> 64) + (long)w + (long)(q * 4);
    }
    __builtin_va_end(ap);
    return s;
}

static int second(va_list &ap)
{
    return __builtin_va_arg(ap, int);
}

static int by_value(va_list ap)
{
    va_list again;
    __builtin_va_copy(again, ap);
    int a = __builtin_va_arg(ap, int);
    int b = __builtin_va_arg(ap, int);
    int c = __builtin_va_arg(again, int);
    __builtin_va_end(again);
    return a * 100 + b * 10 + c;
}

static int forward(int n, ...)
{
    va_list ap;
    __builtin_va_start(ap, n);
    int r = by_value(ap);
    __builtin_va_end(ap);
    __builtin_va_start(ap, n);
    int x = second(ap);
    r = r * 100 + x * 10 + second(ap);
    __builtin_va_end(ap);
    return r;
}

int main()
{
    if (ints(10, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10) != 44281 - 55)
        return 1;
    if (reals(10, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0) != 2036.0)
        return 2;
    Pair p{1, 2};
    Floats f{1, 2, 3};
    Doubles d{{1, 2, 3, 4}};
    Mixed m{2.5, 3};
    Big b{{1, 2, 3, 4, 5}};
    Small c{{1, 2, 3}};
    long one = aggregates(1, p, f, d, m, Empty(), b, c, 9);
    if (one != 7 + 17 + 21 + 5 + 6 + 4 + 9)
        return 3;
    if (aggregates(3, p, f, d, m, Empty(), b, c, 9, p, f, d, m, Empty(), b, c,
                   9, p, f, d, m, Empty(), b, c, 9) != one * (49 + 7 + 1))
        return 4;
    __int128 w = ((__int128)3 << 64) + 4;
    long first = 1 * 5 + 3 + 4 + 6;
    if (wide(1, 1, w, 1.5L) != first)
        return 5;
    long all = 0;
    for (int i = 0; i < 4; i++)
        all = (all + 1) * 5 + 13;
    if (wide(4, 1, w, 1.5L, 1, w, 1.5L, 1, w, 1.5L, 1, w, 1.5L) != all)
        return 6;
    if (forward(0, 7, 8) != 78778)
        return 7;
    return 0;
}
