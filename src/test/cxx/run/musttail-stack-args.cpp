// [[clang::musttail]] with arguments on the stack: more than 6 integers on
// System V x86-64, 4 on Windows x64, 8 on arm64, where Apple packs small ones.
[[gnu::noinline]] static int
callee(int a, int b, int c, int d, int e, int f, int g, int h)
{
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8;
}

[[gnu::noinline]] static int
caller(int a, int b, int c, int d, int e, int f, int g, int h)
{
    [[clang::musttail]] return callee(a, b, c, d, e, f, h, g);
}

// deep enough to overflow the stack if any link were an ordinary call
[[gnu::noinline]] static long turns(int n, long a, long b, long c, long d,
                                    long e, long f, long g, unsigned char h,
                                    unsigned char i, short j, bool k, int l,
                                    float m, long o)
{
    if (!n)
        return a + b * 2 + g * 3 + h * 1000 + i * 10000L + j * 100000L +
               k * 7 + l + static_cast<long>(m) + o;
    [[clang::musttail]] return turns(n - 1, b, a, c, d, e, f, g, i, h,
                                     static_cast<short>(-j), !k, l + 1, m, o);
}

int main()
{
    if (turns(1000001, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, true, 11, 12.0F, 13) !=
        2 + 2 + 21 + 9000 + 80000 - 1000000 + 0 + 1000012 + 12 + 13)
        return 1;
    int r = caller(1, 2, 3, 4, 5, 6, 7, 8);
    // expected: 1 + 4 + 9 + 16 + 25 + 36 + 8*7 + 7*8 = 91 + 56 + 56 = 203
    return r == 203 ? 0 : 1;
}
