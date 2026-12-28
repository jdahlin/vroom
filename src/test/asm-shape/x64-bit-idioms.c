/* BMI's instructions for the lowest one of a number and for `a & ~b`, and tzcnt and lzcnt, where the
 * CPU has them.
 *
 * Why: each was two or three instructions that wait for each other: `not` and `and` 2 cycles for
 * andn's 1, bsr and xor 2 for lzcnt's 1.
 *
 * TARGET: x86_64-linux-gnu
 * FLAGS: -mbmi -mlzcnt
 * MATCH: without: \tandnl\t
 * NO-MATCH: without: \tnotl\t
 * MATCH: lowest: \tblsiq\t
 * MATCH: up_to_lowest: \tblsmskq\t
 * MATCH: trailing: \ttzcntq\t
 * MATCH: leading: \tlzcntl\t
 * NO-MATCH: leading: \txorl\t\$31
 */
unsigned without(unsigned a, unsigned b)
{
	return a & ~b;
}
unsigned long lowest(unsigned long x)
{
	return x & -x;
}
unsigned long up_to_lowest(unsigned long x)
{
	return x ^ (x - 1);
}
int trailing(unsigned long x)
{
	return __builtin_ctzl(x);
}
int leading(unsigned x)
{
	return __builtin_clz(x);
}
