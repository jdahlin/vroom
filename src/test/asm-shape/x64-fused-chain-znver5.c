/* A sum that a loop carries is an addition on Zen 5, the product apart, and one fma elsewhere.
 *
 * Why: every round waits for the sum before it, through an fma's addend 4 cycles, through an
 * addition 2.  A chain through a factor stays an fma: 4 cycles for the 5 or 6 of the two.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mfma -mtune=znver5
 * MATCH: dot: \tvmulsd\t[^\n]*\n(?:[^\n]*\n)*?\tvaddsd\t
 * NO-MATCH: dot: \tvfm
 * MATCH: horner: \tvfmadd\d+sd\t
 */
double dot(const double *a, const double *b, long n)
{
	double s = 0;

	for (long i = 0; i < n; i++)
		s += a[i] * b[i];
	return s;
}
double horner(const double *p, long n, double x)
{
	double s = 0;

	for (long i = 0; i < n; i++)
		s = s * x + p[i];
	return s;
}
