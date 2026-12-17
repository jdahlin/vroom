// System V x86-64 [[clang::musttail]] with arguments on the stack (> 6 GPRs).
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

int main()
{
    int r = caller(1, 2, 3, 4, 5, 6, 7, 8);
    // expected: 1 + 4 + 9 + 16 + 25 + 36 + 8*7 + 7*8 = 91 + 56 + 56 = 203
    return r == 203 ? 0 : 1;
}
