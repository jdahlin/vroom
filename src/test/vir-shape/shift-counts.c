// shift-counts: a shift count is read in the width it was computed in (the
// i64 parameter), not through a truncation of it (codegen/vir/shift-counts.cpp, after the
// last simplify row and every VIR pass).
// ROW: shift-counts
// STAGE: shift-counts
// CHECK: foo: shl 1, v0$
unsigned long long foo(int x)
{
    unsigned long long s = 1 << x;
    return 4897637220ULL % s;
}
