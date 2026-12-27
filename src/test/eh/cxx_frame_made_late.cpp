// The prologue behind the early returns (shrink-wrapping): each way through such a function gives its result
// and leaves the callee-saved registers as they were, and an exception thrown below it, before and
// after its frame is made, is unwound through it.
extern "C" int printf(const char *, ...);

struct Thrown {
    int value;
};
__attribute__((noinline)) int leaf(int x)
{
    if (x == 77)
        throw Thrown{x};
    return x * 3 + 1;
}
__attribute__((noinline)) int early(const int *p, int n)
{
    if (!p)
        return -1;
    if (n < 3)
        return n;
    int sum = 0;
    for (int i = 0; i < n; i++)
        sum += leaf(p[i]) * n;
    return sum;
}
// the return in front of the frame is reached from behind it too
__attribute__((noinline)) int shared(const int *p, int n)
{
    if (!p)
        return -1;
    int sum = 0;
    for (int i = 0; i < n; i++) {
        int v = leaf(p[i]);
        if (v < 0)
            return -1;
        sum += v;
    }
    return sum;
}
// moves on the edges in front of the frame, floating point
__attribute__((noinline)) double choice(const double *p, double y, int k)
{
    double a = 1, b = y;
    if (k == 1)
        a = p[0], b = p[1];
    else if (k == 2)
        a = p[1];
    if (a < b)
        return a - b;
    return leaf(k) + a * b;
}
// arguments on the stack, read in front of the frame and behind it
__attribute__((noinline)) long many(long a, long b, long c, long d, long e, long f, long g, long h)
{
    if (a == 0)
        return g - h;
    return leaf(static_cast<int>(a)) + b * h + g + c + d + e + f;
}
__attribute__((noinline)) int nested(int x, int y)
{
    if (x < 0)
        return y;
    if (y > 5) {
        int z = leaf(y);
        if (z > 40)
            return z;
        return z + leaf(x);
    }
    switch (x) {
    case 0:
        return 4;
    case 1:
        return y + 9;
    case 2:
        return leaf(y);
    default:
        return x ^ y;
    }
}
// what the callers keep in callee-saved registers
__attribute__((noinline)) long keeper(const int *p, int n)
{
    long a = n * 3L, b = n + 5L, c = n ^ 9L, d = n * 7L, e = n - 2L;
    long total = 0;
    for (int i = 0; i < 4; i++) {
        const int *q = p;
        if (i & 1)
            q = nullptr;
        total += early(q, n) + shared(q, n) * a - b + (c ^ d) + e;
        total += nested(i, n) + nested(i - 2, i * 4);
        a += i, b ^= total, c += b, d -= c, e += d;
    }
    return total + a + b + c + d + e;
}
int main()
{
    int numbers[6] = {1, 2, -9, 4, 5, 6}, bad[4] = {1, 2, 77, 3};
    for (int n = 0; n <= 6; n++)
        printf("%d %d %d %ld\n", early(numbers, n), early(nullptr, n), shared(numbers, n), keeper(numbers, n));
    double two[2] = {4.5, 2.25};
    for (int k = 0; k < 4; k++)
        printf("%g %g\n", choice(two, 8, k), choice(two, -8, k));
    printf("%ld %ld\n", many(0, 1, 2, 3, 4, 5, 60, 7), many(8, 1, 2, 3, 4, 5, 60, 7));
    long kept = numbers[1] * 1000L, other = numbers[2] + 5L;
    for (int k = 0; k < 3; k++) {
        try {
            if (k == 0)
                printf("%d\n", early(bad, 4));
            else if (k == 1)
                printf("%d\n", shared(bad, 4));
            else
                printf("%d\n", nested(3, 77));
        } catch (const Thrown &t) {
            printf("caught %d %ld %ld\n", t.value, kept + k, other - k);
        }
    }
}
