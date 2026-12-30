//% requires arch=aarch64
/* long double's helpers follow the rounding mode of FPCR and raise the exceptions of
   IEEE 754 in FPSR, as the instructions of the narrower types do. */
#include <fenv.h>
#include <float.h>
#include <string.h>

static int raised(int wanted)
{
    int found = fetestexcept(FE_ALL_EXCEPT);
    feclearexcept(FE_ALL_EXCEPT);
    return found == wanted;
}

int main(void)
{
    static const int modes[4] = {FE_TONEAREST, FE_UPWARD, FE_DOWNWARD, FE_TOWARDZERO};
    volatile long double one = 1, three = 3, tiny = LDBL_MIN, huge = LDBL_MAX, zero = 0;
    long double nearest = one / three;
    long double above = nearest + LDBL_EPSILON / 8;

    feclearexcept(FE_ALL_EXCEPT);
    for (int i = 0; i < 4; i++) {
        fesetround(modes[i]);
        volatile long double positive = one / three, negative = -one / three;
        /* (1/3 is 0.0101...01|01: nearest is below) */
        if (positive != (modes[i] == FE_UPWARD ? above : nearest) ||
            negative != (modes[i] == FE_DOWNWARD ? -above : -nearest))
            return 1 + i;
        volatile float narrow = (float)positive;
        float up = 0x1.555556p-2f, down = 0x1.555554p-2f;
        if (narrow != (modes[i] == FE_TONEAREST || modes[i] == FE_UPWARD ? up : down))
            return 11 + i;
        if (!raised(FE_INEXACT))
            return 21 + i;
        volatile long double sum = one - one;
        if (__builtin_signbit(sum) != (modes[i] == FE_DOWNWARD))
            return 31 + i;
        volatile long double large = huge * three;
        int infinite = modes[i] == FE_TONEAREST || modes[i] == FE_UPWARD;
        if (large != (infinite ? __builtin_infl() : huge) || !raised(FE_OVERFLOW | FE_INEXACT))
            return 41 + i;
    }
    fesetround(FE_TONEAREST);
    volatile long double result = tiny / three;
    if (!raised(FE_UNDERFLOW | FE_INEXACT))
        return 51;
    result = one / zero;
    if (result != __builtin_infl() || !raised(FE_DIVBYZERO))
        return 52;
    result = zero / zero;
    if (result == result || !raised(FE_INVALID))
        return 53;
    volatile int less = result < one; /* (a quiet NaN: ordered comparisons signal, == does not) */
    if (less || !raised(FE_INVALID))
        return 54;
    volatile int same = result == one;
    if (same || !raised(0))
        return 55;
    volatile int whole = (int)huge;
    (void)whole;
    if (!raised(FE_INVALID))
        return 56;
    result = one + three;
    return raised(0) && result == 4 ? 0 : 57;
}
