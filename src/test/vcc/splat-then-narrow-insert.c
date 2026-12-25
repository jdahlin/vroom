/* 8 bytes in both halves of a vector, of which the next instruction writes one lane: an 8-byte
   lane is the whole upper half, a 4-byte one leaves the upper half to the splat.  Each function
   returns the bits, which main compares. */
#ifndef LANES_TARGET
#define LANES_TARGET
#endif

typedef float F __attribute__((vector_size(16)));
typedef double D __attribute__((vector_size(16)));
typedef int I __attribute__((vector_size(16)));
typedef unsigned U __attribute__((vector_size(16)));
typedef long long L __attribute__((vector_size(16)));

#define TEST LANES_TARGET __attribute__((noinline)) static

TEST F loaded(const double *p, float x)
{
    F v = (F)(D){*p, *p};
    v[1] = x;
    return v;
}
TEST F passed(double d, float x)
{
    F v = (F)(D){d, d};
    v[1] = x;
    return v;
}
TEST I integers(long long n, int x)
{
    I v = (I)(L){n, n};
    v[1] = x;
    return v;
}
TEST I integers_zero(long long n)
{
    I v = (I)(L){n, n};
    v[1] = 0;
    return v;
}
TEST F first(double d, float x)
{
    F v = (F)(D){d, d};
    v[0] = x;
    return v;
}
TEST F third(double d, float x)
{
    F v = (F)(D){d, d};
    v[2] = x;
    return v;
}
/* the insert is of the upper half: the splat's is not read */
TEST D upper(double d, double x)
{
    D v = {d, d};
    v[1] = x;
    return v;
}
TEST L upper_integer(long long n, long long x)
{
    L v = {n, n};
    v[1] = x;
    return v;
}
/* a 4-byte splat, then 8 bytes over its upper half */
TEST D upper_of_four(float f, double x)
{
    D v = (D)(F){f, f, f, f};
    v[1] = x;
    return v;
}
/* the low 8 bytes alone, of integers with a float among them */
TEST double low_half(int n, float x)
{
    F v = (F)(I){n, n, n, n};
    v[1] = x;
    return ((D)v)[0];
}

static int is(U v, unsigned a, unsigned b, unsigned c, unsigned d)
{
    return v[0] == a && v[1] == b && v[2] == c && v[3] == d;
}

int main(void)
{
    const double d = 1.1; /* 3ff19999 9999999a */
    const long long n = 0x1111111122222222;

    if (!is((U)loaded(&d, 9), 0x9999999a, 0x41100000, 0x9999999a, 0x3ff19999))
        return 1;
    if (!is((U)passed(d, 9), 0x9999999a, 0x41100000, 0x9999999a, 0x3ff19999))
        return 2;
    if (!is((U)integers(n, 7), 0x22222222, 7, 0x22222222, 0x11111111))
        return 3;
    if (!is((U)integers_zero(n), 0x22222222, 0, 0x22222222, 0x11111111))
        return 4;
    if (!is((U)first(d, 9), 0x41100000, 0x3ff19999, 0x9999999a, 0x3ff19999))
        return 5;
    if (!is((U)third(d, 9), 0x9999999a, 0x3ff19999, 0x41100000, 0x3ff19999))
        return 6;
    if (!is((U)upper(d, 2), 0x9999999a, 0x3ff19999, 0, 0x40000000))
        return 7;
    if (!is((U)upper_integer(n, 5), 0x22222222, 0x11111111, 5, 0))
        return 8;
    if (!is((U)upper_of_four(9, 2), 0x41100000, 0x41100000, 0, 0x40000000))
        return 9;
    if (!is((U)(D){low_half(3, 9), 0}, 3, 0x41100000, 0, 0))
        return 10;
    return 0;
}
