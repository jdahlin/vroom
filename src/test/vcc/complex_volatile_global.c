/* A complex global, volatile or not: += and -= read each part once from the object and write
 * it back, a plain copy writes both parts (mandel's accum += z). */
#include <stdio.h>

volatile _Complex double accum;
_Complex double plain;
_Complex float small;

static void emit(_Complex double x) { accum += x; }
static void take(_Complex double x) { accum -= x; }

int main(void)
{
    int bad = 0;
    for (int k = 1; k <= 4; k++)
        emit(k + 2.0 * k * 1.0i);
    take(1.0 + 1.0i);
    if (__real__ accum != 9.0 || __imag__ accum != 19.0)
        bad |= 1;
    plain = accum;
    plain += 0.5 - 0.25i;
    if (__real__ plain != 9.5 || __imag__ plain != 18.75)
        bad |= 2;
    small = 1.5f + 2.5fi;
    small -= small;
    if (__real__ small != 0 || __imag__ small != 0)
        bad |= 4;
    printf("%d\n", bad);
    return bad;
}
