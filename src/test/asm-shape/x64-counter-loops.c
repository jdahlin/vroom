/* The step of a counter sets the flags its loop branches on.
 *
 * Why: `while (n-- > 0)` compared n, subtracted, and so lost the flags: testl, setle, movzbl, subl,
 * testl and the jump, each round.  Skia's memset32 has such a loop.  step-compare asks the stepped
 * value, and the lowering reads the subtraction's flags: the sign, or the borrow of a counter that
 * was zero.
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O1
 * NO-MATCH: positive: test|cmp|set[a-z]
 * MATCH: positive: js|jns
 * NO-MATCH: nonzero: test|cmp|set[a-z]
 * MATCH: nonzero: jae|jb
 * NO-MATCH: words: test|cmp|set[a-z]
 * NO-MATCH: result_zero: test|cmp
 * MATCH: no_wrap_known: test|cmp|lea
 */
void positive(unsigned *to, unsigned v, int n)
{
    while (n-- > 0)
        *to++ = v;
}
void nonzero(unsigned *to, unsigned v, int n)
{
    while (n--)
        *to++ = v;
}
void words(unsigned long *to, unsigned long v, unsigned long n)
{
    while (n--)
        *to++ = v;
}
int other(int);
int result_zero(int a, int b)
{
    a -= b;
    if (a == 0)
        return 5;
    return other(a);
}
/* 0x80000000u - 1 is positive as an int: the old value is compared */
int no_wrap_known(unsigned n)
{
    unsigned next = n - 1;
    if ((int)n > 0)
        return other((int)next);
    return (int)next;
}
