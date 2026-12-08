/* calls of attributed functions the direct builder makes: preserve_most,
   preserve_all, and gnu_inline's external definition */
extern "C" {
extern __inline __attribute__((__gnu_inline__)) int abs(int x)
{
    if (x < 0)
        return -x;
    return x;
}
}

__attribute__((preserve_most, noinline)) static long kept(long a, long b)
{
    return a * 10 + b;
}

__attribute__((noinline)) static long sum(long x, long y, long z)
{
    long first = kept(x, y);
    return first + kept(y, z) + x + y + z;
}

int main()
{
    if (abs(-3) != 3)
        return 1;
    if (sum(1, 2, 3) != 41)
        return 2;
    return 0;
}
