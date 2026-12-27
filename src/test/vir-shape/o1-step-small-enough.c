// Newton's square root as Misc-C++/Large/sphereflake has it: the inlined test of the step's size is
// one compare of its magnitude, and the half is a product.
// ROW: condition-merge
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: rotate-loops
// COUNT: root: fcmp: 1
// CHECK: root: fabs
static int differs(double a, double b)
{
    double d = a - b;

    return d > 1e-12 || d < -1e-12;
}
double root(double x)
{
    double next = 0, now = 1;

    for (int left = 100; left--; now = next) {
        next = (now + x / now) / 2;
        if (!differs(next, now))
            return next;
    }
    return next;
}
