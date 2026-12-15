// -O1: in a column walk `a[j][i]` the row part of the address (`a + j*16000`, the inner
// counter) and the column (`i * 8`, invariant) are added invariant-first, so `a + i * 8` is made
// once in front of the inner loop and the loop adds only its counter.
// Why: Polybench mvt's second loop nest, 1.23x clang's instructions.
// ROW: hoist-loop-addresses
// LEVEL: -O1
// STAGE: hoist-loop-addresses
// CHECK: column: ptradd v1, v\d+
// CHECK-NEXT: column: br b3
double column(int n, const double *a, const double *y)
{
    double s = 0;

    for (int i = 0; i < n; i++)
        for (int j = 0; j < 2000; j++)
            s += ((const double(*)[2000])a)[j][i] * y[j];
    return s;
}
