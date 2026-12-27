// r[k - i] of an int counter is indexed by a 64-bit number that counts down, as clang does: not by
// a subtraction and a sign extension in each round (Polybench/durbin).  induction-offsets leaves
// such a counter to widen-counters, which makes the difference in 64 bits.
// ROW: falling-indexes
// TARGETS: x64
// LEVEL: -O1
// STAGE: falling-indexes
// COUNT: scale: = sub : 0
// COUNT: scale: ext\.4s: 1
// CHECK: scale: = add v\d+, -1$
void scale(double *restrict to, const double *r, const double *y, double a, int k)
{
    for (int i = 0; i < k; i++)
        to[i] = y[i] + a * r[k - i - 1];
}
