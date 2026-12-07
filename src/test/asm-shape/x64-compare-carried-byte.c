/* A byte loaded in the loop and carried round (zlib's longest_match scan_end): every value
 * the loop parameter takes is a zero-extended byte load, so it fits a byte, and the compare
 * with the byte in memory is `cmpb %r, (mem)` rather than a load and a 32-bit compare
 * (folds.cpp, vir_fits_unsigned follows block parameters).
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: carried: \tcmpb\t%[a-z0-9]+, \(%rsi,%r[0-9a-z]+,1\)
 * NO-MATCH: carried: \tmovzbl\t\(%rsi
 */
int carried(unsigned char *s, unsigned char *m, int n)
{
	unsigned c = s[0];
	int i = 0;
	while (i < n && m[i] != c) {
		i++;
		c = s[i * 2];
	}
	return i;
}
