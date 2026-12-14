/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* The zero extension of a byte or word to 64 bits of a 32-bit value whose own extension to 32
 * bits is numbered already (zlib's d_code(dist - 1): the compare reads the 16-bit value as an
 * int, the table index as a long) is the widening of that value, whose upper half is clear.
 * The values wrap through the byte and word boundaries, so a widening of the wrong extension
 * (a sign extension, another width) shows.  The loops have a constant trip count and a body
 * if-conversion makes straight-line: they are unrolled and simplified on VIR (row
 * simplify-unrolled), where the rule is. */
#include <stdio.h>

static __attribute__((noinline)) long share(unsigned x, long *out)
{
	long total = 0;

	for (int i = 0; i < 3; i++) {
		unsigned short d = (unsigned short)(x - 1);
		unsigned char c = (unsigned char)(x - 1);
		long wide = d;
		long narrow = c;

		if (d < 256)
			total += wide;
		else
			total -= wide >> 7;
		if (c > 0x7f)
			total ^= narrow;
		out[i] = wide * 3 + narrow;
		x = x * 0x10001u + 0x8000u;
	}
	return total;
}

int main(void)
{
	long out[3];
	unsigned long sum = 0;
	static const unsigned inputs[] = {0, 1, 2, 255, 256, 257, 0x7fff, 0x8000, 0xffff, 0x10000,
					  0x10001, 0x12345678, 0xfffffffeu, 0xffffffffu};

	for (unsigned i = 0; i < sizeof inputs / sizeof *inputs; i++) {
		long total = share(inputs[i], out);

		sum = sum * 131 + (unsigned long)total;
		for (int k = 0; k < 3; k++)
			sum = sum * 31 + (unsigned long)out[k];
	}
	printf("%lx\n", sum);
	return 0;
}
