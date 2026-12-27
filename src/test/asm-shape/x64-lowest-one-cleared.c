/* (x & (x - 1)) * x with -mbmi and no -mtune: one blsr, and no xor in front of it, which only a CPU whose
 * blsr waits for its destination asks for (arch/x64/tuning.h).  x - 1 read twice is still made.
 *
 * Why: see x64-lowest-one-cleared-znver5.c.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mbmi
 * MATCH: other: \tblsrq\t%rdi, %r(?!di)\w+\n
 * NO-MATCH: other: \txorl\t
 * NO-MATCH: twice: \tblsr
 */
unsigned long other(unsigned long x)
{
	return (x & (x - 1)) * x;
}

unsigned long twice(unsigned long x)
{
	unsigned long below = x - 1;

	return (x & below) * below;
}
