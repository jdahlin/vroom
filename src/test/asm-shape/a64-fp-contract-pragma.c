/* #pragma STDC FP_CONTRACT OFF: a product and a sum are two operations, to the end of the
 * block or the file; ON fuses them even where -ffp-contract=off does not.
 *
 * (0x1f410800 is fmadd d0, d0, d1, d2; 0x1e610800 and 0x1e622800 are fmul and fadd.)
 *
 * Why: C ignored the pragma, and the sum was rounded once where the program asks for twice.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: fused: \.inst\t0x1f410800
 * NO-MATCH: apart: \.inst\t0x1f410800
 * MATCH: apart: \.inst\t0x1e610800\n\t\.inst\t0x1e622800
 * NO-MATCH: apart_in_file: \.inst\t0x1f410800
 * MATCH: fused_again: \.inst\t0x1f410800
 */
double fused(double a, double b, double c)
{
    return a * b + c;
}
double apart(double a, double b, double c)
{
#pragma STDC FP_CONTRACT OFF
    return a * b + c;
}
#pragma STDC FP_CONTRACT OFF
double apart_in_file(double a, double b, double c)
{
    return a * b + c;
}
#pragma STDC FP_CONTRACT ON
double fused_again(double a, double b, double c)
{
    return a * b + c;
}
