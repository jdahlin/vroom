// A complex number is copied in integers; its two doubles go round the loop as doubles, not
// through general registers and back, which takes longer than the addition (Misc/mandel-2).
// ROW: float-parameters
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: rotate-loops
// CHECK-NOT: escapes: v\d+:\w+ = bitcast v\d+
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
