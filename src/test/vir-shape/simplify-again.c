// simplify-again: the second promotion forwards the array's stores to its
// loads; simplifying again folds the sum to a constant.
// ROW: simplify-again
// AFTER: simplify-again
// CHECK: foo: ret 3:i64
int foo(void)
{
    int mat[2][1];
    int (*a)[1] = mat;
    int det = 0;
    mat[0][0] = 1;
    mat[1][0] = 2;
    for (int i = 0; i < 2; ++i)
        det += a[i][0];
    return det;
}
