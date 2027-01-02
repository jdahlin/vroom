/* A branch on one bit reaches 32 KB.  An asm statement, whose size is not known, makes only the branches across it
 * long: the others stay one instruction, not the inverse over a `b`.
 *
 * Why: one asm statement anywhere in a function made each of its tbz two instructions, and each loop that ends in one
 * jump twice a round (CPython's evaluation loop).
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O2
 * MATCH: near: \ttbn?z\t
 * NO-MATCH: near: \ttbn?z\t[^\n]*\n\tb\t
 * MATCH: across: \ttbn?z\t[^\n]*\n\tb\t
 */
void odd(void), even(void), last(void);

void near(unsigned long *p, long n)
{
    __asm__ volatile("nop");
    for (long i = n; i >= 0; i--)
        if (p[i] & 1)
            odd();
        else
            even();
    last();
}
void across(unsigned long x)
{
    if (x & 4) {
        odd();
        __asm__ volatile("nop");
        even();
    }
    last();
}
