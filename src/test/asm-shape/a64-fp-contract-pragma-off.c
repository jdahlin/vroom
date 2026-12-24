/* #pragma STDC FP_CONTRACT ON where -ffp-contract=off is the default: a product and a sum are
 * fused where ON holds for the whole body, and not outside the pragma's block.
 *
 * (0x1f410800 is fmadd d0, d0, d1, d2; 0x1e610800 and 0x1e622800 are fmul and fadd.)
 *
 * Why: ON in one block fused the whole function, whose author asked for two roundings.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -ffp-contract=off
 * MATCH: whole_body: \.inst\t0x1f410800
 * NO-MATCH: outside_the_block: \.inst\t0x1f410800
 * MATCH: outside_the_block: \.inst\t0x1e610800\n\t\.inst\t0x1e622800
 */
double whole_body(double a, double b, double c)
{
#pragma STDC FP_CONTRACT ON
    {
        return a * b + c;
    }
}
double outside_the_block(double a, double b, double c, double *p)
{
    {
#pragma STDC FP_CONTRACT ON
        *p = c;
    }
    return a * b + c;
}
