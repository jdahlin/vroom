// The direct builder's variable length arrays: the bound evaluated once,
// sizeof at run time, over-alignment, and the stack given back when the scope
// is left by falling off, continue, break or return.
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

int calls;
int bound(int n)
{
    calls++;
    return n;
}
bool near(unsigned long a, unsigned long b)
{
    if (a < b)
        return b - a < 4096;
    return a - b < 4096;
}
long long loop(int n, int rounds)
{
    unsigned long first = 0;
    long long total = 0;
    for (int r = 0; r < rounds; r++) {
        int a[bound(n)];
        int b[n] __attribute__((aligned(64)));
        for (int i = 0; i < n; i++)
            a[i] = b[i] = i + r;
        if (!r)
            first = reinterpret_cast<unsigned long>(a);
        else if (!near(first, reinterpret_cast<unsigned long>(a)))
            return -1;
        if (reinterpret_cast<unsigned long>(b) % 64)
            return -2;
        if (r % 3 == 0)
            continue;
        if (r == rounds - 2)
            break;
        total += a[n - 1] + b[0] + static_cast<int>(sizeof a / sizeof a[0]);
    }
    return total;
}
int rows(int n)
{
    int m[n][3];
    for (int i = 0; i < n; i++)
        for (int j = 0; j < 3; j++)
            m[i][j] = i * 10 + j;
    return m[n - 1][2] + static_cast<int>(sizeof m);
}

int main()
{
    long long looped = loop(100, 100000);
    printf("%lld %d %d\n", looped, calls, rows(5));
}
