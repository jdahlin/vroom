/* Loops that count in floating point from a constant to a constant are unrolled (vir/pass/unroll.cpp:
 * float_trips): the rounds must be the ones the processor counts, where the steps are not exact
 * and in single precision too, and a bound that a NaN never reaches is left alone. */
static int tenths(void)
{
    int n = 0;
    for (double x = 0.0; x < 1.0; x += 0.1) /* 11 rounds: ten tenths are below 1 */
        n++;
    return n;
}
static int float_tenths(void)
{
    int n = 0;
    for (float x = 0.0f; x < 1.0f; x += 0.1f) /* 10: ten of them are above 1 */
        n++;
    return n;
}
static int at_end(void)
{
    int n = 0;
    double x = 5.0;
    do {
        n += (int)x;
        x -= 1.5;
    } while (x >= 0.0);
    return n;
}
static int down(void)
{
    int n = 0;
    for (double x = 3.0; x != 0.0; x = x + -1.0)
        n = n * 10 + (int)x;
    return n;
}
static int compared(void)
{
    double nan = __builtin_nan("");
    return (nan < 1.0) + 2 * (nan != nan) + 4 * !(nan >= 1.0) +
           8 * (0.0 == -0.0);
}
int main(void)
{
    if (tenths() != 11 || float_tenths() != 10 || at_end() != 10 ||
        down() != 321 || compared() != 14)
        return 1;
    return 0;
}
