/*
 * Products and quotients of complex constants, for the C and C++ evaluators
 * (over constant-arithmetic.h).
 */
#ifndef VCC_COMMON_COMPLEX_ARITHMETIC_H
#define VCC_COMMON_COMPLEX_ARITHMETIC_H

#include "common/constant-arithmetic.h"
#include "common/int128.h"
#include "common/softfloat.h"

namespace common
{

/* the parts of a product or a quotient in the format of their type, held as
   binary128: Annex G of C, as clang folds it.  No NaN or infinity on the way
   is an error */
class ComplexArithmetic
{
  public:
    struct Value {
        UInt128 real;
        UInt128 imag;
    };
    explicit ComplexArithmetic(FloatFormat format) : format(format)
    {
    }
    /* whether each operation is one of this format */
    bool folded = true;
    Value product(Value x, Value y);
    Value quotient(Value x, Value y);
    /* ... by a real value, each part's */
    Value each(FloatOperation op, Value x, UInt128 y)
    {
        return {.real = operate(op, x.real, y), .imag = operate(op, x.imag, y)};
    }

  private:
    FloatFormat format;
    static constexpr UInt128 sign = UInt128{1} << 127;
    static constexpr UInt128 infinity = UInt128{0x7fff} << 112;
    static constexpr int bias = 16383;

    UInt128 operate(FloatOperation op, UInt128 x, UInt128 y)
    {
        FloatResult result =
            float_operate(op, format, FloatRounding::NearestEven, x, y);
        folded = folded && result.folded;
        return result.value;
    }
    UInt128 times(UInt128 x, UInt128 y)
    {
        return operate(FloatOperation::Multiply, x, y);
    }
    UInt128 plus(UInt128 x, UInt128 y)
    {
        return operate(FloatOperation::Add, x, y);
    }
    UInt128 minus(UInt128 x, UInt128 y)
    {
        return operate(FloatOperation::Subtract, x, y);
    }
    static bool is_infinite(Value x)
    {
        return softfloat_is_infinity(x.real) || softfloat_is_infinity(x.imag);
    }
    static bool is_finite(Value x)
    {
        return (x.real & infinity) != infinity &&
               (x.imag & infinity) != infinity;
    }
    static bool is_nan(Value x)
    {
        return softfloat_is_nan(x.real) && softfloat_is_nan(x.imag);
    }
    /* an infinity as 1, any other value as 0, of its sign */
    static UInt128 boxed(UInt128 x)
    {
        if (softfloat_is_infinity(x))
            return (x & sign) | power(0);
        return x & sign;
    }
    static Value boxed(Value x)
    {
        return {.real = boxed(x.real), .imag = boxed(x.imag)};
    }
    static UInt128 without_nan(UInt128 x)
    {
        if (softfloat_is_nan(x))
            return x & sign;
        return x;
    }
    static Value without_nan(Value x)
    {
        return {.real = without_nan(x.real), .imag = without_nan(x.imag)};
    }
    static UInt128 power(int exponent)
    {
        return static_cast<UInt128>(exponent + bias) << 112;
    }
    static int exponent_of(UInt128 x);
    UInt128 scaled(UInt128 x, int by);
};

} // namespace common
#endif
