/* The selects of two compared floats (maxss and minss) give C's results for NaNs, equal values and
   zeros of both signs, in either operand order: the second operand when the operands are
   unordered or equal. */
int printf(const char *, ...);

__attribute__((noinline)) static float gt(float a, float b) { return a > b ? a : b; }
__attribute__((noinline)) static float lt(float a, float b) { return a < b ? a : b; }
__attribute__((noinline)) static float gt_rev(float a, float b) { return a > b ? b : a; }
__attribute__((noinline)) static float lt_rev(float a, float b) { return a < b ? b : a; }
__attribute__((noinline)) static double dgt(double a, double b) { return a > b ? a : b; }
__attribute__((noinline)) static double dlt_rev(double a, double b) { return a < b ? b : a; }

static int same(float x, float y)
{
    return __builtin_memcmp(&x, &y, sizeof x) == 0;
}

static int dsame(double x, double y)
{
    return __builtin_memcmp(&x, &y, sizeof x) == 0;
}

int main(void)
{
    volatile float nan = __builtin_nanf("");
    volatile float pz = 0.0f, nz = -0.0f, one = 1.0f, two = 2.0f;
    volatile double dpz = 0.0, dnz = -0.0, dnan = __builtin_nan("");
    int bad = 0;

    bad += !same(gt(one, two), 2.0f) || !same(gt(two, one), 2.0f);
    bad += !same(lt(one, two), 1.0f) || !same(lt(two, one), 1.0f);
    bad += !same(gt_rev(one, two), 1.0f) || !same(gt_rev(two, one), 1.0f);
    bad += !same(lt_rev(one, two), 2.0f) || !same(lt_rev(two, one), 2.0f);
    /* unordered: the select's false value, whichever operand it is */
    bad += !same(gt(nan, one), 1.0f) || __builtin_isnan(gt(one, nan)) == 0;
    bad += !same(lt(one, nan), nan) && !__builtin_isnan(lt(one, nan));
    bad += !same(gt_rev(nan, one), nan) && !__builtin_isnan(gt_rev(nan, one));
    bad += !same(lt_rev(nan, one), nan) && !__builtin_isnan(lt_rev(nan, one));
    /* equal: the select's false value (the sign of a zero tells which) */
    bad += !same(gt(pz, nz), -0.0f) || !same(gt(nz, pz), 0.0f);
    bad += !same(lt(pz, nz), -0.0f) || !same(lt(nz, pz), 0.0f);
    bad += !same(gt_rev(pz, nz), 0.0f) || !same(gt_rev(nz, pz), -0.0f);
    bad += !dsame(dgt(dpz, dnz), -0.0) || !dsame(dgt(dnz, dpz), 0.0);
    bad += !dsame(dlt_rev(dpz, dnz), 0.0) || !dsame(dlt_rev(dnz, dpz), -0.0);
    bad += __builtin_isnan(dgt(dnan, 1.0)) || !__builtin_isnan(dgt(1.0, dnan));
    printf("%d\n", bad);
    return bad != 0;
}
