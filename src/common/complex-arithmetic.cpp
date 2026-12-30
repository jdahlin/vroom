/* complex-arithmetic.cpp: complex-arithmetic.h */
#include "common/complex-arithmetic.h"

namespace common
{

/* the exponent of a finite `x`, zero's 0 */
int ComplexArithmetic::exponent_of(UInt128 x)
{
    int negative = 0, exponent = 0;
    UInt128 significand = 0;
    if (!softfloat_is_nonzero(x))
        return 0;
    softfloat_unpack(x, &negative, &exponent, &significand);
    softfloat_normalize(&exponent, &significand);
    return exponent - bias;
}

/* x * 2^by, rounded once: a power beyond binary128's own takes two steps,
   the first of which is exact or leaves nothing for the second */
UInt128 ComplexArithmetic::scaled(UInt128 x, int by)
{
    if (by < 1 - bias || by > bias) {
        x = times(x, power(by / 2));
        by -= by / 2;
    }
    return times(x, power(by));
}

ComplexArithmetic::Value ComplexArithmetic::product(Value x, Value y)
{
    UInt128 ac = times(x.real, y.real);
    UInt128 bd = times(x.imag, y.imag);
    UInt128 ad = times(x.real, y.imag);
    UInt128 bc = times(x.imag, y.real);
    Value made{.real = minus(ac, bd), .imag = plus(ad, bc)};
    if (!is_nan(made))
        return made;
    bool recovers = is_infinite(x) || is_infinite(y);
    if (is_infinite(x)) {
        x = boxed(x);
        y = without_nan(y);
    }
    if (is_infinite(y)) {
        y = boxed(y);
        x = without_nan(x);
    }
    if (!recovers && (is_infinite({.real = ac, .imag = bd}) ||
                      is_infinite({.real = ad, .imag = bc}))) {
        x = without_nan(x);
        y = without_nan(y);
        recovers = true;
    }
    if (!recovers)
        return made;
    return {.real = times(infinity,
                          minus(times(x.real, y.real), times(x.imag, y.imag))),
            .imag = times(infinity,
                          plus(times(x.real, y.imag), times(x.imag, y.real)))};
}

ComplexArithmetic::Value ComplexArithmetic::quotient(Value x, Value y)
{
    /* (the larger part of the divisor; of one NaN, the other) */
    UInt128 largest = y.real & ~sign;
    UInt128 other = y.imag & ~sign;
    if (softfloat_is_nan(largest) ||
        (!softfloat_is_nan(other) && other > largest))
        largest = other;
    bool finite = (largest & infinity) != infinity;
    int by = 0;
    if (finite) {
        by = -exponent_of(largest);
        y = {.real = scaled(y.real, by), .imag = scaled(y.imag, by)};
    }
    UInt128 divisor = plus(times(y.real, y.real), times(y.imag, y.imag));
    auto over = [&] {
        return Value{.real = plus(times(x.real, y.real), times(x.imag, y.imag)),
                     .imag =
                         minus(times(x.imag, y.real), times(x.real, y.imag))};
    };
    Value made = over();
    made.real = scaled(operate(FloatOperation::Divide, made.real, divisor), by);
    made.imag = scaled(operate(FloatOperation::Divide, made.imag, divisor), by);
    if (!is_nan(made))
        return made;
    if (divisor == 0 && !is_nan(x)) {
        UInt128 signed_infinity = infinity | (y.real & sign);
        return {.real = times(signed_infinity, x.real),
                .imag = times(signed_infinity, x.imag)};
    }
    UInt128 factor = 0;
    if (is_infinite(x) && is_finite(y)) {
        x = boxed(x);
        factor = infinity;
    } else if (softfloat_is_infinity(largest) && is_finite(x)) {
        y = boxed(y);
    } else {
        return made;
    }
    made = over();
    return {.real = times(factor, made.real), .imag = times(factor, made.imag)};
}

} // namespace common
