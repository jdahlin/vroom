/* floor and its like, of numbers on each side of a half, zeros of both signs, numbers too large to have a fraction,
 * infinities and a NaN, in scalars and in a loop of lanes (arm64 rounds by an instruction), and as constants */
#include <math.h>
#include <string.h>

#define NOINLINE __attribute__((noinline))
#define COUNT 24

static const double numbers[COUNT] = {
    0.0, -0.0, 0.25, -0.25, 0.5, -0.5, 0.75, -0.75, 1.5, -1.5, 2.5, -2.5,
    3.5, -3.5, 1e6 + 0.5, -1e6 - 0.5, 0.49999999999999994, 4503599627370497.5, 9007199254740993.0, -1e300,
    INFINITY, -INFINITY, 7.0, -7.0};

static unsigned long long bits(double x)
{
    unsigned long long b;
    memcpy(&b, &x, 8);
    return b;
}

/* the same by integers */
static double slow(double x, int mode)
{
    if (!(fabs(x) < 4503599627370496.0))
        return x;
    double magnitude = fabs(x), whole = (double)(long long)magnitude, left = magnitude - whole;
    int negative = signbit(x) != 0, up = 0;
    if (mode == 0) up = left > 0 && negative;                                       /* floor */
    if (mode == 1) up = left > 0 && !negative;                                      /* ceil */
    if (mode == 3) up = left >= 0.5;                                                /* round */
    if (mode >= 4) up = left > 0.5 || (left == 0.5 && ((long long)magnitude & 1)); /* rint, nearbyint */
    whole += up;
    return negative ? -whole : whole;
}

#define TEST(number, name, type, function)                                                 \
    NOINLINE static type name##_one(type x) { return function(x); }                        \
    NOINLINE static void name##_all(type *to, const type *from, int n)                     \
    { for (int i = 0; i < n; i++) to[i] = function(from[i]); }                             \
    static int name##_wrong(void)                                                          \
    {                                                                                      \
        type from[COUNT], to[COUNT];                                                       \
        for (int i = 0; i < COUNT; i++) from[i] = (type)numbers[i];                        \
        name##_all(to, from, COUNT);                                                       \
        for (int i = 0; i < COUNT; i++) {                                                  \
            double want = (type)slow(from[i], number);                                     \
            if (bits(name##_one(from[i])) != bits(want) || bits(to[i]) != bits(want))      \
                return 1;                                                                  \
        }                                                                                  \
        return !isnan(name##_one((type)NAN));                                              \
    }
TEST(0, floor_d, double, floor) TEST(1, ceil_d, double, ceil) TEST(2, trunc_d, double, trunc)
TEST(3, round_d, double, round) TEST(4, rint_d, double, rint) TEST(5, near_d, double, nearbyint)
TEST(0, floor_f, float, floorf) TEST(1, ceil_f, float, ceilf) TEST(2, trunc_f, float, truncf)
TEST(3, round_f, float, roundf) TEST(4, rint_f, float, rintf) TEST(5, near_f, float, nearbyintf)

int main(void)
{
    if (floor_d_wrong() || floor_f_wrong()) return 1;
    if (ceil_d_wrong() || ceil_f_wrong()) return 2;
    if (trunc_d_wrong() || trunc_f_wrong()) return 3;
    if (round_d_wrong() || round_f_wrong()) return 4;
    if (rint_d_wrong() || rint_f_wrong()) return 5;
    if (near_d_wrong() || near_f_wrong()) return 6;
    if (floor(-2.5) != -3 || ceil(-2.5) != -2 || trunc(-2.5) != -2 || round(-2.5) != -3 || rint(-2.5) != -2 ||
        rintf(3.5f) != 4 || nearbyint(0.5) != 0 || !signbit(ceil(-0.5)))
        return 7;
    return 0;
}
