/* The second load of a compare of two bytes is the compare's memory operand
 * (`movzbl (%rdi), %eax; cmpb (%rsi), %al`), and a branch on the compare reads its flags
 * across the pointer additions that stand between them (they are leas, which leave the
 * flags): `cmpb (%rsi), %al; leaq ...; je` and not sete, movzbl, test, then the branch
 * (arch/x64/vir/folds.cpp, x64_vir_condition_lower).  zlib's `*++scan == *++match` chains
 * (deflate.c longest_match) are this once the increments are behind the compare.  Both ways read
 * both sums: one that only one way reads is made there (vir/pass/branch-sink.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: chain: \tcmpb\t\(%rsi\), %al\n\tleaq[^\n]*\n\tleaq[^\n]*\n\tj
 * NO-MATCH: chain: \tsete
 * NO-MATCH: chain: \ttestl
 */
long g(unsigned char *, unsigned char *);

long chain(unsigned char *s, unsigned char *m, long n)
{
	int eq = *s == *m;

	s += n;
	m += n;
	if (eq)
		return g(s, m);
	return g(m, s) + 1;
}
