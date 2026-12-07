// vectorize: a loop adding two int arrays runs on four lanes at a time at -O3.
// ROW: vectorize
// LEVEL: -O3
// CHECK: add: i32x4 = add
void add(int *restrict a, const int *restrict b, int n)
{
    for (int i = 0; i < n; i++)
        a[i] += b[i];
}
