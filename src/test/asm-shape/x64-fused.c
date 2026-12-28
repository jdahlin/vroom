/* With FMA a product and a sum of one expression are one instruction, in each form that takes an
 * operand's own register or a factor from memory; without it, and with contraction off, two.
 *
 * Why: v++ fused on arm64 alone.  A chain through a factor (Horner's rule) waits 4 cycles a round
 * on Zen 5 and waited about 6 for the product and the sum.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mfma
 * MATCH: sum: \tvfmadd\d+sd\t
 * MATCH: difference: \tvfmsub\d+sd\t
 * MATCH: from_other: \tvfnmadd\d+sd\t
 * MATCH: negated: \tvfnmsub\d+sd\t
 * MATCH: loaded: \tvfmadd\d+ss\t[^\n%]*\(%rdi\)
 * MATCH: horner: \tvfmadd\d+sd\t
 * MATCH: lanes: \tvfmadd\d+ps\t
 * NO-MATCH: apart: \tvfm
 * NO-MATCH: other_cpu: \tv
 */
double sum(double a, double b, double c)
{
	return a * b + c;
}
double difference(double a, double b, double c)
{
	return a * b - c;
}
double from_other(double a, double b, double c)
{
	return c - a * b;
}
double negated(double a, double b, double c)
{
	return -(a * b) - c;
}
float loaded(const float *p, float b, float c)
{
	return *p * b + c;
}
double horner(const double *p, int n, double x)
{
	double s = 0;

	for (int i = 0; i < n; i++)
		s = s * x + p[i];
	return s;
}
void lanes(float *restrict to, const float *restrict a, const float *restrict b, long n)
{
	for (long i = 0; i < n; i++)
		to[i] += a[i] * b[i];
}
double apart(double a, double b, double c)
{
	double product = a * b;
	return product + c;
}
__attribute__((target("no-fma,no-avx"))) double other_cpu(double a, double b, double c)
{
	return a * b + c;
}
