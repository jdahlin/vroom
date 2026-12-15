// -O1: `!(a < b)` of an inlined bool is one compare of the opposite condition, not a compare, an
// xor with 1 and a branch.
// Why: llvm-test-suite McGill/chomp's `if (!equal_data(...))`, an inlined `return i < 0`.
// ROW: simplify
// LEVEL: -O1
// STAGE: simplify
// CHECK-NOT: use: xor
static int same(const int *a, const int *b, int n)
{
    int i = n - 1;

    while (i >= 0 && a[i] == b[i])
        i--;
    return i < 0;
}
int use(const int *a, const int *b, int n)
{
    if (!same(a, b, n))
        return 1;
    return 2;
}
