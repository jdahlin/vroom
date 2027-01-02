/* fmin and fmax are one instruction each (#2030).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: smaller: \t\.inst\t0x1e6\w7800\n
 * MATCH: larger: \t\.inst\t0x1e2\w6800\n
 * NO-MATCH: smaller: 0x1e\w{2}2
 * NO-MATCH: larger: 0x1e\w{2}2
 */
double smaller(double a, double b)
{
    return __builtin_fmin(a, b);
}
float larger(float a, float b)
{
    return __builtin_fmaxf(a, b);
}
