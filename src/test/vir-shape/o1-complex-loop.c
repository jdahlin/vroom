// A complex number is copied in integers; its two doubles go round the loop as doubles, not
// through general registers and back, which takes longer than the addition (Misc/mandel-2).
// ROW: float-parameters
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: rotate-loops
// CHECK-NOT: escapes: v\d+:\w+ = bitcast v\d+
// (and a number kept in an integer by the program itself: converted once, before the loop)
// COUNT: doubled: = bitcast v\d+: 1
struct pair {
    double re, im;
};
int escapes(struct pair c, int most)
{
    struct pair z = c;
    int i = 0;

    while (z.re * z.re + z.im * z.im <= 4.0 && i++ < most) {
        struct pair next = {z.re * z.re - z.im * z.im + c.re,
                            2 * z.re * z.im + c.im};
        z = next;
    }
    return i;
}

double doubled(long bits, int times)
{
    double x;

    for (int i = 0; i < times; i++) {
        __builtin_memcpy(&x, &bits, sizeof x);
        x += x;
        __builtin_memcpy(&bits, &x, sizeof bits);
    }
    __builtin_memcpy(&x, &bits, sizeof x);
    return x;
}
