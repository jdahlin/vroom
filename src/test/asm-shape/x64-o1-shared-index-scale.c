/* Two arrays read at the same index: each access scales the index in its addressing mode
 * (cmpl (%rdi,%rsi,4), %r9d), not one `shlq $2` of a register both read with scale 1.
 *
 * Why: llvm-test-suite McGill/chomp at -O1, 1.85x clang's instructions (the loop of equal_data).
 * The simplifier shares the scaled index (CSE) after address-sink ran; a second address-sink row
 * after it computes the scaling at each access again.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * TEXT: same: \(%r\w+,%r\w+,4\)
 * NO-TEXT: same: shlq\t\$2
 */
int same(const int *a, const int *b, int n)
{
    while (n--)
        if (a[n] != b[n])
            return 0;
    return 1;
}
