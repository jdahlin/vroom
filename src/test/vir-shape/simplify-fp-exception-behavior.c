// -ffp-exception-behavior=strict: a quotient is not used again past a call, which may read the exceptions that were
// raised or change the rounding mode; without the option the two are one.
// ROW: none
// STAGE: simplify
// FLAGS: -ffp-exception-behavior=strict
// COUNT: again: = fdiv : 2
void other(void);
double again(double x, double y)
{
    double a = x / y;
    other();
    return a + x / y;
}
