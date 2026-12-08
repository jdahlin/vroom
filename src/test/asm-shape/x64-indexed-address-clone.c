/* An indexed address that two accesses use, one through a constant offset, is
 * base + index + displacement in each access, not an lea and two accesses
 * through it.
 *
 * Why: Stockfish's NNUE propagate reads two 32-byte halves of a weight row at
 * w + k and w + k + 32; vcc wrote "leaq (%r12,%rcx), %rcx" and then 0(%rcx) and
 * 32(%rcx) (clang: 0(%r12,%rcx) and 32(%r12,%rcx)).
 *
 * TARGET: x86_64-linux-gnu
 * NO-TEXT: row_sum: leaq
 * TEXT: row_sum: 32\(%\w+,%\w+
 */
int row_sum(const int *w, unsigned long k)
{
	const int *row = (const int *)((const char *)w + k);
	return row[0] + row[8];
}
