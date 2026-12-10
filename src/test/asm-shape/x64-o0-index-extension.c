/* -O0: an int index loaded with movslq is not sign-extended again before its use.
 *
 * Why: -O0's index is ext.4s of a load.4s, an i64 that movslq already sign-extended; the
 * lowering asked only about i32 operands and emitted a second movslq for each index
 * (llvm-test-suite Polybench mvt: four per iteration of its inner loop).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * NO-TEXT: k: \tmovslq\t%(e[a-z]+|r\d+d),
 */
void k(int n, double x1[2000], double A[2000][2000], double y_1[2000])
{
    int i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++)
            x1[i] = x1[i] + A[i][j] * y_1[j];
}
