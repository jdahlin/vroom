/* vectors of four rows side by side, stores of 2 bytes that are apart, and products added to sums */
#include <stdio.h>
#define N __attribute__((noinline))

N void columns(int *restrict o, const int *restrict m, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = m[i * 8] * 3 + m[i * 8 + 1] * 5 - m[i * 8 + 2] * m[i * 8 + 3];
}
/* (the group does not begin where the row does, and a field is missing) */
N void columns_within(int *restrict o, const int *restrict m, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = m[i * 7 + 2] * 3 + m[i * 7 + 3] * 5 - m[i * 7 + 4] * m[i * 7 + 5] + m[i * 7 + 6];
}
N void floats(float *restrict o, const float *restrict m, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = m[i * 5] * 2 + m[i * 5 + 1] * 3 - m[i * 5 + 2] * m[i * 5 + 3];
}
N void rows_stored(int *restrict o, const int *restrict a, int n)
{
    for (int i = 0; i < n; i++) {
        int x = a[i] * 3;
        o[i * 6] = x + 1, o[i * 6 + 1] = x ^ 2, o[i * 6 + 2] = x - 3, o[i * 6 + 3] = x * x;
    }
}
#define APART(name, step) \
    N void name(short *restrict o, const int *restrict a, const int *restrict b, int n) \
    { \
        for (int i = 0; i < n; i++) \
            o[i * (step)] = (short)((a[i] * b[i] + a[i] * 3 - b[i]) >> 3); \
    }
APART(apart1, 1)
APART(apart2, 2) /* (a lane apart: what is between stays) */
APART(apart4, 4)
APART(apart8, 8)
APART(back2, -2)
APART(back4, -4)
/* four of them side by side are no record of whole lanes */
N void four(short *restrict o, const int *restrict a, int n)
{
    for (int i = 0; i < n; i++) {
        int t = a[i] * a[i] + a[i] * 7;
        o[i * 8] = t, o[i * 8 + 2] = t >> 2, o[i * 8 + 4] = t >> 4, o[i * 8 + 6] = t * 7;
    }
}
N int less(const int *restrict a, int *restrict o, int n)
{
    int sum = 0;
    for (int i = 0; i < n; i++) {
        o[i] = a[i + 1] - a[i] * a[i + 2];
        sum += a[i] * a[i + 3];
    }
    return sum;
}

static int m[400], o[400];
static float f[400], g[400];
static short s[400];
static unsigned h;
static void note(void)
{
    for (int i = 0; i < 400; i++) {
        h = h * 31 + (unsigned)o[i], h = h * 31 + (unsigned short)s[i], h = h * 31 + (unsigned)(int)g[i];
        o[i] = i * 13, s[i] = (short)(i * 31);
    }
}
int main(void)
{
    static void (*const apart[])(short *restrict, const int *restrict, const int *restrict, int) = {
        apart1, apart2, apart4, apart8, back2, back4};
    for (int i = 0; i < 400; i++)
        m[i] = i * 79 % 211 - 100, f[i] = (float)m[i];
    for (int n = 0; n < 40; n++) {
        columns(o, m, n), note();
        columns_within(o, m, n), note();
        floats(g, f, n), note();
        rows_stored(o, m, n), note();
        for (int k = 0; k < 6; k++)
            apart[k](s + (k < 4 ? 20 : 300), m, m + 50, n), note();
        four(s, m, n), note();
        h += (unsigned)less(m, o, n), note();
    }
    printf("%u\n", h);
    return 0;
}
