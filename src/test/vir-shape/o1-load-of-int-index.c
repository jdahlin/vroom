// `a[J]` reads the int J as a sign-extended i64: behind a store of J, or another read of it as an
// int, that is an extension and no load (Misc/whetstone's `E1[J] = E1[K]` with J = 1, K = 2).
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: known: load.*: 1
// COUNT: stored: load.*: 1
// COUNT: written: load.*: 3
static int J;
static double a[8];
double known(int n)
{
    J = 1;
    if (n > 3)
        n += 5;
    return a[J] * n;
}
double stored(int k, int n)
{
    J = k + 1;
    if (n > 3)
        n += 5;
    return a[J] * n;
}
/* the store through p may write J */
double written(int k, int *p)
{
    J = k + 1;
    if (k > 3)
        *p = 5;
    return a[J] + *p;
}
void set(int i, double x)
{
    a[i] = x;
}
