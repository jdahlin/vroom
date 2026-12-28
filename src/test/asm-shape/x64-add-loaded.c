/* An addition takes its loaded operand from memory, as the other operations do.
 *
 * Why: an addition may be an lea with a register of its own for the sum, so it was given one, and
 * lea wants both operands in registers: a load and an lea instead of one addl.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -fno-vectorize
 * TEXT: stored: \taddl\t\(%rdi,%rsi,4\), %edx\n
 * WITHOUT: stored: lea
 * TEXT: summed: \taddl\t[0-9]+\(%rdi[^\n]*\n\taddl\t[0-9]+\(%rdi
 * WITHOUT: summed: leal
 * the sum is not made in %rax, which the product behind it needs while the sum lives on
 * NO-TEXT: carried: mov[lq]\t%rax, %r(.|\n)*mov[lq]\t%r[a-z0-9]+, %rax\n\tmulq
 */
void stored(int *p, long i, int x)
{
    x += p[i];
    p[i] = x;
    p[2] = x;
}
int summed(const int *p, long n)
{
    int s = 0;
    for (long i = 0; i < n; i++)
        s += p[i];
    return s;
}
unsigned long carried(const unsigned long *a, const unsigned long *b, unsigned long *carry)
{
    unsigned long sum = *a + *b + *carry;
    *carry = sum / 1000000000;
    return sum - *carry * 1000000000;
}
