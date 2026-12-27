/* A vector chosen by a condition: which operand's register the result shares, conditions of
   integer and float compares, and of a value. */
extern "C" int printf(const char *, ...);
typedef int I4 __attribute__((vector_size(16)));
typedef float F4 __attribute__((vector_size(16)));
typedef double D2 __attribute__((vector_size(16)));
typedef short S8 __attribute__((vector_size(16)));

[[gnu::noinline]] I4 first(I4 x, I4 y, bool b) { return b ? x : y; }
[[gnu::noinline]] I4 second(I4 x, I4 y, bool b) { return b ? y : x; }
[[gnu::noinline]] F4 neither(F4, F4 x, F4 y, int n) { return n > 3 ? x : y; }
[[gnu::noinline]] D2 by_floats(D2 x, D2 y, double a, double b) { return a < b ? x : y; }
[[gnu::noinline]] D2 by_not_less(D2 x, D2 y, double a, double b) { return !(a < b) ? x : y; }
[[gnu::noinline]] D2 by_equal(D2 x, D2 y, double a, double b) { return a == b ? x : y; }
[[gnu::noinline]] S8 by_unsigned(S8 x, S8 y, unsigned long a, unsigned long b)
{
    return a >= b ? x : y;
}
[[gnu::noinline]] I4 both(I4 x, I4 y, int a, int b) { return a > 0 && b > 0 ? x : y; }
/* the operands are read again after the choice */
[[gnu::noinline]] I4 kept(I4 x, I4 y, bool b) { return (b ? x : y) * 100 + x * 10 + y; }
[[gnu::noinline]] I4 loop(const I4 *v, const int *pick, int n)
{
    I4 last = {};
    for (int i = 0; i < n; i++)
        last = pick[i] ? v[i] : last;
    return last;
}
void show(I4 v) { printf("%d %d %d %d|", v[0], v[1], v[2], v[3]); }

int main()
{
    const I4 x = {1, 2, 3, 4}, y = {5, 6, 7, 8};
    const F4 p = {1, 2, 3, 4}, q = {5, 6, 7, 8};
    const D2 r = {1, 2}, s = {3, 4};
    const double nan = __builtin_nan("");
    for (int k = 0; k < 2; k++) {
        show(first(x, y, k));
        show(second(x, y, k));
        show(both(x, y, k, 1));
        show(kept(x, y, k));
        const F4 f = neither(p, p, q, 3 + k);
        printf("%g %g|", (double)f[0], (double)f[3]);
        const S8 u = by_unsigned((S8)x, (S8)y, -1ul, k - 1ul);
        printf("%d %d\n", u[0], u[6]);
    }
    const double values[][2] = {{1, 2}, {2, 1}, {1, 1}, {nan, 1}, {1, nan}};
    for (const auto &v : values) {
        const D2 a = by_floats(r, s, v[0], v[1]), b = by_not_less(r, s, v[0], v[1]),
                 c = by_equal(r, s, v[0], v[1]);
        printf("%g %g|%g %g|%g %g\n", a[0], a[1], b[0], b[1], c[0], c[1]);
    }
    const I4 many[] = {x, y, x + y, y - x};
    const int pick[] = {0, 1, 1, 0};
    show(loop(many, pick, 4));
    show(loop(many, pick, 1));
    printf("\n");
}
