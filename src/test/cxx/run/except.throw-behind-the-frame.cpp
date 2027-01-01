//% flags -fexceptions
// An exception from a call in code that runs without its function's frame, but stands behind the code that has one:
// the unwinder finds the caller's registers and stack there too.
extern "C" int printf(const char *, ...);

[[gnu::noinline]] long refuse(long n)
{
    asm volatile("" : : : "memory");
    if (n < 1)
        throw n;
    return n;
}
[[gnu::noinline]] long mix(long a, long b)
{
    asm volatile("" : : : "memory");
    return a * 31 + b;
}
[[gnu::noinline]] long work(long a, long b, long c, long n)
{
    if (n <= 0) [[unlikely]] {
        refuse(n);
        return -1;
    }
    long x = mix(a, b), y = mix(b, c), z = mix(c, a);
    return mix(x, y) + mix(y, z) + mix(z, x) + a + b + c + n;
}
[[gnu::noinline]] long outer(long a, long b, long c, long d)
{
    long p = mix(a, b), q = mix(b, c), r = mix(c, d), s = mix(d, a);
    try {
        p += work(a, b, c, d);
    } catch (long n) {
        p += n;
    }
    return p ^ q ^ r ^ s;
}

int main()
{
    const long plain = mix(1, 2) ^ mix(2, 3) ^ mix(3, 0) ^ mix(0, 1);
    printf("%d\n", outer(1, 2, 3, 0) == plain);
    printf("%d\n", outer(1, 2, 3, 4) != plain);
    printf("%d\n", outer(1, 2, 3, 0) == plain);
}
