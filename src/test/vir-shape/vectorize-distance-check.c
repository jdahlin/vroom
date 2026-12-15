// vectorize: two accesses that step by one element each iteration are told apart at run time by
// the distance of their first elements (an overlap of the arrays' ranges would send zero-copy
// shifts like TSVC's s422, x = a + 4 with reads at a[i + 8], to the scalar loop): a `psub` of the
// two starts, no two ranges compared with `icmp.ult` on pointers.
// ROW: vectorize
// STAGE: vectorize
// CHECK: shift_add: psub v\d+, v\d+
// CHECK-NOT: shift_add: icmp.ult v\d+, v\d+
void shift_add(float *x, const float *a, int n)
{
    for (int i = 0; i < n; i++)
        x[i] = a[i + 8] + a[i];
}
