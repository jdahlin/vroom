/* clang's preserve_none on arm64: the integer arguments are in x20 to x28, then x0 on; an 8- or 16-bit one is in the first of
 * the C convention's.  A call reads them without naming them: the record clean-ups once dropped the moves into them.
 *
 * TARGET: aarch64-linux-gnu
 * LEVEL: -O1
 * FLAGS: -fno-asynchronous-unwind-tables
 * MATCH: add: \tadd\tx0, x20, x21\n
 * MATCH: small: \tsbfm\tx0, x0, #0, #7\n
 * NO-MATCH: next: \t(stp|bl)\t|ldp\tx29
 * MATCH: next: \tbr\tx
 * MATCH: from_c: \tmov\tx20, x1\n(.*\n)*\tbl\tadd
 * MATCH: from_c: \tmov\tx21, x0\n(.*\n)*\tbl\tadd
 * MATCH: from_c: \tstp\tx27, x28,
 */
#define NONE __attribute__((preserve_none))
typedef NONE long (*Step)(long *frame, long *stack, long state);
extern Step table[256];
NONE __attribute__((noinline)) long add(long a, long b)
{
    return a + b;
}
NONE long small(long a, signed char b)
{
    return b;
}
NONE long next(long *frame, long *stack, long state)
{
    stack[-2] += stack[-1];
    __attribute__((musttail)) return table[state & 255](frame, stack - 1,
                                                        state >> 8);
}
long from_c(long a, long b)
{
    return add(b, a);
}
