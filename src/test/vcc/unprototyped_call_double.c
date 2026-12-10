/* vcc-flags: -std=gnu89 -Wno-deprecated-non-prototype */
/* An unprototyped call passes a double argument where the callee's definition reads it: on
 * arm64 in d0/d1 (vcc put it in x16 and dropped it), on x86-64 in xmm0 with %al set only for a
 * callee this unit does not define (clang).  Dhrystone's K&R calls, Proc4(); before Proc4(). */
#include <stdio.h>

int r();
double s();

int main(void)
{
    int bad = 0;
    if (r(1, 2.5) != 6)
        bad |= 1;
    if (s(3.0f, 4) != 7.5)
        bad |= 2;
    printf("%d\n", bad);
    return bad;
}

int r(a, d)
int a;
double d;
{
    return a + (int)(d * 2);
}

double s(f, n)
float f;
int n;
{
    return f + n + 0.5;
}
