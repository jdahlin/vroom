// libstdc++ <cmath>'s std::fpclassify (Boost.Charconv) is
// __builtin_fpclassify: each class of a float, a double and a long double.
enum { Nan = 0, Infinite = 1, Normal = 4, Subnormal = 3, Zero = 2 };

template <class T> static int classify(T x)
{
    return __builtin_fpclassify(Nan, Infinite, Normal, Subnormal, Zero, x);
}

template <class T> static int check(T tiny)
{
    volatile T zero = 0;
    volatile T one = 1;
    volatile T small = tiny;
    const T inf = one / zero;
    const T values[5] = {zero / zero, inf, one + one, small, zero};
    const int want[5] = {Nan, Infinite, Normal, Subnormal, Zero};
    for (int i = 0; i < 5; i++) {
        if (classify(values[i]) != want[i])
            return 1 + i;
        if (classify(-values[i]) != want[i])
            return 6 + i;
    }
    return 0;
}

int main()
{
    int r = check<float>(1e-45f);
    if (!r)
        r = check<double>(4.9e-324) * 100;
    if (!r)
        r = check<long double>(1e-4940L) * 1000;
    return r;
}
