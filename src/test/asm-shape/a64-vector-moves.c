/* Constant vectors by one movi or fmov, and straight code alike in lanes (slp) with its shuffles: no
 * general register and no lane moved alone.  (The stores are .inst here where they have no name.)
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: flip: \t\.inst\t0x4f00064\w\n
 * NO-MATCH: flip: 0x4e040c
 * MATCH: twice: \t\.inst\t0x4f02640\w\n
 * MATCH: sums: \tldr\tq
 * MATCH: sums: \tstr\tq
 * NO-MATCH: sums: \t[ls]dr\td
 * MATCH: turned: \t\.inst\t0x6e0\w4\w\w\w\n
 * NO-MATCH: turned: \t[ls]tr\td
 * MATCH: accumulate: \t\.inst\t0x4e\w\wcc\w\w\n
 */
typedef float Floats __attribute__((vector_size(16)));

void flip(unsigned *restrict p, int n)
{
    for (int i = 0; i < n; i++)
        p[i] ^= 0x12;
}
void twice(float *restrict p, int n)
{
    for (int i = 0; i < n; i++)
        p[i] *= 2.0f;
}
void sums(double *restrict p, const double *q)
{
    double x = q[0] + 1, y = q[1] + 1;
    p[0] = x;
    p[1] = y;
}
/* the two halves change places: ext */
void turned(double *restrict p, const double *q)
{
    double x = q[1] * q[2], y = q[0] * q[3];
    p[0] = x;
    p[1] = y;
}
void accumulate(float *restrict p, const float *q, const float *r, int n)
{
    for (int i = 0; i < n; i++)
        p[i] += q[i] * r[i];
}
