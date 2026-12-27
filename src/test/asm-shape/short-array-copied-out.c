/* A local array of 16 doubles, computed element by element and copied out by a loop, is no array:
 * the loop is unrolled and each element is stored where it goes (vir/pass/unroll.cpp:
 * UNROLL_SMALL_SLOT).
 *
 * Why: the loop became a call of memcpy, whose wide loads waited for the narrow stores just in
 * front of them, a third of the time of llvm-test-suite's matmul_f64_4x4.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * WITHOUT: rows: call
 */
void rows(double *out, const double *a, const double *b)
{
    double r[16];
    r[0] = a[0] * b[0] + a[1] * b[4];
    r[1] = a[0] * b[1] + a[1] * b[5];
    r[2] = a[0] * b[2] + a[1] * b[6];
    r[3] = a[0] * b[3] + a[1] * b[7];
    r[4] = a[4] * b[0] + a[5] * b[4];
    r[5] = a[4] * b[1] + a[5] * b[5];
    r[6] = a[4] * b[2] + a[5] * b[6];
    r[7] = a[4] * b[3] + a[5] * b[7];
    r[8] = a[8] * b[0] + a[9] * b[4];
    r[9] = a[8] * b[1] + a[9] * b[5];
    r[10] = a[8] * b[2] + a[9] * b[6];
    r[11] = a[8] * b[3] + a[9] * b[7];
    r[12] = a[12] * b[0] + a[13] * b[4];
    r[13] = a[12] * b[1] + a[13] * b[5];
    r[14] = a[12] * b[2] + a[13] * b[6];
    r[15] = a[12] * b[3] + a[13] * b[7];
    for (int n = 0; n < 16; n++)
        out[n] = r[n];
}
