/* A function without calls that needs d8-d15 as well: they are saved and restored from sp, without a
   frame pointer, in front of a jump to another function too, and the caller's values in them are whole. */
#include <stdio.h>

static __attribute__((noinline)) void last(double *p, const double *q)
{
    p[0] += q[1];
}

static __attribute__((noinline)) void many(double *restrict p, const double *restrict q)
{
    double v0 = q[0] + q[3];
    double v1 = q[1] + q[10];
    double v2 = q[2] + q[17];
    double v3 = q[3] + q[24];
    double v4 = q[4] + q[1];
    double v5 = q[5] + q[8];
    double v6 = q[6] + q[15];
    double v7 = q[7] + q[22];
    double v8 = q[8] + q[29];
    double v9 = q[9] + q[6];
    double v10 = q[10] + q[13];
    double v11 = q[11] + q[20];
    double v12 = q[12] + q[27];
    double v13 = q[13] + q[4];
    double v14 = q[14] + q[11];
    double v15 = q[15] + q[18];
    double v16 = q[16] + q[25];
    double v17 = q[17] + q[2];
    double v18 = q[18] + q[9];
    double v19 = q[19] + q[16];
    double v20 = q[20] + q[23];
    double v21 = q[21] + q[0];
    double v22 = q[22] + q[7];
    double v23 = q[23] + q[14];
    double v24 = q[24] + q[21];
    double v25 = q[25] + q[28];
    double v26 = q[26] + q[5];
    double v27 = q[27] + q[12];
    double v28 = q[28] + q[19];
    double v29 = q[29] + q[26];
    p[0] = v0 * v5 - v1;
    p[1] = v1 * v16 - v14;
    p[2] = v2 * v27 - v27;
    p[3] = v3 * v8 - v10;
    p[4] = v4 * v19 - v23;
    p[5] = v5 * v0 - v6;
    p[6] = v6 * v11 - v19;
    p[7] = v7 * v22 - v2;
    p[8] = v8 * v3 - v15;
    p[9] = v9 * v14 - v28;
    p[10] = v10 * v25 - v11;
    p[11] = v11 * v6 - v24;
    p[12] = v12 * v17 - v7;
    p[13] = v13 * v28 - v20;
    p[14] = v14 * v9 - v3;
    p[15] = v15 * v20 - v16;
    p[16] = v16 * v1 - v29;
    p[17] = v17 * v12 - v12;
    p[18] = v18 * v23 - v25;
    p[19] = v19 * v4 - v8;
    p[20] = v20 * v15 - v21;
    p[21] = v21 * v26 - v4;
    p[22] = v22 * v7 - v17;
    p[23] = v23 * v18 - v0;
    p[24] = v24 * v29 - v13;
    p[25] = v25 * v10 - v26;
    p[26] = v26 * v21 - v9;
    p[27] = v27 * v2 - v22;
    p[28] = v28 * v13 - v5;
    p[29] = v29 * v24 - v18;
    last(p, q);
}

static __attribute__((noinline)) double kept(double *p, const double *q, double a, double b, double c, double d)
{
    double e = a * b, f = c * d, g = a - d, h = b - c;
    many(p, q);
    return e + f * 2 + g * 3 + h * 4 + a;
}

int main(void)
{
    double q[30], p[30], sum = 0;
    for (int i = 0; i < 30; i++)
        q[i] = i + 1;
    double r = kept(p, q, 2, 3, 5, 7);
    for (int i = 0; i < 30; i++)
        sum += p[i] * (i + 1);
    printf("%g %.0f\n", r, sum);
    return 0;
}
