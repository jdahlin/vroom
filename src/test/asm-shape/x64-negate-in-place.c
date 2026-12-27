/* -x and __builtin_fabs(x) flip or clear the sign in the xmm register, with the mask in memory.
 *
 * Why: from -O1 the mask was made in an integer register and moved over (three instructions and a
 * register crossing each time), Misc/flops-2 and Misc/whetstone.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1 -O2
 * TEXT: negate: xorps\t\.LCP\w+\(%rip\), %xmm0
 * TEXT: absolute: andps\t\.LCP\w+\(%rip\), %xmm0
 * NO-TEXT: negate: movabsq
 * NO-TEXT: absolute: movabsq
 */
double negate(double x)
{
    return -x;
}
double absolute(double x)
{
    return __builtin_fabs(x);
}
