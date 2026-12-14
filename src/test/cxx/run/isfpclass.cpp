// [ext:clang_builtin_functions] __builtin_isfpclass of a float and a double:
// each class bit of the mask (1 signaling NaN, 2 quiet NaN, 4 -inf, 8 -normal,
// 16 -subnormal, 32 -zero, 64 +zero, 128 +subnormal, 256 +normal, 512 +inf)
// tested alone against a value of every class.
template <class T, class Bits> static int check(T snan, T qnan, T ninf, T nnorm,
                                                  T nsub, T nzero, T pzero,
                                                  T psub, T pnorm, T pinf)
{
    volatile T v[10] = {snan, qnan, ninf, nnorm, nsub, nzero, pzero, psub,
                        pnorm, pinf};
    for (int value = 0; value < 10; value++)
        for (int bit = 0; bit < 10; bit++) {
            int expected = value == bit;
            int got = 0;
            T x = v[value];
            switch (bit) {
            case 0: got = __builtin_isfpclass(x, 1); break;
            case 1: got = __builtin_isfpclass(x, 2); break;
            case 2: got = __builtin_isfpclass(x, 4); break;
            case 3: got = __builtin_isfpclass(x, 8); break;
            case 4: got = __builtin_isfpclass(x, 16); break;
            case 5: got = __builtin_isfpclass(x, 32); break;
            case 6: got = __builtin_isfpclass(x, 64); break;
            case 7: got = __builtin_isfpclass(x, 128); break;
            case 8: got = __builtin_isfpclass(x, 256); break;
            case 9: got = __builtin_isfpclass(x, 512); break;
            }
            if (got != expected)
                return 1 + value * 10 + bit;
        }
    T any = v[9];
    if (!__builtin_isfpclass(any, 0x3ff) || __builtin_isfpclass(any, 0))
        return 200;
    return 0;
}

int main()
{
    float fs = __builtin_nansf(""), fq = __builtin_nanf("");
    double ds = __builtin_nans(""), dq = __builtin_nan("");
    int r = check<float, unsigned>(fs, fq, -__builtin_inff(), -1.5f, -1e-40f,
                                   -0.0f, 0.0f, 1e-40f, 1.5f, __builtin_inff());
    if (r)
        return r;
    r = check<double, unsigned long>(ds, dq, -__builtin_inf(), -1.5, -1e-310,
                                     -0.0, 0.0, 1e-310, 1.5, __builtin_inf());
    if (r)
        return 100 + r;
    return 0;
}
