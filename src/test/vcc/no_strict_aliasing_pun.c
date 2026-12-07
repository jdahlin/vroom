/* vcc-flags: -fno-strict-aliasing */
/* -fno-strict-aliasing: type punning through pointer casts works.  Each function
   reads a location as one type, writes it as another through a cast pointer in a
   loop or between two loads, and needs the second read to see the write.  Under
   -fstrict-aliasing (strict_aliasing.c) the compiler may assume it does not; here
   every alias tag is 0, so neither the load forwarding nor hoist-loop-loads
   (src/vir/pass/hoist-loop-loads.cpp) may move or drop a load. */
#include <stdio.h>

__attribute__((noinline)) unsigned pun_between(unsigned *p, float *q)
{
    unsigned a = *p;
    *q = 2.0f;
    return a + *p;
}

__attribute__((noinline)) unsigned pun_loop(unsigned *p, unsigned short *h,
                                            int n)
{
    unsigned sum = 0;

    for (int i = 0; i < n; i++) {
        sum += *p; /* loop-invariant unless the stores below may write it */
        h[i & 1] = (unsigned short)(i + 1);
    }
    return sum;
}

__attribute__((noinline)) unsigned pun_loop_float(unsigned *p, float *f, int n)
{
    unsigned sum = 0;

    for (int i = 0; i < n; i++) {
        sum += *p;
        *f = (float)(i + 1);
    }
    return sum;
}

int main(void)
{
    unsigned u = 7;
    unsigned w = 0x11112222;
    unsigned v = 5;

    printf("%u\n", pun_between(&u, (float *)&u));
    printf("%u\n", pun_loop(&w, (unsigned short *)&w, 5));
    printf("%u\n", pun_loop_float(&v, (float *)&v, 4));
    return 0;
}
