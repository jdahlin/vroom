/* A symbol's address kept in a register for a loop is one lea of the symbol, not that and a copy
 * of the register onto itself (leaq a(%rip), %rax; leaq (%rax), %rax).
 *
 * Why: llvm-test-suite Stanford/Puzzle and Treesort at -O1: every hoisted symbol address cost
 * a second, empty lea.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: fill: \tleaq\ta\(%rip\)
 * NO-TEXT: fill: \tleaq\t\(%r\w+\), %r
 */
int a[100];
void fill(int *q, int n)
{
    for (int i = 0; i < n; i++)
        if (q[i])
            a[i] = 1;
}
