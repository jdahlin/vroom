// -O1: a signed division by two of a value that is never negative (loop counters from zero,
// their sums and products, none wrapping) needs no bias: one shift, no `lshr x, 31`.
// Why: spectral-norm's eval_A is (i+j)*(i+j+1)/2 over two counters; clang shifts unsigned.
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// COUNT: counters: lshr: 0
// COUNT: signed_start: lshr: 1
double counters(int n, const double *u)
{
    double s = 0;

    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            s += u[j] / ((i + j) * (i + j + 1) / 2 + i + 1);
    return s;
}
double signed_start(int n, int from, const double *u)
{
    double s = 0;

    for (int i = from; i < n; i++)
        s += u[i] / ((i + 1) * (i + 2) / 2 + 1);
    return s;
}
