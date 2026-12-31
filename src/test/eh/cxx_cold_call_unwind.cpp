// A call in a cold block that saves registers itself, in a function that has no frame: an exception thrown
// below it is unwound through it, and the caller's registers are as they were.
extern "C" int printf(const char *, ...);

struct Thrown {
    int value;
};
__attribute__((noinline)) int leaf(int x)
{
    if (x > 40)
        throw Thrown{x};
    return x * 3 + 1;
}
__attribute__((noinline)) long frameless(int n, long a, double f)
{
    long r = a * n;

    if (__builtin_expect(n > 7, 0))
        r += leaf(n) + leaf(n + 1);
    return r + a + static_cast<long>(f);
}
__attribute__((noinline)) long around(int n)
{
    long a = n * 5, b = n + 11, c = n ^ 3, d = n - 9;
    long r = 0;

    try {
        r = frameless(n, a, 2.5);
    } catch (const Thrown &t) {
        r = -t.value;
    }
    return r + a * 2 + b * 3 + c * 5 + d * 7;
}

int main()
{
    long sum = 0;

    for (int i = 0; i < 48; i++)
        sum = sum * 3 + around(i);
    printf("%ld\n", sum);
    return 0;
}
