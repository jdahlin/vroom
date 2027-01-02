/* A float that fmov can write is one instruction, and 0 is made without a general register.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: two: 0x1e601001|fmov\td1, #2
 * MATCH: minus: 0x1e2f1002|fmov\ts2, #1.5
 * MATCH: zero: 0x6f00e400|movi\tv0\.2d, #0
 * NO-MATCH: two: \tmov
 * NO-MATCH: minus: \tmov
 * MATCH: tenth: \tmovk\tx16
 */
double two(double x)
{
    return x + 2.0;
}

float minus(float x)
{
    return x * -1.5f + x * x;
}

double zero(void)
{
    return 0;
}

double tenth(double x)
{
    return x + 0.1;
}
