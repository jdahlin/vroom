// [ext:gnu_library_builtins] the NaN and infinity constants and the
// classifications of float, double and long double, built straight to VIR
/* cxx-run-vflags: -fvir-cxx=only */
extern "C" int printf(const char *, ...);

template <class T> __attribute__((noinline)) void classify(T v)
{
    volatile T held = v;
    T x = held;
    printf("%d%d%d%d%d%d%d\n", __builtin_isnan(x), !!__builtin_isinf(x),
           __builtin_isfinite(x), __builtin_isnormal(x),
           __builtin_issubnormal(x), __builtin_iszero(x),
           __builtin_issignaling(x));
    printf("%d\n", !!__builtin_signbit(x));
}

template <class T> void all(T smallest, T nan, T signaling, T infinity)
{
    T values[] = {0, -T(0), 1, -1, smallest, -smallest,
                  nan, signaling, infinity, -infinity};
    for (T v : values)
        classify(v);
}

int main()
{
    all<float>(1e-45f, __builtin_nanf(""), __builtin_nansf("0x12"),
               __builtin_inff());
    all<double>(4.9e-324, __builtin_nan(""), __builtin_nans(""),
                __builtin_huge_val());
    all<long double>(__LDBL_DENORM_MIN__, __builtin_nanl("0x7"),
                     __builtin_nansl("0x123"), __builtin_huge_vall());
    classify<long double>(__builtin_infl());
}
