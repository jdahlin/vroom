/* -O0: a loop condition compares with the slot itself, as clang: cmpl -16(%rbp), %ecx, not
 * a load of each side into a register.  The slot on either side of the comparison (i < m,
 * m > j) keeps the condition's sense.
 *
 * Why: every -O0 loop tests its condition so (llvm-test-suite spectral-norm, Puzzle,
 * Dhrystone); x64-o0-load-operand.c folds the same loads into arithmetic.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O0
 * TEXT: h: \tcmpl\t-\d+\(%rbp\), %e[a-z]+\n\tjge\t
 * TEXT: h: \tcmpl\t-\d+\(%rbp\), %e[a-z]+\n\tjle\t
 * NO-TEXT: h: \tcmpl\t%e[a-z]+, %e[a-z]+
 */
void h(int *a, int m)
{
    for (int i = 0; i < m; i++)
        a[i] = 0;
    for (int j = 0; m > j; j++)
        a[j]++;
}
