/* Products and sums that -mfma makes one operation are computed in lanes all the same, and the sum
 * that the loop carries beside them is an addition again on Zen 5.
 *
 * Why: the products are fused before slp runs and fused-chains takes the chain apart after it, so
 * each has to know the other's: matmul_f64_4x4 at -march=znver5 took twice as long without lanes.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mfma -mtune=znver5
 * MATCH: rows: \tvfmadd\d+pd\t
 * NO-MATCH: rows: \tvfmadd\d+sd\t
 * MATCH: rows: \tvaddsd\t
 */
double rows(double *p, const double *a, const double *b, long n)
{
	double s = 0;

	for (long i = 0; i < n; i++) {
		double x = a[0] * b[0] + a[2] * b[2] + a[4] * b[4];
		double y = a[1] * b[1] + a[3] * b[3] + a[5] * b[5];

		s += a[6] * b[6];
		p[0] = x;
		p[1] = y;
		p += 2, a += 7, b += 7;
	}
	return s;
}
