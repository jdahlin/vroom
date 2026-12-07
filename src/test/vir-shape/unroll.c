// unroll: a loop with a known small trip count is unrolled: no block loops back.
// (unroll-converted, after if-conversion, unrolls the same loop: left out here)
// ROW: unroll
// STAGE: unroll
// PASSES: -unroll-converted
// CHECK-NOT: sum4: ^b\d+\(
int sum4(const int *p)
{
    int s = 0;
    for (int i = 0; i < 4; i++)
        s += p[i];
    return s;
}
