// floor of one number is called once, floor of a constant not at all, and one of a number from in
// front of a loop is called in front of it, as clang does (Misc/perlin calls it six times a point).
// ROW: const-calls
// TARGETS: x64 a64
// LEVEL: -O1
// STAGE: rotate-loops
// COUNT: fraction: call @floor: 1
// COUNT: constant: call @: 0
// CHECK: offsets: trunc v1
// CHECK-NEXT: offsets: call @floor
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
