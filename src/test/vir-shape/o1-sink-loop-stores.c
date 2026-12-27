// A global that a loop computes with is a value in the loop and stored once behind it, also where the
// round stores on two ways (Shootout/random's `last`, Misc/whetstone's J): through memory a round
// waits five cycles for the store of the one before.  A loop that may store nothing, and one with
// another pointer of the type, keep their stores.
// ROW: sink-loop-stores
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: pointer-inductions
// COUNT: next: store.*: 1
// COUNT: flip: store.*: 1
// COUNT: two: store.*: 2
// COUNT: sometimes: store.*: 1
// CHECK: sometimes: store.4 v\d+, 1:i32
// COUNT: other: store.*: 2
static long last = 42;
static int J;
static double sums[2];
long next(int n)
{
    long x = 0;

    while (n--) {
        last = (last * 3877 + 29573) % 139968;
        x ^= last;
    }
    return x;
}
void flip(int n)
{
    for (int i = 0; i < n; i++) {
        if (J == 1)
            J = i;
        else
            J = 1;
    }
}
void two(const double *a, int n)
{
    for (int i = 0; i < n; i++) {
        sums[0] = sums[0] * a[0] + sums[1];
        sums[1] = sums[1] * a[1] + sums[0];
    }
}
void sometimes(const long *a, int n)
{
    for (int i = 0; i < n; i++)
        if (a[i] == n)
            J = 1;
}
void other(int *p, int n)
{
    for (int i = 0; i < n; i++) {
        J = J * 3;
        *p = i;
    }
}
double sum(int i)
{
    return sums[i];
}
