/* #2251: C++ computes a product and a sum of one expression with one rounding, as C and clang: not of
 * two statements, and as the FP_CONTRACT pragma says, to the end of its block.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mfma
 * MATCH: sum: \tvfmadd\d+sd\t
 * MATCH: difference: \tvfmsub\d+sd\t
 * MATCH: subtracted: \tvfnmadd\d+sd\t
 * MATCH: assigned: \tvfmadd\d+sd\t
 * NO-MATCH: statements: \tvfmadd
 * NO-MATCH: off: \tvfmadd
 * NO-MATCH: after_the_block: \tvfmadd
 * MATCH: after_the_block: \tvfmsub\d+sd\t
 */
extern "C" {
double sum(double a, double b, double c) { return a * b + c; }
double difference(double a, double b, double c) { return a * b - c; }
double subtracted(double a, double b, double c) { return c - (a * b); }
double assigned(double a, double b, double c)
{
    c += a * b;
    return c;
}
double statements(double a, double b, double c)
{
    double product = a * b;
    return product + c;
}
double off(double a, double b, double c)
{
#pragma STDC FP_CONTRACT OFF
    return a * b + c;
}
double after_the_block(double a, double b, double c, double *p)
{
    {
#pragma STDC FP_CONTRACT OFF
        *p = a * b + c;
    }
    return a * b - c;
}
}
