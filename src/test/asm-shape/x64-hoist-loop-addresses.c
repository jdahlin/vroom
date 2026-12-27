/* An inner loop's invariant address (the row `tab + i * 2048`, whose offset steps by 2048, and `&len[i]`) is made once in front
 * of the loop, so len[i] is loaded once and the bound is a register, not a compare with memory
 * (`cmpl (%rdx,%r9,4), %ecx`) that recomputes the address each round (hoist-loop-addresses lets
 * hoist-loop-loads move the load).
 *
 * Why: llvm-test-suite Stanford/Puzzle at -O1, 1.58x clang's instructions.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-TEXT: rows: cmpl\t\(%r\w+,%r\w+,4\), %e\w+
 * MATCH: rows: leaq\t2048\((%r\w+)\), \1\n
 */
int tab[13][512], len[13];
int rows(int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j <= len[i]; j++)
            if (tab[i][j])
                s++;
    return s;
}
