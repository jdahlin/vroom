/* cxx-run-flags: -std=c++14 -fexceptions */
// On Windows a callee keeps rsi, rdi and xmm6-xmm15, so a value may stay in one of
// them over the call; a cleanup pad runs without xmm6-xmm15 brought back
// (runtime/seh-pad.S), so what it reads has to come from elsewhere.
#if defined(__x86_64__)
#define OVERWRITE                                                              \
    asm("pxor %%xmm6, %%xmm6\n\tpxor %%xmm7, %%xmm7\n\tpxor %%xmm8, %%xmm8\n\t" \
        "xorl %%esi, %%esi\n\txorl %%edi, %%edi"                               \
        : : : "rsi", "rdi", "xmm6", "xmm7", "xmm8", "cc")
#else
#define OVERWRITE asm("")
#endif

__attribute__((noinline)) int thrower(int x)
{
    OVERWRITE;
    if (x)
        throw x;
    return 5;
}

double seen;
long long kept;

struct Note {
    double value;
    long long number;
    ~Note()
    {
        seen += value;
        kept += number;
    }
};

__attribute__((noinline)) double sum(int x, double a, double b, long long p,
                                     long long q)
{
    Note note = {a * b, p * q};
    double c = a + b, d = a - b;
    long long r = p + q, s = p - q;
    try {
        int got = thrower(x);
        return c * d + static_cast<double>(r * s + got);
    } catch (int e) {
        return c + d * 100 + static_cast<double>(r * 1000 + s + e);
    }
}

int main()
{
    if (sum(0, 3, 2, 7, 4) != 5 + 33 + 5 || seen != 6 || kept != 28)
        return 1;
    if (sum(1, 3, 2, 7, 4) != 5 + 100 + 11000 + 3 + 1)
        return 2;
    if (seen != 12 || kept != 56)
        return 3;
    return 0;
}
