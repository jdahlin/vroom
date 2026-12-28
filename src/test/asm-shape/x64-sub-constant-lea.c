/* A subtraction of a constant into a register other than its operand's is one lea of the
 * negation, not a copy and a sub: the operand stays alive for a test after it.
 *
 * Why: llvm-test-suite McGill/chomp's `while (i >= 0 && a[i] == b[i]) i--` at -O1, 1.42x clang's
 * instructions, with `mov; mov; sub; test` where clang has a lea.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: scan: lea[lq]\t-1\(%r\w+\), %[er]\w+
 */
int scan(const int *a, const int *b, int n)
{
    int i = n;

    while (i != 0 && a[i - 1] == b[i - 1])
        i--;
    return i;
}
