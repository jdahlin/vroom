// -O1 removes the block parameters that one value feeds (the pre-IR's `trivial` row), so the
// blocks of a loop body join and induction-offsets turns the counter into a byte offset.
// ROW: trivial
// TARGETS: x64
// LEVEL: -O1
// STAGE: induction-offsets
// CHECK: sum_to: add v[0-9]+, 4
// CHECK-NOT: sum_to: ext.4s
extern float a[32000], b[32000], c[32000];
void sum_to(void)
{
    for (int i = 0; i < 32000; i++)
        a[i] = b[i] + c[i];
}
