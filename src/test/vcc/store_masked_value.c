/* vcc-requires: os=linux */  /* LP64: long is 64 bits (the Windows target is LLP64) */
/* A store keeps only the low bytes of its value, so a mask that keeps all of them is dropped
 * (zlib's put_short: (uch)(bi_buf & 0xff)); a mask that drops one of the stored bits is not.
 * The loops have a constant trip count and a body if-conversion makes straight-line, so they
 * are unrolled and simplified on VIR (row simplify-unrolled), where the rule is. */
#include <stdio.h>

/* byte stores of x & 0xff, x & 0xfff (both keep every bit) and of x & 0x7f, x & 0xf0 (they
 * do not), a word store of x & 0xff (the high byte is zero) and of x & 0xffff */
static __attribute__((noinline)) unsigned put(unsigned char *buf, unsigned short *words,
					      unsigned value, unsigned flags)
{
	unsigned short acc = 0;
	unsigned count = 0;

	for (int i = 0; i < 4; i++) {
		acc |= (unsigned short)(value << (i * 3));
		buf[i * 4] = (unsigned char)(acc & 0xff);
		buf[i * 4 + 1] = (unsigned char)(acc & 0xfff);
		buf[i * 4 + 2] = (unsigned char)(acc & 0x7f);
		buf[i * 4 + 3] = (unsigned char)(acc & 0xf0);
		words[i * 2] = (unsigned short)(acc & 0xff);
		words[i * 2 + 1] = (unsigned short)(acc & 0xffff);
		if (flags >> i & 1)
			count += acc;
	}
	return count;
}

int main(void)
{
	unsigned char buf[16];
	unsigned short words[8];
	unsigned long sum = 0;

	for (unsigned value = 0x80; value < 0x10000; value = value * 3 + 0x1ab) {
		unsigned count = put(buf, words, value, value >> 3);

		sum = sum * 131 + count;
		for (int i = 0; i < 16; i++)
			sum = sum * 31 + buf[i];
		for (int i = 0; i < 8; i++)
			sum = sum * 31 + words[i];
	}
	printf("%lx\n", sum);
	return 0;
}
