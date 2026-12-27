/* Loads that stay loads: a volatile one, one read twice, one whose memory is written before
 * its reader, one of another width, and one that is the left operand of a subtraction.
 *
 * Why: the reader would read other memory, or read it twice (x64-load-operand-base.c is what
 * is folded).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * MATCH: is_volatile: movl\t\(%rsi\), %
 * NO-MATCH: is_volatile: subl\t\(
 * MATCH: read_twice: movl\t\(%rsi\), %
 * NO-MATCH: read_twice: subl\t\(
 * MATCH: stored_between: movl\t\(%rsi\), %
 * NO-MATCH: stored_between: subl\t\(
 * MATCH: narrow: movzbl\t\(%rsi\), %
 * NO-MATCH: narrow: subl\t\(
 * MATCH: left: movl\t\(%rsi\), %
 * NO-MATCH: left: subl\t\(
 */
unsigned is_volatile(unsigned a, const volatile unsigned *p)
{
    return a - *p;
}

unsigned read_twice(unsigned a, const unsigned *p, unsigned *q)
{
    unsigned x = *p;
    *q = x;
    return a - x;
}

unsigned stored_between(unsigned a, const unsigned *p, unsigned *q)
{
    unsigned x = *p;
    *q = 7;
    return a - x;
}

unsigned narrow(unsigned a, const unsigned char *p)
{
    return a - *p;
}

unsigned left(unsigned a, const unsigned *p)
{
    return *p - a;
}
