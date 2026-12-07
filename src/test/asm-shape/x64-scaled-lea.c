/* zlib 1.4's inflate_fast (inffast.c), reduced: `here = lcode + (hold & lmask)` where
 * `here` is a block parameter (the decode loop joins two lookups at `dolen`).  The
 * index times 4 was a shl and the address an lea of its own, two steps in the loop's
 * critical chain (hold -> here -> hold >>= here->bits); clang makes it one lea with the
 * scale.  A multiply or shift by 1, 2, 4 or 8 whose only use is a pointer addition is
 * that addition's scaled index (arch/x64/vir/instructions.cpp).
 *
 * TARGET: x86_64-linux-gnu
 * MATCH: decode: \tleaq\t\(%\w+,%\w+,4\)
 * NO-MATCH: decode: \tshlq\t\$2,
 */
typedef struct {
	unsigned char op, bits;
	unsigned short val;
} code;

unsigned decode(const code *lcode, const unsigned char *in, unsigned long hold, unsigned mask, int n)
{
	unsigned s = 0;
	const code *here = lcode + (hold & mask);
	while (n--) {
		s += here->val;
		hold >>= here->bits;
		if (here->op & 16)
			here = lcode + (*in++ & mask);
		else
			here = lcode + (hold & mask);
	}
	return s;
}
