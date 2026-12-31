/*% skip when=os:emscripten why=preserve_none is refused for WebAssembly, as by clang */
/* vcc-skip-win64: preserve_none is refused for Windows */
#include "shared.h"
int printf(const char *, ...);
static int seen;
static L back(L x)
{
    /* (writes what a callee may) */
    L v[6] = {x, x + 1, x + 2, x + 3, x + 4, x + 5};
    for (int i = 0; i < 6; i++)
        v[i] = v[(i + 1) % 6] * 3 - v[i];
    seen += (int)v[5];
    return x + 7;
}
__attribute__((noinline)) static L tail_position(L a) { return ten(a, a, a, a, a, a, a, a, a, a); }

int main(int argc, char **argv)
{
    (void)argv;
    /* more values across each call than there are registers that a C callee keeps */
    L k1 = argc, k2 = argc + 1, k3 = argc + 2, k4 = argc + 3, k5 = argc + 4, k6 = argc + 5, k7 = argc + 6;
    double f1 = argc * 0.5, f2 = argc * 1.5, f3 = argc * 2.5;
    L sum = 0;
    double floats = 0;

    for (int i = 0; i < 3; i++) {
        printf("ten %ld\n", ten(k1, k2, k3, k4, k5, k6, k7, i, 9, 10));
        printf("mixed %g\n", mixed((int)k2, f1, k3, f2, 0.25f));
        struct pair p = pair((struct pair){k1, k7}, i);
        printf("pair %ld %ld\n", p.a, p.b);
        struct big b = big((struct big){k1, k2, k3}, 40);
        printf("big %ld %ld %ld\n", b.a, b.b, b.c);
        struct point q = point((struct point){f1, f3}, -2);
        printf("point %g %g\n", q.x, q.y);
        printf("back %ld\n", calls_back(k4, k5, back));
        printf("ordinary %ld %g\n", ordinary(k1, k2, k3, k4, k5, k6, k7), ordinary_floating(f1, f2, f3, 1));
        printf("tail %ld\n", tail_position(k3));
        sum += k1 + 2 * k2 + 3 * k3 + 4 * k4 + 5 * k5 + 6 * k6 + 7 * k7;
        floats += f1 + 2 * f2 + 3 * f3;
    }
    printf("kept %ld %g %d\n", sum, floats, seen);

    static const unsigned char code[] = {1, 40, 4, 2, 5, 2, 1, 2, 2, 3, 3, 3, 4, 1, 5, 1, 5, 1, 2, 0};
    L frame[4] = {0}, stack[8];
    L (*volatile check)(L) = tail_position;
    printf("code %ld\n", start(frame, stack, code, 0, operations));
    NONE L (*volatile pointer)(L *, L *, const unsigned char *, L, const void *) = operations[0];
    stack[0] = 5;
    printf("pointer %ld %ld %ld\n", pointer(frame, stack + 1, code, 3, 0), frame[1], check(1));
    return 0;
}
