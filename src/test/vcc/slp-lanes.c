/* Straight code that slp puts into lanes, with arrays that are apart, the same, or one element
   apart: the results are those of the code as it is written. */
#include <stdio.h>

typedef unsigned u;

__attribute__((noinline)) void matrix(double *r, const double *a,
                                      const double *b)
{
    r[0] = a[0] * b[0] + a[1] * b[2];
    r[1] = a[0] * b[1] + a[1] * b[3];
    r[2] = a[2] * b[0] + a[3] * b[2];
    r[3] = a[2] * b[1] + a[3] * b[3];
}

__attribute__((noinline)) void butterfly(double *a, double *b)
{
    double re = a[0] + b[0], im = a[1] + b[1];
    double dre = a[0] - b[0], dim = a[1] - b[1];

    a[0] = re - dim;
    a[1] = im + dre;
    b[0] = re + dim;
    b[1] = im - dre;
}

__attribute__((noinline)) double sum(double s, const double *p, double k)
{
    s += (p[0] * k + p[1]) * p[0] - p[2];
    s += (p[1] * k + p[2]) * p[1] - p[3];
    s -= (p[2] * k + p[3]) * p[2] - p[4];
    s -= (p[3] * k + p[4]) * p[3] - p[5];
    return s;
}

__attribute__((noinline)) double quotients(double s, double x, double y,
                                           double w)
{
    return s - w / (x + w) - x / (y + w) - y / (x * y + w);
}

__attribute__((noinline)) double read_again(double *r, const double *p,
                                            double k)
{
    double x = p[0] * p[0] * k + p[1], y = p[1] * p[1] * k + p[2];

    r[0] = x;
    r[1] = y;
    return x - y * 3;
}

__attribute__((noinline)) void floats(float *r, const float *p, float k)
{
    r[3] = (p[3] * k - p[0]) / p[1];
    r[1] = (p[1] * k - p[0]) / p[3];
    r[0] = (p[0] * k - p[0]) / p[2];
    r[2] = (p[2] * k - p[0]) / p[0];
}

__attribute__((noinline)) void ints(u *r, const u *p, u k)
{
    r[0] = ((p[0] ^ k) + (p[0] << 7)) & 0xfffff;
    r[1] = ((p[1] ^ k) + (p[1] << 7)) & 0xffff;
    r[2] = ((p[2] ^ k) + (p[2] << 7)) & 0xfff;
    r[3] = ((p[3] ^ k) + (p[3] << 7)) & 0xff;
}

__attribute__((noinline)) void longs(unsigned long long *r, const unsigned long long *p,
                                     unsigned long long k, int i)
{
    r[i - 1] = ((p[i - 1] + k) ^ p[i - 1]) - 5;
    r[i] = ((p[i] + k) ^ p[i]) - 7;
}

int main(void)
{
    /* where the second array begins, from the first: the same, near, apart */
    static const int apart[] = {0, 1, 2, 3, 8};

    for (unsigned n = 0; n < sizeof apart / sizeof *apart; n++) {
        double d[16];
        float f[16];
        u w[16];
        unsigned long long l[16];

        for (int i = 0; i < 16; i++) {
            d[i] = i * 1.25 + 3;
            f[i] = (float)i * 0.5f + 2;
            w[i] = (u)i * 0x9e3779b9u;
            l[i] = (unsigned long long)i * 0x9e3779b97f4a7c15ul;
        }
        const int k = apart[n];
        printf("%a %a\n", sum(1, d + k, 0.75), quotients(2, d[k], d[1], d[2]));
        printf("%a\n", read_again(d + k, d, 1.5));
        matrix(d, d + k, d + 1);
        butterfly(d + k, d);
        butterfly(d, d + 8);
        floats(f + k, f, 3);
        ints(w + k, w, 0x1234567);
        longs(l + k, l, 99, 1);
        longs(l, l + k, 11, 3);
        for (int i = 0; i < 16; i++)
            printf("%a %a %x %llx\n", d[i], f[i], w[i], l[i]);
    }
    return 0;
}
