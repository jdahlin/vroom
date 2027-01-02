// The same on arm64, where floor is an instruction: made once, and no call is left.
// ROW: math-calls
// TARGETS: a64
// LEVEL: -O1
// STAGE: rotate-loops
// COUNT: fraction: fround: 1
// COUNT: fraction: call @: 0
// COUNT: constant: call @: 0
// COUNT: offsets: call @: 0
// COUNT: offsets: fround: 1
double floor(double);
double ceil(double);

double fraction(double x)
{
    int cell = (int)floor(x) & 255;

    return (x - floor(x)) * cell;
}
double constant(double x)
{
    return x + floor(-156.235) * ceil(2.5);
}
void offsets(double *a, int n, double x)
{
    for (int i = 0; i < n; i++)
        a[i] = a[i] * 0.5 + floor(x);
}
