/* A load whose only use is the branch on it is one `cmpl $0, mem`, not a load into a register
 * and a test of it.
 *
 * Why: llvm-test-suite Stanford/Puzzle at -O1 (Fit's `if (p[i][k]) if (puzzl[j+k])`), 1.41x
 * clang's instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-TEXT: fit: testl\t%e\w+, %e\w+
 * TEXT: fit: cmpl\t\$0, \(%r\w+,%r\w+,[14]\)
 */
int a[512], b[512];
int fit(int j, int n)
{
    for (int k = 0; k <= n; k++)
        if (a[k])
            if (b[j + k])
                return 0;
    return 1;
}
