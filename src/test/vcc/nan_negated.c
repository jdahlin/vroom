/* The sign of a widened NaN: -fabs(NAN) as CPython's float("-nan") has it.  The negation was moved in front of the
   conversion, where WebAssembly's f64.promote_f32 may drop the sign. */
double fabs(double);
double copysign(double, double);

static int is_negative(double value)
{
    return copysign(1.0, value) < 0;
}
__attribute__((noinline)) static double parse(int negate)
{
    if (negate)
        return -fabs(__builtin_nanf(""));
    return fabs(__builtin_nanf(""));
}
__attribute__((noinline)) static double negated(float value)
{
    return -(double)value;
}

int main(void)
{
    if (!is_negative(parse(1)) || is_negative(parse(0)))
        return 1;
    if (!is_negative(negated(__builtin_nanf(""))))
        return 2;
    if (!is_negative((double)-__builtin_nanf("")))
        return 3;
    return 0;
}
