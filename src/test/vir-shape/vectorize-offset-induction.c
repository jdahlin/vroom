// vectorize: the accesses that step one vector per iteration share one byte offset (the
// addressing mode takes base + offset), which the loop's test reads: no pointer of its own per
// access (`ptradd p, 16`), no element counter nothing reads (the index after the loop is its
// start plus the elements covered).
// ROW: vectorize
// STAGE: vectorize
// CHECK: add_one: ptradd v\d+, v\d+
// CHECK: add_one: add v\d+, 16
// CHECK-NOT: add_one: ptradd v\d+, 16
void add_one(int *restrict a, const int *b, int n)
{
    for (int i = 0; i < n; i++)
        a[i] = b[i] + 1;
}
