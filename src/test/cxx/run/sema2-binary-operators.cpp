/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [expr.mul] to [expr.or] and [expr.unary.op]/7-/10 at run time,
   on parameters so that nothing folds: each term counts a result that
   differs from the one the standard gives; the exit status is the count
   (0), then the usual arithmetic conversions ([expr.arith.conv]) of
   mixed operands. */
int differs(long long got, long long want)
{
    return got != want;
}
int run(int a, int b, unsigned u, long long l, unsigned char c, short s,
        bool t)
{
    return            differs(a * b, -42) +
           differs(a / b, -1) +
           differs(a % b, -1) +
           differs(a + b, -1) +
           differs(a - b, -13) +
           differs(b << 3, 48) +
           differs(a >> 1, -4) +
           differs(u >> 1, 2147483647) +
           differs(a < b, 1) +
           differs(a > b, 0) +
           differs(a <= b, 1) +
           differs(b >= a, 1) +
           differs(a == b, 0) +
           differs(a != b, 1) +
           differs((a & 0xff), 249) +
           differs((a ^ b), -1) +
           differs((a | b), -1) +
    /* -7 converted to unsigned is 4294967289 */
           differs(a < u, 1) +
           differs(a + u, 4294967287u) +
    /* unsigned int to long long: the signed type holds every value */
           differs(l - u, -4294967293LL) +
    /* unsigned char and short promote to int */
           differs(c * s, -76500) +
           differs(c << 24, -16777216) +
           differs(t + t, 2) +
           differs(-a, 7) +
           differs(+c, 255) +
           differs(~b, -7) +
           differs(!a, 0) +
           differs(!t, 0) +
           differs(-u, 2) +
           differs('a' + 1, 98) +
           differs((a + b) * (a - b), 13);
}
int discarded(int a)
{
    a + 1;
    -a;
    return a;
}
int main()
{
    return run(-7, 6, 4294967294u, 1, 255, -300, true) + discarded(0);
}
