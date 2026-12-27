/* Two objects of two doubles whose members are stored in turn, first the one's, then the other's,
   and which are read as vectors in another block. */
extern "C" int printf(const char *, ...);
typedef float F4 __attribute__((vector_size(16)));
struct Pair {
    double low, high;
};

[[gnu::noinline]] F4 two(bool k, double a, double b, F4 *second)
{
    Pair x, y;
    if (k) {
        x.low = a;
        y.low = b;
        x.high = b;
        y.high = a;
    } else {
        y.high = a * 2;
        x.high = b * 2;
        x.low = a;
        y.low = b;
    }
    F4 p, q;
    __builtin_memcpy(&p, &x, 16);
    __builtin_memcpy(&q, &y, 16);
    *second = q;
    return p;
}
struct Four {
    float a, b, c, d;
};
[[gnu::noinline]] F4 fours(int n, float a, float b, F4 *second)
{
    Four x, y;
    x.a = a, y.a = b, x.b = b, y.b = a;
    x.c = a + b, y.c = b, x.d = 1, y.d = a;
    F4 sum = {}, p, q;
    for (int i = 0; i < n; i++) {
        __builtin_memcpy(&p, &x, 16);
        __builtin_memcpy(&q, &y, 16);
        sum += p;
        *second += q;
    }
    return sum;
}
void show(F4 v)
{
    Pair p;
    __builtin_memcpy(&p, &v, 16);
    printf("%g %g|", p.low, p.high);
}
void show_floats(F4 v)
{
    printf("%g %g %g %g|", (double)v[0], (double)v[1], (double)v[2], (double)v[3]);
}

int main()
{
    F4 second = {};
    for (int k = 0; k < 2; k++) {
        show(two(k, 1.5, 2.25, &second));
        show(second);
        printf("\n");
    }
    second = F4{};
    show_floats(fours(3, 2, 5, &second));
    show_floats(second);
    printf("\n");
}
