// simplify-merged: the constants the condition merge leaves are folded.  gcc's pr104839,
// reduced: j is -1 or 0 by the branches on k; the merge threads the test of j != -1 into them
// and leaves the comparison of a constant j there (0 == -1), which this row folds to a branch.
// The first simplify row runs before the threading, when j is still a block parameter.
// ROW: simplify-merged
// AFTER: simplify-merged
// CHECK-NOT: bar: icmp\.(eq|ne) (0:i32, -1:i32|-1:i32, 0:i32)
// CHECK: bar: ret
static short foo(void) { return -1; }

int bar(void)
{
    short i = foo();
    if (i == -2)
        return 2;
    long k = i;
    int j = -1;
    volatile long s = 300;
    if (k < 0) {
        k += s;
        if (k < 0)
            j = 0;
    } else if (k >= s)
        j = 0;
    if (j != -1)
        return 1;
    return 0;
}
