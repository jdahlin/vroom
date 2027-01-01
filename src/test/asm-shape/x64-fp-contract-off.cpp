/* #2251: -ffp-contract=off in C++, and a pragma that turns it on.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -mfma -ffp-contract=off
 * NO-MATCH: sum: \tvfmadd
 * MATCH: on: \tvfmadd\d+sd\t
 */
extern "C" {
double sum(double a, double b, double c) { return a * b + c; }
double on(double a, double b, double c)
{
#pragma STDC FP_CONTRACT ON
    return a * b + c;
}
}
