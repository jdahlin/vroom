// A vectorized loop over a * b + c, a * b - c, c - a * b and -(a * b) - c has the signs of the scalar one, fused or not.
//
// Why: arm64's lowering negated the addend of a * b - c and then subtracted the product too.
extern "C" int printf(const char *, ...);

constexpr int N = 19;
double a[N], b[N], c[N], out[N];
float af[N], bf[N], cf[N], outf[N];

template <int Kind, typename T> __attribute__((noinline)) void run(T *o, const T *x, const T *y, const T *z, int n)
{
    for (int i = 0; i < n; i++) {
        if constexpr (Kind == 0)
            o[i] = x[i] * y[i] + z[i];
        else if constexpr (Kind == 1)
            o[i] = x[i] * y[i] - z[i];
        else if constexpr (Kind == 2)
            o[i] = z[i] - x[i] * y[i];
        else
            o[i] = -(x[i] * y[i]) - z[i];
    }
}

// the addend is the same in every round and needed after it
__attribute__((noinline)) double constant_addend(const double *x, int n)
{
    double sum = 0;
    for (int i = 0; i < n; i++)
        sum += (3 * (x[i] + 2) - 13) * 5 - 13;
    return sum;
}

template <int Kind> int check()
{
    int bad = 0;
    run<Kind>(out, a, b, c, N);
    run<Kind>(outf, af, bf, cf, N);
    for (int i = 0; i < N; i++) {
        // (small whole numbers: exact however it is rounded)
        const int product = (i + 1) * (i - 4), addend = 3 * i + 7;
        const int want = (Kind >= 2 ? -product : product) + (Kind & 1 ? -addend : addend);
        bad += out[i] != want;
        bad += outf[i] != static_cast<float>(want);
    }
    return bad;
}

int main()
{
    for (int i = 0; i < N; i++) {
        a[i] = i + 1, b[i] = i - 4, c[i] = 3 * i + 7;
        af[i] = static_cast<float>(a[i]), bf[i] = static_cast<float>(b[i]), cf[i] = static_cast<float>(c[i]);
    }
    printf("%d %d %d %d %g\n", check<0>(), check<1>(), check<2>(), check<3>(), constant_addend(a, N));
    return 0;
}
