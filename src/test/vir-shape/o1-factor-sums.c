// -O1: a sum of products by one constant is one product of the sum.
// Why: llvm-test-suite Adobe-C++/loop_unroll's integer tests, an unrolled `result += hash(p[i])`
// with hash an affine function; clang's reassociate pass multiplies once per round.
// ROW: factor-sums
// LEVEL: -O1
// STAGE: factor-sums
// COUNT: sum4: = mul v\d+, 7: 1
int sum4(const int *p, int n)
{
    int r = 0;
    for (int i = 0; i + 3 < n; i += 4) {
        r += p[i] * 7 + 3;
        r += p[i + 1] * 7 + 3;
        r += p[i + 2] * 7 + 3;
        r += p[i + 3] * 7 + 3;
    }
    return r;
}
