/* The loop over the ones of a number for Zen 5: x & (x - 1) is one blsr, whose flags the branch
 * reads, and the register bsf writes is cleared in front of it.
 *
 * Why: the subtraction and the `and` waited for each other in every round (2 cycles, blsr 1).
 * Zen 5's bsf, tzcnt and blsr also wait for what wrote their destination last
 * (AMD's guide 58455, 2.9.9), so that one round's scan waited for the round before it.  The loop took 2.55
 * cycles a round and takes 2.03.  blsr is -mbmi's, the xor -mtune=znver5's.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mbmi -mtune=znver5
 * MATCH: ones: \txorl\t(%\w+), \1\n\ttzcntq\t
 * MATCH: ones: \tblsrq\t(%\w+), \1\n\tjne\t
 * MATCH: other: \txorl\t%e(\w+), %e\1\n\tblsrq\t%rdi, %r\1\n
 * NO-MATCH: other: \tandq\t
 */
long ones(unsigned long x, const long *table)
{
	long s = 0;

	while (x) {
		s += table[__builtin_ctzl(x)];
		x &= x - 1;
	}
	return s;
}

unsigned long other(unsigned long x)
{
	return (x & (x - 1)) * x;
}
