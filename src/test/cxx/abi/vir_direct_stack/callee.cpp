/* abi-vflags: -fvir-cxx=only */
#include "shared.h"

long longs(long a, long b, long c, long d, long e, long f, long g, long h,
           long i, long j, long k)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h +
           9 * i + 10 * j + 11 * k;
}

double doubles(double a, double b, double c, double d, double e, double f,
               double g, double h, double i, double j)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h +
           9 * i + 10 * j;
}

long narrow(int a, int b, int c, int d, int e, int f, int g, int h, char i,
            bool j, short k, int l, unsigned char m)
{
    return a + b + c + d + e + f + g + h + 1000 * i + 100000 * j +
           10000000L * k + 1000000000L * l + 100000000000L * m;
}

double mixed(long a, double b, long c, double d, long e, double f, long g,
             double h, long i, double j, long k, double l, long m, double n,
             long o, double p, float q, long r, float s, double t)
{
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + 100 * o +
           1000 * p + 10000 * q + 100000 * r + 1000000 * s + 10000000 * t;
}
